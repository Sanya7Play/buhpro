#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStringList>
#include "DocumentServerManager.h"
#include "Jwt.h"
#include "ServerStoragePaths.h"
#include <QCommandLineParser>
#include <QJsonDocument>
#include <QTextStream>
#include <QSslCertificate>
#include <QSslKey>

#include <openssl/evp.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <openssl/pem.h>

#include <utility>

namespace {
bool environmentFlag(const char *name, bool defaultValue)
{
    if (!qEnvironmentVariableIsSet(name))
        return defaultValue;

    const QString value = qEnvironmentVariable(name).trimmed().toLower();
    return value == QStringLiteral("1")
           || value == QStringLiteral("true")
           || value == QStringLiteral("yes")
           || value == QStringLiteral("on");
}

bool isServerDataRoot(const QString &path)
{
    const QDir root(path);
    return QFileInfo::exists(root.filePath(QStringLiteral("manifest.json")))
           && QFileInfo::exists(root.filePath(QStringLiteral("documents.json")))
           && QFileInfo::exists(
               root.filePath(QStringLiteral("dictionaries/dictionaries.json")));
}


}

namespace {
bool tlsFilesAreSuitable(const QString &certPath, const QString &keyPath)
{
    FILE *certFile = fopen(certPath.toStdString().c_str(), "rb");
    FILE *keyFile = fopen(keyPath.toStdString().c_str(), "rb");
    if (!certFile || !keyFile) {
        if (certFile)
            fclose(certFile);
        if (keyFile)
            fclose(keyFile);
        return false;
    }

    X509 *certificate = PEM_read_X509(certFile, nullptr, nullptr, nullptr);
    EVP_PKEY *privateKey = PEM_read_PrivateKey(keyFile, nullptr, nullptr, nullptr);
    fclose(certFile);
    fclose(keyFile);

    if (!certificate || !privateKey) {
        X509_free(certificate);
        EVP_PKEY_free(privateKey);
        return false;
    }

    const bool suitable = X509_check_private_key(certificate, privateKey) == 1
                          && X509_cmp_current_time(X509_get0_notBefore(certificate)) < 0
                          && X509_cmp_current_time(X509_get0_notAfter(certificate)) > 0
                          && X509_get_ext_by_NID(
                                 certificate, NID_basic_constraints, -1) >= 0
                          && X509_get_ext_by_NID(
                                 certificate, NID_key_usage, -1) >= 0
                          && X509_get_ext_by_NID(
                                 certificate, NID_ext_key_usage, -1) >= 0
                          && X509_get_ext_by_NID(
                                 certificate, NID_subject_alt_name, -1) >= 0;

    X509_free(certificate);
    EVP_PKEY_free(privateKey);
    return suitable;
}

bool addCertificateExtension(X509 *certificate,
                             X509V3_CTX *context,
                             int nid,
                             const char *value)
{
    X509_EXTENSION *extension = X509V3_EXT_conf_nid(
        nullptr, context, nid, const_cast<char *>(value));
    if (!extension)
        return false;

    const bool added = X509_add_ext(certificate, extension, -1) == 1;
    X509_EXTENSION_free(extension);
    return added;
}
}

