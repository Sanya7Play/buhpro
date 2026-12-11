#ifndef DOCUMENTSTRUCT_H
#define DOCUMENTSTRUCT_H

#pragma once

#include <QString>
#include <QStringList>

struct DocumentRecord
{
    enum class DocumentType {
        Order,
        Recommendation,
        Code,
        Position,
        Indication,
        Letter,
        Instruction,
        Message
    };

    QString docName;
    DocumentType docType = DocumentType::Order;
    int countOfArticle = 0;
    QString version;
    QStringList tags;
    int countOfViews = 0;

    DocumentRecord() = default;

    DocumentRecord(const QString &documentName,
                   DocumentType type,
                   int countOfArt,
                   const QString &ver,
                   const QStringList &tagList,
                   int countOfView)
        : docName(documentName),
          docType(type),
          countOfArticle(countOfArt),
          version(ver),
          tags(tagList),
          countOfViews(countOfView)
    {}
};

#endif // DOCUMENTSTRUCT_H
