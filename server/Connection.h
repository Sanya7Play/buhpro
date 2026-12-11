#ifndef CONNECTION_H
#define CONNECTION_H

#pragma once

#include <QObject>
#include <QFile>
#include <memory>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QSslCipher>
#include <QTimer>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QStringList>

class PayloadCrypto;
class ForumService;
class AuthService;

class Connection : public QObject
{
    Q_OBJECT

public:
    Connection(qintptr socketDescriptor,
               const QSslConfiguration &config,
               const QString &documentRoot,
               bool requireJwt,
               const PayloadCrypto *payloadCrypto,
               bool requirePayloadEncryption,
               ForumService *forumService,
               AuthService *authService,
               QObject *parent = nullptr);
    ~Connection() override;

    void start();

private slots:
    void onReadyRead();
    void onEncrypted();
    void onHandshakeTimeout();

private:
    struct ParsedRequest {
        QString method;
        QString target;
        QString path;
        QHash<QString, QString> headers;
        QByteArray body;
    };

    void processRequest(const QByteArray &data);
    bool parseRequest(const QByteArray &data, ParsedRequest &outRequest);

    bool authenticate(const ParsedRequest &request, QJsonObject &outPayload);
    bool hasReadScope(const QJsonObject &payload) const;
    bool hasForumReadScope(const QJsonObject &payload) const;
    bool hasForumWriteScope(const QJsonObject &payload) const;
    bool resolveApiFile(const ParsedRequest &request,
                        QString &outRelativePath,
                        bool &outInline) const;
    QString documentIdFromArticleId(const QString &articleId) const;
    QString firstExistingDataPath(const QStringList &candidates) const;
    void sendDatasetVersion();
    bool preparePayloadEncryption(const ParsedRequest &request,
                                  QString *errorMessage);
    void clearPayloadEncryption();
    void processBufferedRequest();
    void writeNextResponseChunk();
    void finishResponseIfFlushed();

    void sendUpdatePackage(const QString &path, qint64 size);
    void sendJson(int statusCode,
                  const QByteArray &reasonPhrase,
                  const QJsonObject &body,
                  const QList<QPair<QByteArray, QByteArray>> &extraHeaders = {});

    void sendBytes(int statusCode,
                   const QByteArray &reasonPhrase,
                   const QByteArray &body,
                   const QByteArray &contentType,
                   const QList<QPair<QByteArray, QByteArray>> &extraHeaders = {});

    static QByteArray httpDate();

    QSslSocket *socket = nullptr;
    QTimer *handshakeTimer = nullptr;
    QTimer *idleTimer = nullptr;
    QSslConfiguration sslConfig;
    QString documentRoot;
    bool requireJwt = true;
    const PayloadCrypto *payloadCrypto = nullptr;
    ForumService *forumService = nullptr;
    AuthService *authService = nullptr;
    bool requirePayloadEncryption = true;
    bool responsePayloadEncryptionEnabled = false;
    QByteArray responseAesKey;
    QByteArray responseAad;
    QByteArray responseAadMode;
    QByteArray responseRequestId;
    QByteArray buffer;
    std::unique_ptr<QFile> responseFile;
    qint64 responseFileRemaining = 0;
    QByteArray responseBuffer;
    qsizetype responseOffset = 0;
    bool responseWriteInProgress = false;
    bool responsePending = false;
    bool closeAfterResponse = false;
    int servedRequestCount = 0;

    static constexpr qsizetype MaxRequestHeaderBytes = 16 * 1024;
    static constexpr qsizetype MaxRequestBodyBytes = 1024 * 1024;
    static constexpr qsizetype ResponseChunkBytes = 32 * 1024;
    static constexpr qsizetype EncryptedWriteHighWaterMark = 64 * 1024;
    static constexpr int MaxRequestsPerConnection = 100;
};

#endif // CONNECTION_H
