#include "DocumentModel.h"

DocumentModel::DocumentModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int DocumentModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;

    return documentRecords.count();
}

QVariant DocumentModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};

    if (index.row() < 0 || index.row() >= documentRecords.count())
        return {};

    const DocumentRecord &record = documentRecords.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
    case DocNameRole:
        return record.docName;
    case DocTypeRole:
        return static_cast<int>(record.docType);
    case CountOfArticleRole:
        return record.countOfArticle;
    case VersionRole:
        return record.version;
    case TagsRole:
        return record.tags;
    case CountOfViewsRole:
        return record.countOfViews;
    default:
        return {};
    }
}

QHash<int, QByteArray> DocumentModel::roleNames() const
{
    return {
        {DocNameRole, "docName"},
        {DocTypeRole, "docType"},
        {CountOfArticleRole, "countOfArticle"},
        {VersionRole, "version"},
        {TagsRole, "tags"},
        {CountOfViewsRole, "countOfViews"}
    };
}

void DocumentModel::appendRecord(const QString &documentName,
                                 DocumentRecord::DocumentType type,
                                 int countOfArt,
                                 const QString &ver,
                                 const QStringList &tags,
                                 int countOfView)
{
    const int newRow = documentRecords.count();

    beginInsertRows(QModelIndex(), newRow, newRow);
    documentRecords.append(DocumentRecord(documentName, type, countOfArt, ver, tags, countOfView));
    endInsertRows();
}

void DocumentModel::clear()
{
    beginResetModel();
    documentRecords.clear();
    endResetModel();
}
