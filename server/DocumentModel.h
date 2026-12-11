#ifndef DOCUMENTMODEL_H
#define DOCUMENTMODEL_H

#pragma once

#include <QAbstractListModel>
#include <QObject>

#include "DocumentStruct.h"

class DocumentModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        DocNameRole = Qt::UserRole + 1,
        DocTypeRole,
        CountOfArticleRole,
        VersionRole,
        TagsRole,
        CountOfViewsRole
    };

    explicit DocumentModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void appendRecord(const QString &documentName,
                      DocumentRecord::DocumentType type,
                      int countOfArt,
                      const QString &ver,
                      const QStringList &tags,
                      int countOfView);
    void clear();

private:
    QList<DocumentRecord> documentRecords;
};

#endif // DOCUMENTMODEL_H
