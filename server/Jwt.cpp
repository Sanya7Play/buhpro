#include "Jwt.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMutexLocker>
#include <QUuid>
#include <QVariant>
#include <QDebug>

#include <openssl/evp.h>
#include <openssl/pem.h>

QByteArray JwtManager::privateKey;
QByteArray JwtManager::publicKey;
QSet<QString> JwtManager::revokedTokens;
QMutex JwtManager::revokedMutex;

QPair<QString, QString> JwtManager::generateRsaKeyPair(int bits)
{
    {
        QPair<QString, QString> keys;

        RSA* rsa = RSA_new();
        BIGNUM* bn = BN_new();
        BN_set_word(bn, RSA_F4);

        if (RSA_generate_key_ex(rsa, bits, bn, nullptr) != 1) {
            BN_free(bn);
            RSA_free(rsa);
            return keys;
        }

        BIO* privBio = BIO_new(BIO_s_mem());
        if (PEM_write_bio_RSAPrivateKey(privBio, rsa, nullptr, nullptr, 0, nullptr, nullptr) != 1) {
            BIO_free(privBio);
            BN_free(bn);
            RSA_free(rsa);
            return keys;
        }

        BIO* pubBio = BIO_new(BIO_s_mem());
        if (PEM_write_bio_RSAPublicKey(pubBio, rsa) != 1) {
            BIO_free(privBio);
            BIO_free(pubBio);
            BN_free(bn);
            RSA_free(rsa);
            return keys;
        }

        char* privData = nullptr;
        long privLen = BIO_get_mem_data(privBio, &privData);
        keys.first = QString::fromUtf8(privData, static_cast<int>(privLen));

        char* pubData = nullptr;
        long pubLen = BIO_get_mem_data(pubBio, &pubData);
        keys.second = QString::fromUtf8(pubData, static_cast<int>(pubLen));

        BIO_free(privBio);
        BIO_free(pubBio);
        BN_free(bn);
        RSA_free(rsa);

        return keys;
    }
}

bool JwtManager::loadKeys(const QString &privateKeyPath,
                          const QString &publicKeyPath)
{
    privateKey.clear();
    publicKey.clear();

    if (!privateKeyPath.isEmpty()) {
        QFile f(privateKeyPath);
        if (!f.open(QIODevice::ReadOnly)) {
            qWarning() << "Cannot open JWT private key:" << privateKeyPath << f.errorString();
            return false;
        }
        privateKey = f.readAll();
    }

    QFile f(publicKeyPath);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "Cannot open JWT public key:" << publicKeyPath << f.errorString();
        return false;
    }
    publicKey = f.readAll();

    return !publicKey.isEmpty();
}

QByteArray JwtManager::base64UrlEncode(const QByteArray &data)
{
    return data.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QByteArray JwtManager::base64UrlDecode(const QByteArray &data)
{
    QByteArray normalized = data;
    const int padding = normalized.size() % 4;
    if (padding)
        normalized.append(QByteArray(4 - padding, '='));

    return QByteArray::fromBase64(normalized, QByteArray::Base64UrlEncoding);
}

QByteArray JwtManager::sign(const QByteArray &data)
{
    if (privateKey.isEmpty())
        return {};

    BIO *bio = BIO_new_mem_buf(privateKey.constData(), privateKey.size());
    if (!bio)
        return {};

    EVP_PKEY *key = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!key)
        return {};

    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) {
        EVP_PKEY_free(key);
        return {};
    }

    QByteArray signature;

    if (EVP_DigestSignInit(ctx, nullptr, EVP_sha256(), nullptr, key) != 1 ||
        EVP_DigestSignUpdate(ctx, data.constData(), static_cast<size_t>(data.size())) != 1) {
        EVP_MD_CTX_free(ctx);
        EVP_PKEY_free(key);
        return {};
    }

    size_t sigLen = 0;
    if (EVP_DigestSignFinal(ctx, nullptr, &sigLen) != 1) {
        EVP_MD_CTX_free(ctx);
        EVP_PKEY_free(key);
        return {};
    }

    signature.resize(static_cast<qsizetype>(sigLen));
    if (EVP_DigestSignFinal(ctx,
                            reinterpret_cast<unsigned char*>(signature.data()),
                            &sigLen) != 1) {
        signature.clear();
    } else {
        signature.resize(static_cast<qsizetype>(sigLen));
    }

    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);

    return signature;
}

