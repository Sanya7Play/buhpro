#pragma once
#include <QJsonObject>
#include <QString>

struct ServerStoragePaths {
    QString root, documents, database, keys, reports, updates;
    static bool resolve(ServerStoragePaths &paths, QString *error);
    QJsonObject toJson() const;
};
