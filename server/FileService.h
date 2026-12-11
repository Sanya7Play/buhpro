#ifndef FILESERVICE_H
#define FILESERVICE_H

#pragma once

#include <QByteArray>
#include <QString>

class FileService
{
public:
    explicit FileService(const QString &documentRoot,
                         qint64 maxFileSizeBytes = 50LL * 1024LL * 1024LL);

    QString rootPath() const;

    bool loadDocument(const QString &requestedName,
                      QByteArray &outData,
                      QString &outMimeType,
                      QString &outSafeFileName,
                      QString *errorMessage = nullptr) const;

private:
    QString documentRoot;
    qint64 maxFileSizeBytes;

    bool resolveSafePath(const QString &requestedName,
                         QString &outAbsolutePath,
                         QString &outSafeFileName,
                         QString *errorMessage) const;
};

#endif // FILESERVICE_H
