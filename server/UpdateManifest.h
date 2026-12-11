#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QVersionNumber>
#include <cmath>

namespace Updates {
inline constexpr qint64 MaxPackageBytes = 1024LL * 1024 * 1024;
inline constexpr qint64 MaxManifestBytes = 256 * 1024;
inline bool validVersion(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral("^(0|[1-9][0-9]{0,4})\\.(0|[1-9][0-9]{0,4})\\.(0|[1-9][0-9]{0,4})$"));
    if (!pattern.match(text).hasMatch()) return false;
    for (const auto &part : text.split('.')) if (part.toInt() > 65535) return false;
    return true;
}
inline bool newer(const QString &candidate, const QString &current)
{
    return validVersion(candidate) && validVersion(current)
        && QVersionNumber::compare(QVersionNumber::fromString(candidate), QVersionNumber::fromString(current)) > 0;
}
inline bool validPlatform(const QString &platform)
{
    return QStringList{"windows-x64", "windows-x86", "windows-arm64", "linux-x64", "linux-arm64", "macos-x64", "macos-arm64"}.contains(platform);
}
struct Release {
    QString version, platform, notes, publishedAt, fileName, sha256, kind;
    qint64 size = 0;
    QString relativePath() const { return "packages/" + sha256 + "/" + fileName; }
    QString downloadPath() const { return "/api/app/v1/" + relativePath(); }
    QJsonObject toJson() const {
        return {{"version",version},{"platform",platform},{"notes",notes},{"publishedAt",publishedAt},
                {"fileName",fileName},{"sha256",sha256},{"kind",kind},{"size",double(size)},{"downloadPath",downloadPath()}};
    }
};
inline bool parseRelease(const QJsonObject &value, Release &r)
{
    r.version = value.value("version").toString(); r.platform = value.value("platform").toString();
    r.notes = value.value("notes").toString(); r.publishedAt = value.value("publishedAt").toString();
    r.fileName = value.value("fileName").toString(); r.sha256 = value.value("sha256").toString();
    r.kind = value.value("kind").toString();
    const double size = value.value("size").toDouble(-1);
    if (!validVersion(r.version) || !validPlatform(r.platform) || r.notes.size() > 16000
        || !QDateTime::fromString(r.publishedAt, Qt::ISODate).isValid()
        || !QRegularExpression("^[a-f0-9]{64}$").match(r.sha256).hasMatch()
        || !QRegularExpression("^[A-Za-z0-9][A-Za-z0-9_.-]{0,119}$").match(r.fileName).hasMatch()
        || !std::isfinite(size) || size < 1 || size > MaxPackageBytes || std::floor(size) != size) return false;
    r.size = qint64(size);
    const bool installer = r.kind == "installer" && r.platform.startsWith("windows-") && r.fileName.endsWith(".exe");
    const bool archive = r.kind == "archive" && (r.fileName.endsWith(".zip") || r.fileName.endsWith(".tar.gz")
        || r.fileName.endsWith(".dmg") || r.fileName.endsWith(".AppImage"));
    return (installer || archive) && (!value.contains("downloadPath") || value.value("downloadPath").toString() == r.downloadPath());
}
}
