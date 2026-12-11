#ifndef DOCUMENTSERVERMANAGER_H
#define DOCUMENTSERVERMANAGER_H

#pragma once

#include <QObject>
#include <QScopedPointer>
#include <QString>

#include "DocumentModel.h"
#include "HttpServer.h"

class DocumentServerManager : public QObject
{
    Q_OBJECT

public:
    explicit DocumentServerManager(const QString &certificatePath,
                                   const QString &privateKeyPath,
                                   const QString &documentRoot,
                                   bool requireJwt,
                                   const QString &payloadEncryptionPrivateKeyPath,
                                   bool requirePayloadEncryption,
                                   const QString &forumDatabasePath,
                                   bool seedForumDemoData,
                                   QObject *parent = nullptr);

    bool startServer(quint16 port);
    QString lastError() const;

private:
    DocumentModel documentModel;
    QScopedPointer<HttpServer> httpsServer;
    QString errorText;
};

#endif // DOCUMENTSERVERMANAGER_H
