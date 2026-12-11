#include "Connection.h"
#include "AuthService.h"
#include "UpdateService.h"

#include "FileService.h"
#include "ForumService.h"
#include "Jwt.h"
#include "PayloadCrypto.h"
#include "RateLimiter.h"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLocale>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>
#include <QSslError>

#include <openssl/crypto.h>

#include <utility>

namespace {
int positiveEnvironmentValue(const char *name, int defaultValue)
{
    bool ok = false;
    const int value = qEnvironmentVariableIntValue(name, &ok);
    return ok && value > 0 ? value : defaultValue;
}

QString compactDataFileName(const QString &prefix, const QString &key)
{
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256)
            .toHex()
            .left(24));
    return prefix + QStringLiteral("_") + hash + QStringLiteral(".json");
}

QByteArray normalizedDigest(const QByteArray &value)
{
    QByteArray result = value.trimmed().toLower();
    if (result.startsWith("sha256:"))
        result.remove(0, 7);

    if (result.size() != 64)
        return {};

    for (const char character : std::as_const(result)) {
        const bool hexadecimal = (character >= '0' && character <= '9')
                                 || (character >= 'a' && character <= 'f');
        if (!hexadecimal)
            return {};
    }
    return result;
}

}

// Полная первичная синхронизация может включать тысячи небольших файлов.
// Лимит остаётся включённым, но его значение подходит и для пакетной загрузки.
static RateLimiter limiter(
    positiveEnvironmentValue("DOCUMENT_SERVER_RATE_LIMIT", 20000),
    positiveEnvironmentValue("DOCUMENT_SERVER_RATE_WINDOW_SECONDS", 60));

Connection::Connection(qintptr socketDescriptor,
                       const QSslConfiguration &config,
                       const QString &documentRoot,
                       bool requireJwt,
                       const PayloadCrypto *payloadCrypto,
                       bool requirePayloadEncryption,
                       ForumService *forumService,
                       AuthService *authService,
                       QObject *parent)
    : QObject(parent),
      sslConfig(config),
      documentRoot(documentRoot),
      requireJwt(requireJwt),
      payloadCrypto(payloadCrypto),
      forumService(forumService),
      authService(authService),
      requirePayloadEncryption(requirePayloadEncryption)
{
    socket = new QSslSocket(this);
    handshakeTimer = new QTimer(this);
    handshakeTimer->setSingleShot(true);
    handshakeTimer->setInterval(10 * 1000);
    idleTimer = new QTimer(this);
    idleTimer->setSingleShot(true);
    idleTimer->setInterval(30 * 1000);

    if (!socket->setSocketDescriptor(socketDescriptor)) {
        qWarning() << "Cannot attach socket descriptor" << socketDescriptor << socket->errorString();
        QTimer::singleShot(0, this, &QObject::deleteLater);
        return;
    }

    socket->setSslConfiguration(sslConfig);

    connect(socket, &QSslSocket::encrypted,
            this, &Connection::onEncrypted);

    connect(socket, &QSslSocket::readyRead,
            this, &Connection::onReadyRead);

    connect(socket, &QSslSocket::bytesWritten,
            this, [this](qint64) {
                if (responseFile) idleTimer->start();
                writeNextResponseChunk();
            });

    connect(socket, &QSslSocket::encryptedBytesWritten,
            this, [this](qint64) {
                if (responseFile) idleTimer->start();
                writeNextResponseChunk();
            });

    connect(socket, &QSslSocket::disconnected,
            this, &QObject::deleteLater);

    connect(handshakeTimer, &QTimer::timeout,
            this, &Connection::onHandshakeTimeout);

    connect(idleTimer, &QTimer::timeout,
            this, [this]() {
                if (socket && responseFile) { socket->abort(); return; }
                if (socket && !responsePending)
                    socket->disconnectFromHost();
            });

    connect(socket, &QSslSocket::sslErrors,
            this, [this](const QList<QSslError> &errors) {
                for (const auto &error : errors)
                    qWarning() << "TLS error:" << error.errorString();
                socket->disconnectFromHost();
            });

    connect(socket, &QAbstractSocket::errorOccurred,
            this, [this](QAbstractSocket::SocketError) {
                qWarning() << "Socket error:" << socket->errorString();
    });

}

Connection::~Connection()
{
    clearPayloadEncryption();
}

