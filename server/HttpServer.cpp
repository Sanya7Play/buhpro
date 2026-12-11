#include "HttpServer.h"
#include "Connection.h"

#include <QFile>
#include <QDebug>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>

HttpServer::HttpServer(const QString &certificatePath,
                       const QString &privateKeyPath,
                       const QString &documentRoot,
                       bool requireJwt,
                       const QString &payloadEncryptionPrivateKeyPath,
                       bool requirePayloadEncryption,
                       const QString &forumDatabasePath,
                       bool seedForumDemoData,
                       QObject *parent)
    : QTcpServer(parent),
      documentRoot(documentRoot),
      requireJwt(requireJwt),
      forumService(forumDatabasePath, seedForumDemoData),
      authService(forumDatabasePath),
      dailyReports(forumDatabasePath,this),
      requirePayloadEncryption(requirePayloadEncryption)
{
    tlsReady = configureTls(certificatePath, privateKeyPath);

    payloadCryptoReady = payloadCrypto.loadPrivateKey(
        payloadEncryptionPrivateKeyPath, &payloadCryptoErrorText);
    if (!payloadCryptoReady) {
        if (!requirePayloadEncryption)
            qWarning() << "Payload encryption is unavailable:" << payloadCryptoErrorText;
    }

    forumReady = forumService.initialize(&forumErrorText);
    if (forumReady) authReady = authService.initialize(&authErrorText);
}

bool HttpServer::configureTls(const QString &certificatePath,
                              const QString &privateKeyPath)
{
    if (!QSslSocket::supportsSsl()) {
        errorText = "Qt SSL backend is not available";
        return false;
    }

    QFile certFile(certificatePath);
    if (!certFile.open(QIODevice::ReadOnly)) {
        errorText = "Cannot open TLS certificate: " + certificatePath + ": " + certFile.errorString();
        return false;
    }

    QFile keyFile(privateKeyPath);
    if (!keyFile.open(QIODevice::ReadOnly)) {
        errorText = "Cannot open TLS private key: " + privateKeyPath + ": " + keyFile.errorString();
        return false;
    }

    const QSslCertificate certificate(&certFile, QSsl::Pem);

    QSslKey privateKey(&keyFile, QSsl::Rsa, QSsl::Pem);
    if (privateKey.isNull()) {
        keyFile.seek(0);
        privateKey = QSslKey(&keyFile, QSsl::Ec, QSsl::Pem);
    }

    if (certificate.isNull()) {
        errorText = "TLS certificate is invalid or empty";
        return false;
    }

    if (privateKey.isNull()) {
        errorText = "TLS private key is invalid or empty";
        return false;
    }

    sslConfig = QSslConfiguration::defaultConfiguration();
    sslConfig.setLocalCertificate(certificate);
    sslConfig.setPrivateKey(privateKey);
    sslConfig.setProtocol(QSsl::TlsV1_3OrLater);
    sslConfig.setPeerVerifyMode(QSslSocket::VerifyNone); // Клиентский сертификат не требуем: авторизация идет через Bearer JWT.
    sslConfig.setAllowedNextProtocols({QSslConfiguration::NextProtocolHttp1_1});

    return true;
}

bool HttpServer::start(quint16 port, const QHostAddress &address)
{
    if (!tlsReady) {
        qWarning() << "TLS is not configured:" << errorText;
        return false;
    }

    if (requirePayloadEncryption && !payloadCryptoReady) {
        errorText = payloadCryptoErrorText;
        qWarning() << "Payload encryption is not configured:" << payloadCryptoErrorText;
        return false;
    }

    if (!forumReady) {
        errorText = forumErrorText;
        qWarning() << "Forum database is not configured:" << forumErrorText;
        return false;
    }

    if (!authReady) { errorText=authErrorText; return false; }

    if (!listen(address, port)) {
        errorText = errorString();
        return false;
    }

    dailyReports.start();
    qInfo() << "HTTPS document server started on" << serverAddress().toString() << serverPort();
    return true;
}

QString HttpServer::lastError() const
{
    return errorText;
}

void HttpServer::incomingConnection(qintptr socketDescriptor)
{
    auto *connection = new Connection(socketDescriptor,
                                      sslConfig,
                                      documentRoot,
                                      requireJwt,
                                      payloadCryptoReady ? &payloadCrypto : nullptr,
                                      requirePayloadEncryption,
                                      &forumService,
                                      &authService,
                                      this);
    connection->start();
}