bool JwtManager::verifySignature(const QByteArray &data,
                                 const QByteArray &signature)
{
    if (publicKey.isEmpty() || data.isEmpty() || signature.isEmpty())
        return false;

    BIO *bio = BIO_new_mem_buf(publicKey.constData(), publicKey.size());
    if (!bio)
        return false;

    EVP_PKEY *key = PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!key)
        return false;

    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) {
        EVP_PKEY_free(key);
        return false;
    }

    bool ok = false;
    if (EVP_DigestVerifyInit(ctx, nullptr, EVP_sha256(), nullptr, key) == 1 &&
        EVP_DigestVerifyUpdate(ctx, data.constData(), static_cast<size_t>(data.size())) == 1) {
        const int result = EVP_DigestVerifyFinal(
            ctx,
            reinterpret_cast<const unsigned char*>(signature.constData()),
            static_cast<size_t>(signature.size())
        );
        ok = result == 1;
    }

    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);

    return ok;
}

QString JwtManager::createToken(const QJsonObject &payload, qint64 ttlSeconds)
{
    QJsonObject header;
    header["alg"] = "RS256";
    header["typ"] = "JWT";
    header["kid"] = "key-1";

    QJsonObject fullPayload = payload;
    const qint64 now = QDateTime::currentSecsSinceEpoch();

    fullPayload["iat"] = now;
    fullPayload["nbf"] = now;
    fullPayload["exp"] = now + ttlSeconds;
    fullPayload["jti"] = QUuid::createUuid().toString(QUuid::WithoutBraces);

    const QByteArray headerB64 =
        base64UrlEncode(QJsonDocument(header).toJson(QJsonDocument::Compact));

    const QByteArray payloadB64 =
        base64UrlEncode(QJsonDocument(fullPayload).toJson(QJsonDocument::Compact));

    const QByteArray data = headerB64 + "." + payloadB64;
    const QByteArray rawSignature = sign(data);
    if (rawSignature.isEmpty())
        return {};

    const QByteArray sigB64 = base64UrlEncode(rawSignature);

    return QString::fromLatin1(data + "." + sigB64);
}

bool JwtManager::verifyToken(const QString &token, QJsonObject &outPayload)
{
    outPayload = {};

    const QStringList parts = token.split('.');
    if (parts.size() != 3)
        return false;

    const QByteArray headerJson = base64UrlDecode(parts[0].toLatin1());
    const QJsonDocument headerDoc = QJsonDocument::fromJson(headerJson);
    if (!headerDoc.isObject())
        return false;

    const QJsonObject header = headerDoc.object();
    if (header.value("alg").toString() != "RS256" ||
        header.value("typ").toString() != "JWT") {
        return false;
    }

    const QByteArray data = (parts[0] + "." + parts[1]).toLatin1();
    const QByteArray signature = base64UrlDecode(parts[2].toLatin1());

    if (!verifySignature(data, signature))
        return false;

    const QByteArray payloadJson = base64UrlDecode(parts[1].toLatin1());
    const QJsonDocument payloadDoc = QJsonDocument::fromJson(payloadJson);
    if (!payloadDoc.isObject())
        return false;

    const QJsonObject payload = payloadDoc.object();
    const qint64 now = QDateTime::currentSecsSinceEpoch();

    if (!payload.contains("exp") || payload.value("exp").toVariant().toLongLong() <= now)
        return false;

    if (payload.contains("nbf") && payload.value("nbf").toVariant().toLongLong() > now)
        return false;

    // Небольшая защита от токенов с сильно будущим iat.
    if (payload.contains("iat") && payload.value("iat").toVariant().toLongLong() > now + 60)
        return false;

    const QString jti = payload.value("jti").toString();
    if (jti.isEmpty() || isRevoked(jti))
        return false;

    outPayload = payload;
    return true;
}

void JwtManager::revokeToken(const QString &jti)
{
    QMutexLocker locker(&revokedMutex);
    revokedTokens.insert(jti);
}

bool JwtManager::isRevoked(const QString &jti)
{
    QMutexLocker locker(&revokedMutex);
    return revokedTokens.contains(jti);
}