void Connection::writeNextResponseChunk()
{
    if (!responsePending || !socket || responseWriteInProgress)
        return;

    if (responseFile && responseOffset >= responseBuffer.size() && responseFileRemaining > 0) {
        responseBuffer = responseFile->read(qMin<qint64>(ResponseChunkBytes, responseFileRemaining));
        responseOffset = 0;
        if (responseBuffer.isEmpty()) { socket->abort(); return; }
        responseFileRemaining -= responseBuffer.size();
    }
    if (responseOffset < responseBuffer.size()) {
        if (socket->bytesToWrite() > 0
            || socket->encryptedBytesToWrite() >= EncryptedWriteHighWaterMark) {
            return;
        }

        const qsizetype remaining = responseBuffer.size() - responseOffset;
        const qsizetype chunkSize = qMin(ResponseChunkBytes, remaining);

        responseWriteInProgress = true;
        const qint64 queuedBytes = socket->write(
            responseBuffer.constData() + responseOffset, chunkSize);
        if (queuedBytes > 0)
            responseOffset += static_cast<qsizetype>(queuedBytes);
        socket->flush();
        responseWriteInProgress = false;

        if (queuedBytes <= 0) {
            qWarning() << "Failed to queue HTTPS response chunk at offset"
                       << responseOffset << "of" << responseBuffer.size();
            responsePending = false;
            responseBuffer.clear();
            responseOffset = 0;
            socket->abort();
            return;
        }

        // Некоторые TLS-бэкенды успевают полностью обработать небольшой
        // блок синхронно и не оставляют данных в наблюдаемых буферах.
        if (socket->bytesToWrite() == 0
            && socket->encryptedBytesToWrite() == 0) {
            QTimer::singleShot(0, this, [this]() {
                writeNextResponseChunk();
            });
        }
        return;
    }

    finishResponseIfFlushed();
}

void Connection::finishResponseIfFlushed()
{
    if (!responsePending || !socket
        || responseWriteInProgress
        || responseFileRemaining > 0
        || responseOffset < responseBuffer.size()
        || socket->bytesToWrite() > 0
        || socket->encryptedBytesToWrite() > 0) {
        return;
    }

    // Даём QSslSocket завершить обработку последней TLS-записи и повторно
    // проверяем буферы уже на следующем проходе цикла событий.
    QTimer::singleShot(0, this, [this]() {
        if (!responsePending || !socket
            || responseWriteInProgress
            || responseFileRemaining > 0
        || responseOffset < responseBuffer.size()
            || socket->bytesToWrite() > 0
            || socket->encryptedBytesToWrite() > 0) {
            return;
        }

        const bool shouldClose = closeAfterResponse;
        responsePending = false;
        responseFile.reset();
        responseBuffer.clear();
        responseOffset = 0;
        clearPayloadEncryption();

        if (shouldClose) {
            socket->disconnectFromHost();
            return;
        }

        processBufferedRequest();
        if (!responsePending && idleTimer)
            idleTimer->start();
    });
}

void Connection::start()
{
    if (!socket)
        return;

    handshakeTimer->start();
    socket->startServerEncryption();
}

void Connection::onEncrypted()
{
    handshakeTimer->stop();
    idleTimer->start();
    qDebug() << "TLS established with" << socket->peerAddress().toString()
             << "cipher:" << socket->sessionCipher().name();
}

void Connection::onHandshakeTimeout()
{
    qWarning() << "TLS handshake timeout from" << socket->peerAddress().toString();
    socket->disconnectFromHost();
}

void Connection::onReadyRead()
{
    if (!socket->isEncrypted())
        return;

    if (responseFile) { socket->readAll(); return; }
    idleTimer->stop();
    buffer += socket->readAll();
    processBufferedRequest();

    if (!responsePending)
        idleTimer->start();
}

void Connection::processBufferedRequest()
{
    if (responsePending)
        return;

    const int headerEnd = buffer.indexOf("\r\n\r\n");

    if ((headerEnd < 0 && buffer.size() > MaxRequestHeaderBytes)
        || headerEnd > MaxRequestHeaderBytes) {
        buffer.clear();
        closeAfterResponse = true;
        sendJson(431, "Request Header Fields Too Large",
                 {{"error", "request headers are too large"}});
        return;
    }

    if (headerEnd < 0)
        return;

    const QByteArray headerBytes = buffer.left(headerEnd);
    const QList<QByteArray> headerLines = headerBytes.split('\n');
    qint64 contentLength = 0;
    bool contentLengthSeen = false;
    for (int i = 1; i < headerLines.size(); ++i) {
        const QByteArray line = headerLines.at(i).trimmed();
        const int colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        const QByteArray name = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (name == QByteArrayLiteral("transfer-encoding")
            && !value.isEmpty()
            && value.compare(QByteArrayLiteral("identity"), Qt::CaseInsensitive) != 0) {
            buffer.clear();
            closeAfterResponse = true;
            sendJson(400, "Bad Request",
                     {{"error", "chunked request bodies are not supported"}});
            return;
        }
        if (name != QByteArrayLiteral("content-length"))
            continue;
        if (contentLengthSeen) {
            buffer.clear();
            closeAfterResponse = true;
            sendJson(400, "Bad Request", {{"error", "duplicate content-length"}});
            return;
        }
        bool ok = false;
        contentLength = value.toLongLong(&ok);
        if (!ok || contentLength < 0) {
            buffer.clear();
            closeAfterResponse = true;
            sendJson(400, "Bad Request", {{"error", "invalid content-length"}});
            return;
        }
        contentLengthSeen = true;
    }

    if (contentLength > MaxRequestBodyBytes) {
        buffer.clear();
        closeAfterResponse = true;
        sendJson(413, "Payload Too Large", {{"error", "request body is too large"}});
        return;
    }

    const qint64 fullRequestSize = static_cast<qint64>(headerEnd) + 4 + contentLength;
    if (buffer.size() < fullRequestSize)
        return;

    const int requestSize = static_cast<int>(fullRequestSize);
    const QByteArray requestData = buffer.left(requestSize);
    buffer.remove(0, requestSize);
    processRequest(requestData);
}

