#include "FileService.h"
#include "PersistentStoragePath.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QCoreApplication>
#include <QUrl>
#include <QDebug>

FileService::FileService(const QString &documentRoot, qint64 maxFileSizeBytes)
    : documentRoot(documentRoot.trimmed()),
      maxFileSizeBytes(maxFileSizeBytes)
{
}

QString FileService::rootPath() const
{
    return documentRoot;
}

bool FileService::resolveSafePath(const QString &requestedName,
                                  QString &outAbsolutePath,
                                  QString &outSafeFileName,
                                  QString *errorMessage) const
{
    if(!PersistentStoragePath::validate(documentRoot,errorMessage))return false;
    QString normalized = requestedName.trimmed();
    normalized.replace('\\', '/');

    // Если вдруг сюда прилетел URL-путь вида /documents/test.pdf,
    // а не просто test.pdf
    const QString routePrefix = "/documents/";
    if (normalized.startsWith(routePrefix)) {
        normalized = normalized.mid(routePrefix.length());
    }

    // Декодируем URL-символы: %20 -> пробел и т.д.
    normalized = QUrl::fromPercentEncoding(normalized.toUtf8());

    normalized.replace('\\', '/');
    normalized = QDir::cleanPath(normalized);

    if (normalized.isEmpty() || normalized == ".") {
        if (errorMessage) *errorMessage = "empty document name";
        return false;
    }

    // Запрещаем абсолютные пути и выход из document root
    if (QDir::isAbsolutePath(normalized) ||
        normalized == ".." ||
        normalized.startsWith("../") ||
        normalized.contains("/../")) {
        if (errorMessage) *errorMessage = "path traversal attempt";
        return false;
    }

    QDir rootDir(documentRoot);

    const QString canonicalRoot = QDir::fromNativeSeparators(rootDir.canonicalPath());

    if (canonicalRoot.isEmpty()) {
        if (errorMessage) *errorMessage = "document root does not exist";
        return false;
    }

    const QString absolutePath = rootDir.absoluteFilePath(normalized);
    QFileInfo fileInfo(absolutePath);

    if (!fileInfo.exists() || !fileInfo.isFile()) {
        if (errorMessage) *errorMessage = "file not found";
        return false;
    }

    if (!fileInfo.isReadable()) {
        if (errorMessage) *errorMessage = "file is not readable";
        return false;
    }

    if (fileInfo.size() > maxFileSizeBytes) {
        if (errorMessage) *errorMessage = "file is too large";
        return false;
    }

    const QString canonicalFile = QDir::fromNativeSeparators(fileInfo.canonicalFilePath());

    if (canonicalFile.isEmpty()) {
        if (errorMessage) *errorMessage = "file path cannot be resolved";
        return false;
    }

    QString rootPrefix = canonicalRoot;
    if (!rootPrefix.endsWith('/')) {
        rootPrefix += '/';
    }

#ifdef Q_OS_WIN
    const bool insideRoot = canonicalFile.startsWith(rootPrefix, Qt::CaseInsensitive);
#else
    const bool insideRoot = canonicalFile.startsWith(rootPrefix);
#endif

    if (!insideRoot) {
        if (errorMessage) *errorMessage = "file is outside document root";

        qWarning() << "Document root:" << canonicalRoot;
        qWarning() << "Requested name:" << requestedName;
        qWarning() << "Normalized name:" << normalized;
        qWarning() << "Absolute path:" << absolutePath;
        qWarning() << "Canonical file:" << canonicalFile;

        return false;
    }

    outAbsolutePath = canonicalFile;
    outSafeFileName = fileInfo.fileName();

    return true;
}
bool FileService::loadDocument(const QString &requestedName,
                               QByteArray &outData,
                               QString &outMimeType,
                               QString &outSafeFileName,
                               QString *errorMessage) const
{
    outData.clear();
    outMimeType.clear();
    outSafeFileName.clear();

    QString absolutePath;
    if (!resolveSafePath(requestedName, absolutePath, outSafeFileName, errorMessage))
        return false;

    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) *errorMessage = file.errorString();
        return false;
    }

    outData = file.readAll();

    QMimeDatabase mimeDb;
    outMimeType = mimeDb.mimeTypeForFile(absolutePath).name();
    if (outMimeType.isEmpty())
        outMimeType = "application/octet-stream";

    return true;
}