bool generateTlsFiles(const QString &certPath, const QString &keyPath)
{
    if (tlsFilesAreSuitable(certPath, keyPath))
        return true;

    if (QFile::exists(certPath) || QFile::exists(keyPath)) {
        qCritical() << "Existing TLS files are invalid, expired or mismatched; refusing to overwrite them";
        return false;
    }

    QDir().mkpath(QFileInfo(certPath).path());

    EVP_PKEY *pkey = nullptr;
    EVP_PKEY_CTX *keyContext = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr);
    bool ok = keyContext
              && EVP_PKEY_keygen_init(keyContext) == 1
              && EVP_PKEY_CTX_set_rsa_keygen_bits(keyContext, 3072) == 1
              && EVP_PKEY_keygen(keyContext, &pkey) == 1;
    EVP_PKEY_CTX_free(keyContext);

    X509 *x509 = ok ? X509_new() : nullptr;
    ok = ok && x509
         && X509_set_version(x509, 2) == 1
         && ASN1_INTEGER_set(X509_get_serialNumber(x509), 1) == 1
         && X509_gmtime_adj(X509_get_notBefore(x509), -300) != nullptr
         && X509_gmtime_adj(X509_get_notAfter(x509), 315360000L) != nullptr
         && X509_set_pubkey(x509, pkey) == 1;

    X509_NAME *name = ok ? X509_NAME_new() : nullptr;
    ok = ok && name
         && X509_NAME_add_entry_by_txt(
                name,
                "CN",
                MBSTRING_ASC,
                reinterpret_cast<const unsigned char *>("localhost"),
                -1,
                -1,
                0) == 1
         && X509_set_subject_name(x509, name) == 1
         && X509_set_issuer_name(x509, name) == 1;
    X509_NAME_free(name);

    X509V3_CTX extensionContext;
    if (ok) {
        X509V3_set_ctx_nodb(&extensionContext);
        X509V3_set_ctx(&extensionContext, x509, x509, nullptr, nullptr, 0);
        ok = addCertificateExtension(
                 x509, &extensionContext, NID_basic_constraints, "critical,CA:TRUE")
             && addCertificateExtension(
                 x509,
                 &extensionContext,
                 NID_key_usage,
                 "critical,digitalSignature,keyEncipherment,keyCertSign")
             && addCertificateExtension(
                 x509, &extensionContext, NID_ext_key_usage, "serverAuth")
             && addCertificateExtension(
                 x509,
                 &extensionContext,
                 NID_subject_alt_name,
                 "DNS:localhost,IP:136.234.86.213,IP:::1")
             && X509_sign(x509, pkey, EVP_sha256()) > 0;
    }

    FILE *keyFile = ok ? fopen(keyPath.toStdString().c_str(), "wb") : nullptr;
    if (!keyFile
        || PEM_write_PrivateKey(keyFile, pkey, nullptr, nullptr, 0, nullptr, nullptr) != 1) {
        ok = false;
    }
    if (keyFile)
        fclose(keyFile);

    FILE *certFile = ok ? fopen(certPath.toStdString().c_str(), "wb") : nullptr;
    if (!certFile || PEM_write_X509(certFile, x509) != 1)
        ok = false;
    if (certFile)
        fclose(certFile);

    X509_free(x509);
    EVP_PKEY_free(pkey);

    if (!ok)
        return false;

    QFile(keyPath).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    qInfo() << "TLS certificate and key created:" << certPath << "and" << keyPath;
    return tlsFilesAreSuitable(certPath, keyPath);
}

void generateJwtKeys(const QString &privatePath, const QString &publicPath)
{

    if (QFile::exists(privatePath) && QFile::exists(publicPath))
        return;

    auto keys = JwtManager::generateRsaKeyPair(3072);

    QFile priv(privatePath);
    if (priv.open(QIODevice::WriteOnly))
        priv.write(keys.first.toUtf8());
    priv.close();

    QFile pub(publicPath);
    if (pub.open(QIODevice::WriteOnly))
        pub.write(keys.second.toUtf8());
    pub.close();
}