bool Connection::parseRequest(const QByteArray &data, ParsedRequest &outRequest)
{
    const int headerEnd = data.indexOf("\r\n\r\n");
    if (headerEnd < 0)
        return false;

    const QByteArray headerBytes = data.left(headerEnd);
    const QList<QByteArray> lines = headerBytes.split('\n');
    if (lines.isEmpty())
        return false;

    const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
    if (requestLine.size() != 3)
        return false;

    outRequest.method = QString::fromLatin1(requestLine.at(0)).trimmed().toUpper();
    outRequest.target = QString::fromUtf8(requestLine.at(1)).trimmed();

    const QByteArray version = requestLine.at(2).trimmed();
    if (version != "HTTP/1.1" && version != "HTTP/1.0")
        return false;

    QUrl url = QUrl::fromEncoded(outRequest.target.toUtf8(), QUrl::StrictMode);
    if (!url.isValid())
        return false;

    outRequest.path = url.path(QUrl::FullyDecoded);
    if (outRequest.path.isEmpty())
        outRequest.path = "/";

    outRequest.headers.clear();

    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        if (line.isEmpty())
            continue;

        const int colon = line.indexOf(':');
        if (colon <= 0)
            return false;

        const QString name = QString::fromLatin1(line.left(colon)).trimmed().toLower();
        const QString value = QString::fromUtf8(line.mid(colon + 1)).trimmed();
        outRequest.headers.insert(name, value);
    }

    outRequest.body = data.mid(headerEnd + 4);
    bool contentLengthOk = false;
    const int declaredContentLength = outRequest.headers
                                          .value(QStringLiteral("content-length"))
                                          .toInt(&contentLengthOk);
    if (contentLengthOk && declaredContentLength != outRequest.body.size())
        return false;

    return true;
}

bool Connection::authenticate(const ParsedRequest &request, QJsonObject &outPayload)
{
    const QString authorization = request.headers.value("authorization").trimmed();
    static const QString prefix = "Bearer ";

    if (!authorization.startsWith(prefix, Qt::CaseInsensitive))
        return false;

    const QString token = authorization.mid(prefix.size()).trimmed();
    if (token.isEmpty())
        return false;

    if (!JwtManager::verifyToken(token, outPayload)) return false;
    return outPayload.value("iss").toString() == "native-auth"
           && authService && authService->isSessionActive(outPayload);
}

bool Connection::hasReadScope(const QJsonObject &payload) const
{
    const QJsonValue scopeValue = payload.value("scope");

    if (scopeValue.isString()) {
        const QStringList scopes = scopeValue.toString().split(' ', Qt::SkipEmptyParts);
        return scopes.contains("documents:read");
    }

    if (scopeValue.isArray()) {
        const QJsonArray scopes = scopeValue.toArray();
        for (const QJsonValue &scope : scopes) {
            if (scope.toString() == "documents:read")
                return true;
        }
    }

    return false;
}

bool Connection::hasForumReadScope(const QJsonObject &payload) const
{
    const QJsonValue scopeValue = payload.value(QStringLiteral("scope"));
    QStringList scopes;
    if (scopeValue.isString())
        scopes = scopeValue.toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    else if (scopeValue.isArray()) {
        for (const QJsonValue &value : scopeValue.toArray())
            scopes.append(value.toString());
    }
    return scopes.contains(QStringLiteral("forum:read"))
           || scopes.contains(QStringLiteral("forum:write"))
           || scopes.contains(QStringLiteral("forum:*"))
           || scopes.contains(QStringLiteral("*"));
}

bool Connection::hasForumWriteScope(const QJsonObject &payload) const
{
    const QJsonValue scopeValue = payload.value(QStringLiteral("scope"));
    QStringList scopes;
    if (scopeValue.isString())
        scopes = scopeValue.toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    else if (scopeValue.isArray()) {
        for (const QJsonValue &value : scopeValue.toArray())
            scopes.append(value.toString());
    }
    return scopes.contains(QStringLiteral("forum:write"))
           || scopes.contains(QStringLiteral("forum:*"))
           || scopes.contains(QStringLiteral("*"));
}

void Connection::clearPayloadEncryption()
{
    responsePayloadEncryptionEnabled = false;
    if (!responseAesKey.isEmpty())
        OPENSSL_cleanse(responseAesKey.data(), responseAesKey.size());
    responseAesKey.clear();
    responseAad.clear();
    responseAadMode.clear();
    responseRequestId.clear();
}

