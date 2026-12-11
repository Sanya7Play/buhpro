#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>

namespace PersistentStoragePath {
inline QString resolvedPath(QString path)
{
    QStringList missing;
    QFileInfo info(path);
    while (!info.exists()) {
        if (info.isSymLink()) return {}; // A dangling link is not a stable data root.
        const QString parent=info.absolutePath();
        if (parent==path || info.fileName().isEmpty()) return {};
        missing.prepend(info.fileName());path=parent;info.setFile(path);
    }
    QString result=info.canonicalFilePath();
    if (result.isEmpty()) return {};
    for (const QString &part:missing) result=QDir(result).filePath(part);
    return QDir::cleanPath(result);
}

inline bool validate(const QString &input, QString *error=nullptr)
{
    const QString path=QDir::fromNativeSeparators(input.trimmed());
    auto fail=[error](const QString &message){if(error)*error=message;return false;};
    if(path.isEmpty() || path.startsWith(':') || path.contains(QChar::Null))
        return fail(QStringLiteral("Некорректный путь хранения: %1").arg(input));
    const QString resolved=resolvedPath(QDir::cleanPath(QDir::current().absoluteFilePath(path)));
    if(resolved.isEmpty())
        return fail(QStringLiteral("Не удалось определить путь хранения: %1").arg(input));
    if(error)error->clear();
    return true;
}
}
