#include "PayloadCrypto.h"

#include <QFile>

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>

#include <limits>

namespace {
QString opensslError(const QString &prefix)
{
    const unsigned long code = ERR_get_error();
    if (code == 0)
        return prefix;

    char buffer[256] = {};
    ERR_error_string_n(code, buffer, sizeof(buffer));
    return prefix + QStringLiteral(": ") + QString::fromLatin1(buffer);
}

void setError(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
}
}

PayloadCrypto::~PayloadCrypto()
{
    clear();
}

bool PayloadCrypto::loadPrivateKey(const QString &path, QString *errorMessage)
{
    clear();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(errorMessage,
                 QStringLiteral("Не удалось открыть закрытый ключ шифрования %1: %2")
                     .arg(path, file.errorString()));
        return false;
    }

    const QByteArray pem = file.readAll();
    BIO *bio = BIO_new_mem_buf(pem.constData(), pem.size());
    if (!bio) {
        setError(errorMessage,
                 opensslError(QStringLiteral("Не удалось создать BIO для закрытого ключа")));
        return false;
    }

    EVP_PKEY *key = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!key) {
        setError(errorMessage,
                 opensslError(QStringLiteral("Закрытый RSA-ключ имеет неверный PEM-формат")));
        return false;
    }

    const int type = EVP_PKEY_base_id(key);
    const int bits = EVP_PKEY_bits(key);
    if ((type != EVP_PKEY_RSA && type != EVP_PKEY_RSA_PSS) || bits < 2048) {
        EVP_PKEY_free(key);
        setError(errorMessage,
                 QStringLiteral("Ключ шифрования должен быть RSA размером не меньше 2048 бит"));
        return false;
    }

    m_privateKey = key;
    if (errorMessage)
        errorMessage->clear();
    return true;
}

void PayloadCrypto::clear()
{
    if (m_privateKey) {
        EVP_PKEY_free(m_privateKey);
        m_privateKey = nullptr;
    }
}

bool PayloadCrypto::isConfigured() const
{
    return m_privateKey != nullptr;
}