bool Connection::preparePayloadEncryption(const ParsedRequest &request,
                                          QString *errorMessage)
{
    clearPayloadEncryption();

    const QByteArray algorithm = request.headers
                                     .value(QStringLiteral("x-content-encryption"))
                                     .trimmed()
                                     .toLatin1();
    if (algorithm.isEmpty()) {
        if (requirePayloadEncryption) {
            if (errorMessage)
                *errorMessage = QStringLiteral("Для запроса обязательно шифрование A256GCM");
            return false;
        }

        if (errorMessage)
            errorMessage->clear();
        return true;
    }

    if (algorithm.compare(QByteArrayLiteral("A256GCM"), Qt::CaseInsensitive) != 0) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Поддерживается только X-Content-Encryption: A256GCM");
        return false;
    }

    if (!payloadCrypto || !payloadCrypto->isConfigured()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Закрытый ключ шифрования сервера не настроен");
        return false;
    }

    const QByteArray encryptedKey = request.headers
                                        .value(QStringLiteral("x-encrypted-key"))
                                        .trimmed()
                                        .toLatin1();
    const QByteArray requestId = request.headers
                                     .value(QStringLiteral("x-request-id"))
                                     .trimmed()
                                     .toLatin1();

    if (encryptedKey.isEmpty() || requestId.size() < 16 || requestId.size() > 128
        || requestId.contains('\r') || requestId.contains('\n')) {
        if (errorMessage)
            *errorMessage = QStringLiteral("В запросе отсутствует корректный зашифрованный ключ или request id");
        return false;
    }

    QByteArray aesKey;
    QString cryptoError;
    if (!payloadCrypto->decryptAesKey(encryptedKey, aesKey, &cryptoError)) {
        if (errorMessage)
            *errorMessage = cryptoError;
        return false;
    }

    responseAesKey = aesKey;
    responseRequestId = requestId;
    responseAadMode = request.headers
                          .value(QStringLiteral("x-encryption-aad-mode"))
                          .trimmed()
                          .toLatin1();
    if (responseAadMode.compare(QByteArrayLiteral("request-id-v1"),
                                Qt::CaseInsensitive) == 0) {
        responseAad = requestId;
        responseAadMode = QByteArrayLiteral("request-id-v1");
    } else {
        // Совместимость с клиентами предыдущей версии.
        responseAad = request.method.toUtf8()
                      + '\n'
                      + request.target.toUtf8()
                      + '\n'
                      + requestId;
        responseAadMode = QByteArrayLiteral("request-target-v1");
    }
    responsePayloadEncryptionEnabled = true;

    if (errorMessage)
        errorMessage->clear();
    return true;
}

QString Connection::documentIdFromArticleId(const QString &articleId) const
{
    const int marker = articleId.lastIndexOf(QStringLiteral("_a_"));
    if (marker <= 0)
        return QString();

    return articleId.left(marker);
}

QString Connection::firstExistingDataPath(const QStringList &candidates) const
{
    if (candidates.isEmpty())
        return QString();

    QString rootPath = documentRoot;
    if (!QDir::isAbsolutePath(rootPath)) return {};

    const QDir root(rootPath);
    for (const QString &candidate : candidates) {
        const QFileInfo info(root.absoluteFilePath(candidate));
        if (info.exists() && info.isFile())
            return candidate;
    }

    // Сохраняем прежнее поведение: FileService сформирует корректный 404,
    // если ни компактного, ни старого файла действительно нет.
    return candidates.first();
}

