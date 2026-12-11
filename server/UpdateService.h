#pragma once
#include "UpdateManifest.h"
#include <QMap>

class UpdateService {
public:
    int check(const QString &platform, const QString &current, QJsonObject &response) const;
    QString package(const QString &requestPath, Updates::Release &release) const;
private:
    bool catalog(QString &root, QMap<QString, Updates::Release> &releases) const;
    QString packagePath(const QString &root, const Updates::Release &release) const;
};