bool PayloadCrypto::decryptAesKey(const QByteArray &encryptedKeyBase64Url,
                                  QByteArray &outAesKey,
                                  QString *errorMessage) const
{
    outAesKey.clear();

    if (!m_privateKey) {
        setError(errorMessage, QStringLiteral("Закрытый ключ шифрования сервера не настроен"));
        return false;
    }

    const QByteArray encryptedKey = base64UrlDecode(encryptedKeyBase64Url);
    if (encryptedKey.isEmpty()) {
        setError(errorMessage, QStringLiteral("Зашифрованный AES-ключ имеет неверный Base64URL-формат"));
        return false;
    }

    EVP_PKEY_CTX *context = EVP_PKEY_CTX_new(m_privateKey, nullptr);
    if (!context) {
        setError(errorMessage, opensslError(QStringLiteral("Не удалось создать RSA-контекст")));
        return false;
    }

    const bool initialized = EVP_PKEY_decrypt_init(context) == 1
                             && EVP_PKEY_CTX_set_rsa_padding(
                                    context, RSA_PKCS1_OAEP_PADDING) == 1
                             && EVP_PKEY_CTX_set_rsa_oaep_md(context, EVP_sha256()) == 1
                             && EVP_PKEY_CTX_set_rsa_mgf1_md(context, EVP_sha256()) == 1;

    size_t plainLength = 0;
    bool ok = initialized
              && EVP_PKEY_decrypt(
                     context,
                     nullptr,
                     &plainLength,
                     reinterpret_cast<const unsigned char *>(encryptedKey.constData()),
                     static_cast<size_t>(encryptedKey.size())) == 1;

    QByteArray aesKey;
    if (ok) {
        aesKey.resize(static_cast<qsizetype>(plainLength));
        ok = EVP_PKEY_decrypt(
                 context,
                 reinterpret_cast<unsigned char *>(aesKey.data()),
                 &plainLength,
                 reinterpret_cast<const unsigned char *>(encryptedKey.constData()),
                 static_cast<size_t>(encryptedKey.size())) == 1;
        if (ok)
            aesKey.resize(static_cast<qsizetype>(plainLength));
    }

    EVP_PKEY_CTX_free(context);

    if (!ok || aesKey.size() != 32) {
        setError(errorMessage,
                 opensslError(QStringLiteral(
                     "Не удалось расшифровать 32-байтовый AES-ключ через RSA-OAEP-SHA256")));
        return false;
    }

    outAesKey = aesKey;
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool PayloadCrypto::encryptAes256Gcm(const QByteArray &plainData,
                                     const QByteArray &aesKey,
                                     const QByteArray &aad,
                                     QByteArray &outCiphertext,
                                     QByteArray &outIvBase64Url,
                                     QByteArray &outTagBase64Url,
                                     QString *errorMessage) const
{
    outCiphertext.clear();
    outIvBase64Url.clear();
    outTagBase64Url.clear();

    if (aesKey.size() != 32) {
        setError(errorMessage, QStringLiteral("Ключ AES-256 должен содержать 32 байта"));
        return false;
    }

    if (plainData.size() > std::numeric_limits<int>::max()
        || aad.size() > std::numeric_limits<int>::max()) {
        setError(errorMessage, QStringLiteral("Ответ слишком велик для AES-GCM"));
        return false;
    }

    QByteArray iv(12, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char *>(iv.data()), iv.size()) != 1) {
        setError(errorMessage, opensslError(QStringLiteral("Не удалось создать AES-GCM IV")));
        return false;
    }

    EVP_CIPHER_CTX *context = EVP_CIPHER_CTX_new();
    if (!context) {
        setError(errorMessage, opensslError(QStringLiteral("Не удалось создать AES-GCM контекст")));
        return false;
    }

    bool ok = EVP_EncryptInit_ex(context, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
              && EVP_CIPHER_CTX_ctrl(context, EVP_CTRL_GCM_SET_IVLEN, iv.size(), nullptr) == 1
              && EVP_EncryptInit_ex(
                     context,
                     nullptr,
                     nullptr,
                     reinterpret_cast<const unsigned char *>(aesKey.constData()),
                     reinterpret_cast<const unsigned char *>(iv.constData())) == 1;

    int written = 0;
    if (ok && !aad.isEmpty()) {
        ok = EVP_EncryptUpdate(
                 context,
                 nullptr,
                 &written,
                 reinterpret_cast<const unsigned char *>(aad.constData()),
                 static_cast<int>(aad.size())) == 1;
    }

    QByteArray ciphertext(plainData.size() + EVP_MAX_BLOCK_LENGTH, Qt::Uninitialized);
    int totalWritten = 0;
    if (ok && !plainData.isEmpty()) {
        ok = EVP_EncryptUpdate(
                 context,
                 reinterpret_cast<unsigned char *>(ciphertext.data()),
                 &written,
                 reinterpret_cast<const unsigned char *>(plainData.constData()),
                 static_cast<int>(plainData.size())) == 1;
        if (ok)
            totalWritten += written;
    }

    if (ok) {
        ok = EVP_EncryptFinal_ex(
                 context,
                 reinterpret_cast<unsigned char *>(ciphertext.data()) + totalWritten,
                 &written) == 1;
        if (ok)
            totalWritten += written;
    }

    QByteArray tag(16, Qt::Uninitialized);
    if (ok) {
        ok = EVP_CIPHER_CTX_ctrl(
                 context, EVP_CTRL_GCM_GET_TAG, tag.size(), tag.data()) == 1;
    }

    EVP_CIPHER_CTX_free(context);

    if (!ok) {
        setError(errorMessage, opensslError(QStringLiteral("Не удалось зашифровать ответ AES-256-GCM")));
        return false;
    }

    ciphertext.resize(totalWritten);
    outCiphertext = ciphertext;
    outIvBase64Url = base64UrlEncode(iv);
    outTagBase64Url = base64UrlEncode(tag);
    if (errorMessage)
        errorMessage->clear();
    return true;
}

QByteArray PayloadCrypto::base64UrlEncode(const QByteArray &data)
{
    return data.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QByteArray PayloadCrypto::base64UrlDecode(const QByteArray &data)
{
    QByteArray normalized = data.trimmed();
    const int remainder = normalized.size() % 4;
    if (remainder != 0)
        normalized.append(QByteArray(4 - remainder, '='));

    return QByteArray::fromBase64(normalized, QByteArray::Base64UrlEncoding);
}
