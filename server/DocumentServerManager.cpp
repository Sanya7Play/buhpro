#include "DocumentServerManager.h"

#include <QDebug>

DocumentServerManager::DocumentServerManager(const QString &certificatePath,
                                             const QString &privateKeyPath,
                                             const QString &documentRoot,
                                             bool requireJwt,
                                             const QString &payloadEncryptionPrivateKeyPath,
                                             bool requirePayloadEncryption,
                                             const QString &forumDatabasePath,
                                             bool seedForumDemoData,
                                             QObject *parent)
    : QObject(parent),
      httpsServer(new HttpServer(certificatePath,
                                 privateKeyPath,
                                 documentRoot,
                                 requireJwt,
                                 payloadEncryptionPrivateKeyPath,
                                 requirePayloadEncryption,
                                 forumDatabasePath,
                                 seedForumDemoData,
                                 this))
{
}

bool DocumentServerManager::startServer(quint16 port)
{
    if (!httpsServer->start(port)) {
        errorText = httpsServer->lastError();
        qWarning() << "Cannot start HTTPS server:" << errorText;
        return false;
    }

    return true;
}

QString DocumentServerManager::lastError() const
{
    return errorText;
}
