#include "ServerStoragePaths.h"
#include "PersistentStoragePath.h"

namespace {
// Existing data in the working directory takes priority. A fresh portable
// installation stores data next to the executable, as in the original server.
QString portablePath(const QString &relative)
{
    const QString current = QDir::current().filePath(relative);
    if (QFileInfo::exists(current) || QFileInfo(current).isSymLink())
        return current;
    return QDir(QCoreApplication::applicationDirPath()).filePath(relative);
}

QString portableDocuments()
{
    const QDir app(QCoreApplication::applicationDirPath());
    const QStringList candidates = {
        QDir::current().filePath("server_data"), app.filePath("server_data"),
        app.filePath("../server_data"), app.filePath("../../server_data")
    };
    for (const QString &candidate : candidates) {
        const QDir root(candidate);
        if (QFileInfo::exists(root.filePath("manifest.json"))
            && QFileInfo::exists(root.filePath("documents.json"))
            && QFileInfo::exists(root.filePath("dictionaries/dictionaries.json")))
            return candidate;
    }
    return app.filePath("server_data");
}
bool configured(const char *variable,const QString &fallback,QString &result,QString *error)
{
    const QString raw=qEnvironmentVariableIsSet(variable)?qEnvironmentVariable(variable).trimmed():fallback;
    if(!PersistentStoragePath::validate(raw,error)) {
        if(error)*error=QString::fromLatin1(variable)+": "+*error;
        return false;
    }
    // Relative environment settings resolve against the working directory.
    // Services receive absolute paths for reliable containment checks.
    result=QDir::cleanPath(QDir::current().absoluteFilePath(QDir::fromNativeSeparators(raw)));return true;
}
}

bool ServerStoragePaths::resolve(ServerStoragePaths &p,QString *error)
{
    const bool customRoot=qEnvironmentVariableIsSet("DOCUMENT_SERVER_STORAGE_ROOT");
    if(!configured("DOCUMENT_SERVER_STORAGE_ROOT",QCoreApplication::applicationDirPath(),p.root,error))return false;
    const QDir root(p.root);
    // Preserve the common-root layout if an existing installation explicitly
    // configures it, so the website and the server keep using the same database.
    return configured("DOCUMENT_SERVER_DATA_ROOT",customRoot?root.filePath("documents"):portableDocuments(),p.documents,error)
        && configured("DOCUMENT_SERVER_FORUM_DB_PATH",customRoot?root.filePath("forum/forum.sqlite"):portablePath("forum_data/forum.sqlite"),p.database,error)
        && configured("DOCUMENT_SERVER_KEYS_ROOT",customRoot?root.filePath("keys"):portablePath("keys"),p.keys,error)
        && configured("DOCUMENT_SERVER_UPDATES_ROOT",customRoot?root.filePath("updates"):portablePath("updates"),p.updates,error)
        && configured("ANALYTICS_REPORT_DIR",customRoot?root.filePath("reports"):portablePath("reports"),p.reports,error);
}

QJsonObject ServerStoragePaths::toJson() const
{
    return {{"storageRoot",root},{"documents",documents},{"forumDatabase",database},
            {"keys",keys},{"reports",reports},{"updates",updates}};
}
