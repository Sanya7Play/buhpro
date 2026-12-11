#ifndef HTTPSERVER_H
#define HTTPSERVER_H

#pragma once

#include <QHostAddress>
#include <QSslConfiguration>
#include <QTcpServer>

#include "ForumService.h"
#include "AuthService.h"
#include "DailyAnalyticsReporter.h"
#include "PayloadCrypto.h"

class HttpServer : public QTcpServer
{
    Q_OBJECT

public:
    explicit HttpServer(const QString &certificatePath,
                        const QString &privateKeyPath,
                        const QString &documentRoot,
                        bool requireJwt,
                        const QString &payloadEncryptionPrivateKeyPath,
                        bool requirePayloadEncryption,
                        const QString &forumDatabasePath,
                        bool seedForumDemoData,
                        QObject *parent = nullptr);

    bool start(quint16 port, const QHostAddress &address = QHostAddress::AnyIPv4);
    QString lastError() const;

protected:
    void incomingConnection(qintptr socketDescriptor) override;

private:
    bool configureTls(const QString &certificatePath,
                      const QString &privateKeyPath);

    QSslConfiguration sslConfig;
    QString documentRoot;
    bool requireJwt = true;
    ForumService forumService;
    AuthService authService;
    DailyAnalyticsReporter dailyReports;
    bool authReady = false;
    QString authErrorText;
    bool forumReady = false;
    QString forumErrorText;
    PayloadCrypto payloadCrypto;
    bool requirePayloadEncryption = true;
    bool payloadCryptoReady = false;
    QString payloadCryptoErrorText;
    QString errorText;
    bool tlsReady = false;
};

#endif // HTTPSERVER_H
