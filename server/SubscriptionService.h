#pragma once

#include <QJsonObject>
#include <QSqlDatabase>
#include <QString>

class SubscriptionService {
public:
    static bool initialize(QSqlDatabase &db, QString *error);
    // Must run inside the account-creation transaction.
    static bool startTrial(QSqlDatabase &db, const QString &userId);
    static bool applyPayment(QSqlDatabase &db, const QString &paymentId,
                             const QString &userId, qint64 amountKopecks,
                             QString *error = nullptr);
    // Returns false only on a storage error. Missing/expired access is a valid result.
    static bool read(QSqlDatabase &db, const QString &userId,
                     QJsonObject &subscription, QString *error = nullptr);
};
