#ifndef JWT_H
#define JWT_H

#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMutex>
#include <QSet>
#include <QString>
#include <QString>
#include <QPair>
#include <openssl/rsa.h>
#include <openssl/pem.h>
#include <openssl/err.h>

class JwtManager
{
public:
    static QPair<QString, QString> generateRsaKeyPair(int bits = 3072);
    static bool loadKeys(const QString &privateKeyPath,
                         const QString &publicKeyPath);

    static QString createToken(const QJsonObject &payload,
                               qint64 ttlSeconds = 15 * 60);
    static bool verifyToken(const QString &token, QJsonObject &outPayload);

    static void revokeToken(const QString &jti);
    static bool isRevoked(const QString &jti);

private:
    static QByteArray sign(const QByteArray &data);
    static bool verifySignature(const QByteArray &data,
                                const QByteArray &signature);

    static QByteArray base64UrlEncode(const QByteArray &data);
    static QByteArray base64UrlDecode(const QByteArray &data);

    static QByteArray privateKey;
    static QByteArray publicKey;

    static QSet<QString> revokedTokens;
    static QMutex revokedMutex;
};

#endif // JWT_H
