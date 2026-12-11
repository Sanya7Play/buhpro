#include "UpdateService.h"
#include "ServerStoragePaths.h"
#include "PersistentStoragePath.h"
#include <QFile>
#include <QJsonDocument>

bool UpdateService::catalog(QString &root, QMap<QString, Updates::Release> &releases) const
{
    ServerStoragePaths paths;
    QString error;
    if (!ServerStoragePaths::resolve(paths, &error)) return false;
    root = paths.updates;
    const QString path = QDir(root).filePath("releases.json");
    if (!PersistentStoragePath::validate(path)) return false;
    if (!QFileInfo::exists(path)) return !QFileInfo(path).isSymLink();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > Updates::MaxManifestBytes) return false;
    const auto doc = QJsonDocument::fromJson(file.readAll());
    const auto object = doc.object();
    if (!doc.isObject() || object.value("schemaVersion").toInt() != 1 || !object.value("releases").isObject()) return false;
    const auto entries = object.value("releases").toObject();
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        Updates::Release release;
        if (!it.value().isObject() || !Updates::parseRelease(it.value().toObject(), release) || release.platform != it.key()) return false;
        releases.insert(it.key(), release);
    }
    return true;
}

QString UpdateService::packagePath(const QString &root, const Updates::Release &r) const
{
    const QString path = QDir(root).filePath(r.relativePath());
    QFileInfo info(path);
    if (!PersistentStoragePath::validate(path) || info.isSymLink() || !info.isFile() || info.size() != r.size) return {};
    const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
    const QString relative = QDir(canonicalRoot).relativeFilePath(info.canonicalFilePath());
    if (canonicalRoot.isEmpty() || QDir::isAbsolutePath(relative) || relative == ".." || relative.startsWith("../")) return {};
    return info.canonicalFilePath();
}

int UpdateService::check(const QString &platform, const QString &current, QJsonObject &response) const
{
    if (!Updates::validPlatform(platform) || !Updates::validVersion(current)) {
        response = {{"error", "invalid platform or version"}}; return 400;
    }
    QString root;
    QMap<QString, Updates::Release> releases;
    if (!catalog(root, releases)) { response = {{"error", "update catalog unavailable"}}; return 503; }
    response = {{"schemaVersion",1},{"available",false}};
    if (!releases.contains(platform) || !Updates::newer(releases[platform].version, current)) return 200;
    const auto &r = releases[platform];
    if (packagePath(root, r).isEmpty()) { response = {{"error", "update package unavailable"}}; return 503; }
    response.insert("available", true); response.insert("release", r.toJson());
    return 200;
}

QString UpdateService::package(const QString &requestPath, Updates::Release &release) const
{
    QString root;
    QMap<QString, Updates::Release> releases;
    if (!catalog(root, releases)) return {};
    for (const auto &r : releases) {
        if (requestPath == r.downloadPath()) { release = r; return packagePath(root, r); }
    }
    return {};
}