bool generatePayloadEncryptionKeys(const QString &privatePath,
                                   const QString &publicPath)
{
    if (QFile::exists(privatePath) && QFile::exists(publicPath))
        return true;

    const auto keys = JwtManager::generateRsaKeyPair(3072);
    if (keys.first.isEmpty() || keys.second.isEmpty())
        return false;

    QFile privateFile(privatePath);
    const QByteArray privatePem = keys.first.toUtf8();
    if (!privateFile.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || privateFile.write(privatePem) != privatePem.size()) {
        return false;
    }
    privateFile.close();
    privateFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    QFile publicFile(publicPath);
    const QByteArray publicPem = keys.second.toUtf8();
    if (!publicFile.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || publicFile.write(publicPem) != publicPem.size()) {
        return false;
    }
    publicFile.close();
    return true;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName("BuhPro");app.setApplicationName("DocumentServer");
    QCommandLineParser parser;parser.addHelpOption();
    parser.addOption({"print-storage-paths","Print resolved storage paths without starting the server"});
    parser.process(app);
    ServerStoragePaths storage;QString storageError;
    if(!ServerStoragePaths::resolve(storage,&storageError)) {
        qCritical().noquote()<<storageError;return 1;
    }
    if(parser.isSet("print-storage-paths")) {
        QTextStream(stdout)<<QJsonDocument(storage.toJson()).toJson(QJsonDocument::Indented);return 0;
    }
    qputenv("ANALYTICS_REPORT_DIR",storage.reports.toUtf8());
    qInfo() << "document_server revision: forum-v3.0-2026-09-09 transport-3";
    qInfo().noquote() << "Persistent storage:" << storage.root;

    bool portOk = false;
    const int configuredPort = qEnvironmentVariableIntValue("DOCUMENT_SERVER_PORT", &portOk);
    const quint16 serverPort = portOk && configuredPort > 0 && configuredPort <= 65535
                                   ? static_cast<quint16>(configuredPort)
                                   : 8443;
    const QString keysDir = storage.keys;
    const QString certPath = QDir(keysDir).filePath(QStringLiteral("cert.pem"));
    const QString keyPath = QDir(keysDir).filePath(QStringLiteral("key.pem"));
    const QString docsDir = storage.documents;
    const QString jwtPrivatePath = QDir(keysDir).filePath(QStringLiteral("jwt_private.pem"));
    const QString jwtPublicPath = QDir(keysDir).filePath(QStringLiteral("jwt_public.pem"));
    const QString payloadEncryptionPrivatePath =
        QDir(keysDir).filePath(QStringLiteral("server_encryption_private.pem"));
    const QString payloadEncryptionPublicPath =
        QDir(keysDir).filePath(QStringLiteral("server_encryption_public.pem"));
    const QString forumDatabasePath = storage.database;
    const bool requireJwt = environmentFlag("DOCUMENT_SERVER_REQUIRE_JWT", true);
    if (!requireJwt) {
        qCritical() << "Subscription enforcement requires DOCUMENT_SERVER_REQUIRE_JWT=1";
        return 1;
    }
    const bool requirePayloadEncryption = environmentFlag(
        "DOCUMENT_SERVER_REQUIRE_PAYLOAD_ENCRYPTION", true);
    const bool seedForumDemoData = environmentFlag(
        "DOCUMENT_SERVER_FORUM_SEED_DEMO", true);

    if (docsDir.isEmpty() || !isServerDataRoot(docsDir)) {
        qCritical().noquote()
            << QStringLiteral("Server data root is missing or incomplete: %1\n"
                              "Use tools/migrate_storage.py to copy existing data, database and keys, "
                              "or set DOCUMENT_SERVER_DATA_ROOT to a relative or absolute directory containing "
                              "manifest.json, documents.json and dictionaries/.")
                   .arg(docsDir);
        return 1;
    }

    QDir().mkpath(keysDir);

    if (!generateTlsFiles(certPath, keyPath)) {
        qCritical() << "Cannot create a valid localhost TLS certificate in" << keysDir;
        return 1;
    }
    generateJwtKeys(jwtPrivatePath, jwtPublicPath);

    if (!generatePayloadEncryptionKeys(payloadEncryptionPrivatePath,
                                       payloadEncryptionPublicPath)) {
        qCritical() << "Cannot create payload encryption RSA keys in" << keysDir;
        return 1;
    }

    if (!JwtManager::loadKeys(jwtPrivatePath, jwtPublicPath)) {
        qCritical() << "Cannot load JWT keys";
        return 1;
    }

    QFile f(certPath);
    qDebug() << "Cert file exists:" << f.exists() << "Size:" << f.size();

    QFile k(keyPath);
    qDebug() << "Key file exists:" << k.exists() << "Size:" << k.size();

    DocumentServerManager manager(certPath,
                                  keyPath,
                                  docsDir,
                                  requireJwt,
                                  payloadEncryptionPrivatePath,
                                  requirePayloadEncryption,
                                  forumDatabasePath,
                                  seedForumDemoData);
    if (!manager.startServer(serverPort))
        return 1;

    qInfo() << "Server started on port" << serverPort
            << "data root:" << QDir(docsDir).absolutePath()
            << "JWT required:" << requireJwt
            << "payload encryption required:" << requirePayloadEncryption
            << "forum database:" << forumDatabasePath
            << "forum demo seed:" << seedForumDemoData
            << "payload public key:" << payloadEncryptionPublicPath;
    return app.exec();
}