void Connection::sendDatasetVersion()
{
    FileService fileService(documentRoot);
    QByteArray versionData;
    QString mimeType;
    QString fileName;
    QString fileError;
    if (!fileService.loadDocument(QStringLiteral("version.json"),
                                  versionData,
                                  mimeType,
                                  fileName,
                                  &fileError)) {
        sendJson(500,
                 "Internal Server Error",
                 {{QStringLiteral("error"),
                   QStringLiteral("dataset version file is unavailable")}});
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument versionDocument = QJsonDocument::fromJson(
        versionData, &parseError);
    if (parseError.error != QJsonParseError::NoError
        || !versionDocument.isObject()) {
        sendJson(500,
                 "Internal Server Error",
                 {{QStringLiteral("error"),
                   QStringLiteral("dataset version file is invalid")}});
        return;
    }

    const QJsonObject response = versionDocument.object();
    const QByteArray generation = normalizedDigest(
        response.value(QStringLiteral("datasetVersion")).toString().toLatin1());
    if (generation.size() != 64) {
        sendJson(500,
                 "Internal Server Error",
                 {{QStringLiteral("error"),
                   QStringLiteral("dataset version file has no valid datasetVersion")}});
        return;
    }

    sendJson(200, "OK", response);
}

bool Connection::resolveApiFile(const ParsedRequest &request,
                                QString &outRelativePath,
                                bool &outInline) const
{
    outRelativePath.clear();
    outInline = true;

    if (request.method != QStringLiteral("GET"))
        return false;

    const QString path = request.path;

    if (path == QStringLiteral("/api/client/manifest")) {
        outRelativePath = QStringLiteral("manifest.json");
        return true;
    }

    const QString filesPrefix = QStringLiteral("/api/client/files/");
    if (path.startsWith(filesPrefix)) {
        outRelativePath = path.mid(filesPrefix.size());
        return !outRelativePath.isEmpty();
    }

    static const QHash<QString, QString> fixedRoutes = {
        {QStringLiteral("/api/dictionaries"), QStringLiteral("dictionaries/dictionaries.json")},
        {QStringLiteral("/api/client/dictionaries"), QStringLiteral("dictionaries/dictionaries.json")},
        {QStringLiteral("/api/documents"), QStringLiteral("documents.json")},
        {QStringLiteral("/api/client/documents"), QStringLiteral("documents.json")},
        {QStringLiteral("/api/client/index"), QStringLiteral("documents.json")},
        {QStringLiteral("/api/client/search"), QStringLiteral("search/default.json")},
        {QStringLiteral("/api/client/quick-access"), QStringLiteral("quick-access/quick-access.json")}
    };

    const auto fixed = fixedRoutes.constFind(path);
    if (fixed != fixedRoutes.constEnd()) {
        outRelativePath = fixed.value();
        return true;
    }

    static const QRegularExpression documentContentsPattern(
        QStringLiteral("^/api/(?:client/)?documents/([^/]+)/contents$"));
    static const QRegularExpression clientOutlinePattern(
        QStringLiteral("^/api/client/outlines/([^/]+)$"));
    static const QRegularExpression documentArticlePattern(
        QStringLiteral("^/api/(?:client/)?documents/([^/]+)/articles/([^/]+?)(?:/(versions|compare))?$"));
    static const QRegularExpression globalArticlePattern(
        QStringLiteral("^/api/(?:client/)?articles/([^/]+?)(?:/(versions|compare))?$"));

    QRegularExpressionMatch match = documentContentsPattern.match(path);
    if (!match.hasMatch())
        match = clientOutlinePattern.match(path);
    if (match.hasMatch()) {
        const QString documentId = match.captured(1);
        const QString compactName = compactDataFileName(QStringLiteral("d"), documentId);
        outRelativePath = firstExistingDataPath({
            QStringLiteral("contents/%1").arg(compactName),
            QStringLiteral("contents/%1.json").arg(documentId),
            QStringLiteral("contents_compact/%1").arg(compactName)
        });
        return true;
    }

    match = documentArticlePattern.match(path);
    if (match.hasMatch()) {
        const QString documentId = match.captured(1);
        const QString articleId = match.captured(2);
        const QString operation = match.captured(3);

        if (operation == QStringLiteral("versions")) {
            outRelativePath = firstExistingDataPath({
                QStringLiteral("versions/%1")
                    .arg(compactDataFileName(QStringLiteral("v"), articleId)),
                QStringLiteral("versions/%1__%2.json").arg(documentId, articleId),
                QStringLiteral("versions/%1.json").arg(articleId)
            });
            return true;
        }

        if (operation == QStringLiteral("compare")) {
            QUrlQuery query(QUrl::fromEncoded(request.target.toUtf8(), QUrl::StrictMode));
            const QString fromVersion = query.queryItemValue(QStringLiteral("from"), QUrl::FullyDecoded);
            const QString toVersion = query.queryItemValue(QStringLiteral("to"), QUrl::FullyDecoded);
            if (fromVersion.isEmpty() || toVersion.isEmpty())
                return false;
            const QString compareKey = documentId + QLatin1Char('\n')
                                       + articleId + QLatin1Char('\n')
                                       + fromVersion + QLatin1Char('\n') + toVersion;
            outRelativePath = QStringLiteral("compare/%1")
                                  .arg(compactDataFileName(QStringLiteral("c"), compareKey));
            return true;
        }

        outRelativePath = firstExistingDataPath({
            QStringLiteral("articles/%1")
                .arg(compactDataFileName(QStringLiteral("a"), articleId)),
            QStringLiteral("articles/%1__%2.json").arg(documentId, articleId),
            QStringLiteral("articles/%1.json").arg(articleId)
        });
        return true;
    }

    match = globalArticlePattern.match(path);
    if (match.hasMatch()) {
        const QString articleId = match.captured(1);
        const QString documentId = documentIdFromArticleId(articleId);
        const QString operation = match.captured(2);
        if (documentId.isEmpty())
            return false;

        if (operation == QStringLiteral("versions")) {
            outRelativePath = firstExistingDataPath({
                QStringLiteral("versions/%1")
                    .arg(compactDataFileName(QStringLiteral("v"), articleId)),
                QStringLiteral("versions/%1__%2.json").arg(documentId, articleId),
                QStringLiteral("versions/%1.json").arg(articleId)
            });
            return true;
        }

        if (operation == QStringLiteral("compare")) {
            QUrlQuery query(QUrl::fromEncoded(request.target.toUtf8(), QUrl::StrictMode));
            const QString fromVersion = query.queryItemValue(QStringLiteral("from"), QUrl::FullyDecoded);
            const QString toVersion = query.queryItemValue(QStringLiteral("to"), QUrl::FullyDecoded);
            if (fromVersion.isEmpty() || toVersion.isEmpty())
                return false;
            const QString compareKey = documentId + QLatin1Char('\n')
                                       + articleId + QLatin1Char('\n')
                                       + fromVersion + QLatin1Char('\n') + toVersion;
            outRelativePath = QStringLiteral("compare/%1")
                                  .arg(compactDataFileName(QStringLiteral("c"), compareKey));
            return true;
        }

        outRelativePath = firstExistingDataPath({
            QStringLiteral("articles/%1")
                .arg(compactDataFileName(QStringLiteral("a"), articleId)),
            QStringLiteral("articles/%1__%2.json").arg(documentId, articleId),
            QStringLiteral("articles/%1.json").arg(articleId)
        });
        return true;
    }

    return false;
}

void Connection::processRequest(const QByteArray &data)
{
    closeAfterResponse = false;
    const QString clientIp = socket->peerAddress().toString();

    if (!limiter.allow(clientIp)) {
        sendJson(429, "Too Many Requests", {{"error", "too many requests"}});
        return;
    }

    ParsedRequest request;
    if (!parseRequest(data, request)) {
        closeAfterResponse = true;
        sendJson(400, "Bad Request", {{"error", "bad request"}});
        return;
    }

    ++servedRequestCount;
    closeAfterResponse = request.headers.value(QStringLiteral("connection"))
                                 .compare(QStringLiteral("close"),
                                          Qt::CaseInsensitive) == 0
                         || servedRequestCount >= MaxRequestsPerConnection;

    if (request.path == "/health") {
        if (request.headers.contains(QStringLiteral("x-content-encryption"))) {
            QString healthEncryptionError;
            if (!preparePayloadEncryption(request, &healthEncryptionError)) {
                sendJson(400,
                         "Bad Request",
                         {{"error", healthEncryptionError},
                          {"code", "payload_encryption_invalid"}});
                return;
            }
        }
        sendJson(200, "OK", {{"status", "ok"}});
        return;
    }

    // Update metadata/packages must also be available before login or subscription renewal.
    if (request.path == "/api/app/v1/update" || request.path.startsWith("/api/app/v1/packages/")) {
        if (request.method != "GET") {
            sendJson(405, "Method Not Allowed", {{"error","method not allowed"}}, {{"Allow","GET"}}); return;
        }
        UpdateService service;
        if (request.path == "/api/app/v1/update") {
            if (request.headers.contains("x-content-encryption")) {
                QString error;
                if (!preparePayloadEncryption(request, &error)) { sendJson(400,"Bad Request",{{"error",error}}); return; }
            }
            const QUrlQuery query(QUrl(request.target));
            QJsonObject result;
            const int status = service.check(query.queryItemValue("platform"), query.queryItemValue("version"), result);
            sendJson(status, status == 200 ? "OK" : status == 400 ? "Bad Request" : "Service Unavailable", result);
        } else {
            Updates::Release release;
            const QString path = service.package(request.path, release);
            if (path.isEmpty()) sendJson(404,"Not Found",{{"error","package not found"}});
            else sendUpdatePackage(path, release.size);
        }
        return;
    }

    QString payloadEncryptionError;
    if (!preparePayloadEncryption(request, &payloadEncryptionError)) {
        sendJson(400,
                 "Bad Request",
                 {{"error", payloadEncryptionError},
                  {"code", "payload_encryption_required"}});
        return;
    }

    if (request.method != "GET" && request.method != "POST") {
        sendJson(405, "Method Not Allowed", {{"error", "method not allowed"}},
                 {{"Allow", "GET, POST"}});
        return;
    }

    // Only the explicit auth namespace bypasses Bearer authentication.
    // TLS, payload encryption and the IP limiter have already been checked.
    if (request.path.startsWith(QStringLiteral("/api/auth/v1/"))) {
        if (!authService) {
            sendJson(503,"Service Unavailable",{{"error","auth unavailable"}});
            return;
        }
        ForumRequest authRequest;
        authRequest.method=request.method;authRequest.path=request.path;
        authRequest.body=request.body;authRequest.headers=request.headers;
        ForumResponse authResponse;
        authService->handle(authRequest,clientIp,authResponse);
        sendJson(authResponse.statusCode,authResponse.reasonPhrase,authResponse.body,authResponse.headers);
        return;
    }

    const bool isForumRequest = request.path.startsWith(QStringLiteral("/api/forum/v1"));
    QJsonObject authenticatedPayload;
    const bool isProfileRequest = request.path == QStringLiteral("/api/forum/v1/me");
    const bool isSupportRequest = request.path.startsWith(QStringLiteral("/api/support/v1/"));
    const bool isAnalyticsRequest = request.path.startsWith(QStringLiteral("/api/analytics/v1/"));
    const bool isSubscriptionRequest = request.path.startsWith(QStringLiteral("/api/subscription/v1/"));
    const bool isBillingGrantRequest = request.path == QStringLiteral("/api/subscription/v1/payment-grant");
    // All content paths, including legacy /download and /documents/*, require
    // a live account session. The old requireJwt=false flag cannot bypass billing.
    {
        if (!isBillingGrantRequest && !authenticate(request, authenticatedPayload)) {
            sendJson(401, "Unauthorized", {{"error", "invalid or missing token"}},
                     {{"WWW-Authenticate", "Bearer"}});
            return;
        }

        if (isForumRequest) {
            const bool writeRequest = request.method == QStringLiteral("POST")
                                      && !request.path.endsWith(QStringLiteral("/view"))
                                      && !request.path.endsWith(QStringLiteral("/read"));
            if ((writeRequest && !hasForumWriteScope(authenticatedPayload))
                || (!writeRequest && !hasForumReadScope(authenticatedPayload))) {
                sendJson(403, "Forbidden",
                         {{"error", writeRequest
                                        ? "token has no forum:write scope"
                                        : "token has no forum:read scope"}});
                return;
            }
        } else if (!isSubscriptionRequest && !isSupportRequest && !hasReadScope(authenticatedPayload)) {
            sendJson(403, "Forbidden", {{"error", "token has no documents:read scope"}});
            return;
        }
    }

    if (isSubscriptionRequest) {
        if (!authService) {
            sendJson(503, "Service Unavailable", {{"error", "subscription unavailable"}});
            return;
        }
        ForumRequest req;req.method=request.method;req.path=request.path;
        req.headers=request.headers;req.body=request.body;
        req.authPayload=authenticatedPayload;
        ForumResponse res;authService->handleSubscription(req,res);
        sendJson(res.statusCode,res.reasonPhrase,res.body,res.headers);return;
    }

    // Keep account/profile and support available for renewal. Subscription grants
    // are handled only by the separately authenticated billing service endpoint.
    if (!isProfileRequest && !isSupportRequest) {
        ForumResponse res;
        if (!authService->requireSubscription(authenticatedPayload,res)) {
            sendJson(res.statusCode,res.reasonPhrase,res.body,{{"Cache-Control","no-store"}});
            return;
        }
    }

    if (isAnalyticsRequest) {
        if(!authService){sendJson(503,"Service Unavailable",{{"error","analytics unavailable"}});return;}
        ForumRequest req;req.method=request.method;req.path=request.path;req.target=request.target;
        req.body=request.body;req.headers=request.headers;req.authPayload=authenticatedPayload;
        ForumResponse res;authService->handleAnalytics(req,res);
        sendJson(res.statusCode,res.reasonPhrase,res.body,res.headers);return;
    }

    if (isSupportRequest) {
        if(!authService){sendJson(503,"Service Unavailable",{{"error","support unavailable"}});return;}
        ForumRequest req;req.method=request.method;req.path=request.path;req.target=request.target;
        req.body=request.body;req.headers=request.headers;req.authPayload=authenticatedPayload;
        ForumResponse res;authService->handleSupport(req,res);
        sendJson(res.statusCode,res.reasonPhrase,res.body,res.headers);return;
    }

    if (isForumRequest) {
        if (!forumService || !forumService->isReady()) {
            sendJson(503, "Service Unavailable",
                     {{"error", "forum storage is unavailable"},
                      {"code", "forum_unavailable"}});
            return;
        }

        ForumRequest forumRequest;
        forumRequest.method = request.method;
        forumRequest.target = request.target;
        forumRequest.path = request.path;
        forumRequest.headers = request.headers;
        forumRequest.body = request.body;
        forumRequest.authPayload = authenticatedPayload;
        ForumResponse forumResponse;
        if (forumService->handle(forumRequest, forumResponse)) {
            sendJson(forumResponse.statusCode,
                     forumResponse.reasonPhrase,
                     forumResponse.body,
                     forumResponse.headers);
            return;
        }
    }

    if (request.method == QStringLiteral("GET")
        && request.path == QStringLiteral("/api/client/version")) {
        sendDatasetVersion();
        return;
    }

    QString requestedName;
    bool inlineContent = false;

    if (resolveApiFile(request, requestedName, inlineContent)) {
        // resolved above
    } else if (request.method == "GET" && request.path.startsWith("/documents/")) {
        requestedName = request.path.mid(QStringLiteral("/documents/").size());
    } else if (request.method == "POST" && request.path == "/download") {
        QUrl url = QUrl::fromEncoded(request.target.toUtf8(), QUrl::StrictMode);
        QUrlQuery query(url);
        requestedName = query.queryItemValue("name", QUrl::FullyDecoded);
    } else {
        sendJson(404, "Not Found", {{"error", "route not found"}});
        return;
    }

    if (requestedName.isEmpty()) {
        sendJson(400, "Bad Request", {{"error", "document name is required"}});
        return;
    }

    FileService fileService(documentRoot);
    QByteArray fileData;
    QString mimeType;
    QString fileName;
    QString fileError;

    if (!fileService.loadDocument(requestedName, fileData, mimeType, fileName, &fileError)) {
        const int status = fileError == "file not found" ? 404 : 403;
        sendJson(status, status == 404 ? "Not Found" : "Forbidden",
                 {{"error", fileError}});
        return;
    }

    const QByteArray encodedFileName = QUrl::toPercentEncoding(fileName);
    const QByteArray disposition = (inlineContent ? QByteArrayLiteral("inline")
                                                   : QByteArrayLiteral("attachment"))
                                   + "; filename*=UTF-8''" + encodedFileName;

    sendBytes(200, "OK", fileData, mimeType.toUtf8(),
              {{"Content-Disposition", disposition}});
}

QByteArray Connection::httpDate()
{
    return QLocale::c().toString(QDateTime::currentDateTimeUtc(),
                                 "ddd, dd MMM yyyy HH:mm:ss 'GMT'").toLatin1();
}

void Connection::sendJson(int statusCode,
                          const QByteArray &reasonPhrase,
                          const QJsonObject &body,
                          const QList<QPair<QByteArray, QByteArray>> &extraHeaders)
{
    sendBytes(statusCode,
              reasonPhrase,
              QJsonDocument(body).toJson(QJsonDocument::Compact),
              "application/json; charset=utf-8",
              extraHeaders);
}

void Connection::sendBytes(int statusCode,
                           const QByteArray &reasonPhrase,
                           const QByteArray &body,
                           const QByteArray &contentType,
                           const QList<QPair<QByteArray, QByteArray>> &extraHeaders)
{
    QByteArray responseBody = body;
    QByteArray responseContentType = contentType;
    QByteArray responseReasonPhrase = reasonPhrase;
    QList<QPair<QByteArray, QByteArray>> responseHeaders = extraHeaders;

    // Метаданные относятся к исходному ресурсу до AES-GCM. Клиент использует
    // их, если локальный манифест был создан для предыдущей версии файла.
    responseHeaders.append({QByteArrayLiteral("X-Resource-Length"),
                            QByteArray::number(body.size())});
    responseHeaders.append({QByteArrayLiteral("X-Resource-SHA256"),
                            QCryptographicHash::hash(
                                body, QCryptographicHash::Sha256).toHex()});

    if (responsePayloadEncryptionEnabled) {
        QByteArray ciphertext;
        QByteArray iv;
        QByteArray tag;
        QString encryptionError;
        if (payloadCrypto
            && payloadCrypto->encryptAes256Gcm(body,
                                               responseAesKey,
                                               responseAad,
                                               ciphertext,
                                               iv,
                                               tag,
                                               &encryptionError)) {
            responseBody = ciphertext;
            responseHeaders.append({QByteArrayLiteral("X-Content-Encryption"),
                                    QByteArrayLiteral("A256GCM")});
            responseHeaders.append({QByteArrayLiteral("X-Encryption-IV"), iv});
            responseHeaders.append({QByteArrayLiteral("X-Encryption-Tag"), tag});
            responseHeaders.append({QByteArrayLiteral("X-Request-Id"),
                                    responseRequestId});
            responseHeaders.append({QByteArrayLiteral("X-Encryption-AAD-Mode"),
                                    responseAadMode});
            responseHeaders.append({QByteArrayLiteral("X-Encrypted-Body-SHA256"),
                                    QCryptographicHash::hash(
                                        responseBody, QCryptographicHash::Sha256).toHex()});
        } else {
            qCritical() << "Payload encryption failed:" << encryptionError;
            statusCode = 500;
            responseReasonPhrase = QByteArrayLiteral("Internal Server Error");
            responseContentType = QByteArrayLiteral("application/json; charset=utf-8");
            responseBody = QJsonDocument(
                               QJsonObject{{QStringLiteral("error"),
                                            QStringLiteral("payload encryption failed")}})
                               .toJson(QJsonDocument::Compact);
            responseHeaders.clear();
        }
    }

    QByteArray response;
    response += "HTTP/1.1 " + QByteArray::number(statusCode) + " " + responseReasonPhrase + "\r\n";
    response += "Date: " + httpDate() + "\r\n";
    response += "Server: QtDocumentServer\r\n";
    response += "Content-Type: " + responseContentType + "\r\n";
    response += "Content-Length: " + QByteArray::number(responseBody.size()) + "\r\n";
    if (closeAfterResponse) {
        response += "Connection: close\r\n";
    } else {
        response += "Connection: keep-alive\r\n";
        response += "Keep-Alive: timeout=30, max=100\r\n";
    }
    response += "X-Server-Transport-Version: 3\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "Pragma: no-cache\r\n";
    response += "X-Content-Type-Options: nosniff\r\n";
    response += "Strict-Transport-Security: max-age=31536000; includeSubDomains\r\n";

    for (const auto &header : responseHeaders)
        response += header.first + ": " + header.second + "\r\n";

    response += "\r\n";
    response += responseBody;

    if (responsePending) {
        qWarning() << "Attempted to send a second response on a closing connection";
        return;
    }

    idleTimer->stop();
    responseBuffer = std::move(response);
    responseOffset = 0;
    responsePending = true;
    writeNextResponseChunk();
}

void Connection::sendUpdatePackage(const QString &path, qint64 size)
{
    auto file = std::make_unique<QFile>(path);
    if (!file->open(QIODevice::ReadOnly) || file->size() != size) {
        sendJson(404, "Not Found", {{"error","package unavailable"}}); return;
    }
    clearPayloadEncryption();
    responseFile = std::move(file);
    responseFileRemaining = size;
    closeAfterResponse = true;
    responseBuffer = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: "
        + QByteArray::number(size) + "\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n\r\n";
    responseOffset = 0;
    responsePending = true;
    idleTimer->start();
    writeNextResponseChunk();
}
