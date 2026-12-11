#pragma once

#include <QByteArray>
#include <QString>

struct evp_pkey_st;

class PayloadCrypto
{
public:
    PayloadCrypto() = default;
    ~PayloadCrypto();

    PayloadCrypto(const PayloadCrypto &) = delete;
    PayloadCrypto &operator=(const PayloadCrypto &) = delete;

    bool loadPrivateKey(const QString &path, QString *errorMessage = nullptr);
    void clear();
    bool isConfigured() const;

    bool decryptAesKey(const QByteArray &encryptedKeyBase64Url,
                       QByteArray &outAesKey,
                       QString *errorMessage = nullptr) const;

    bool encryptAes256Gcm(const QByteArray &plainData,
                          const QByteArray &aesKey,
                          const QByteArray &aad,
                          QByteArray &outCiphertext,
                          QByteArray &outIvBase64Url,
                          QByteArray &outTagBase64Url,
                          QString *errorMessage = nullptr) const;

    static QByteArray base64UrlEncode(const QByteArray &data);
    static QByteArray base64UrlDecode(const QByteArray &data);

private:
    evp_pkey_st *m_privateKey = nullptr;
};
