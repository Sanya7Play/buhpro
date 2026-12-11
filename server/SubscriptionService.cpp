#include "SubscriptionService.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

bool SubscriptionService::applyPayment(QSqlDatabase &db, const QString &paymentId,
                                       const QString &userId, qint64 amountKopecks,
                                       QString *error)
{
    constexpr qint64 subscriptionPriceKopecks = 19900;
    constexpr qint64 billingPeriodSeconds = 30LL * 24 * 60 * 60;
    if (amountKopecks != subscriptionPriceKopecks || paymentId.isEmpty()
        || paymentId.size() > 100 || userId.isEmpty() || userId.size() > 100) {
        if (error) *error = QStringLiteral("Invalid payment data");
        return false;
    }
    if (!db.transaction()) {
        if (error) *error = db.lastError().text();
        return false;
    }

    const QString eventId = QStringLiteral("yookassa:") + paymentId;
    QSqlQuery existing(db);
    existing.prepare("SELECT user_id FROM auth_subscription_events WHERE event_id=?");
    existing.addBindValue(eventId);
    if (!existing.exec()) {
        if (error) *error = existing.lastError().text();
        db.rollback();
        return false;
    }
    if (existing.next()) {
        const bool sameUser = existing.value(0).toString() == userId;
        db.rollback();
        if (!sameUser && error) *error = QStringLiteral("Payment was already applied to another account");
        return sameUser;
    }

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    qint64 startsAt = now;
    QSqlQuery current(db);
    current.prepare("SELECT status, expires_at FROM auth_subscriptions WHERE user_id=?");
    current.addBindValue(userId);
    if (!current.exec()) {
        if (error) *error = current.lastError().text();
        db.rollback();
        return false;
    }
    if (current.next()) {
        const QString status = current.value(0).toString();
        const qint64 expiresAt = current.value(1).toLongLong();
        if ((status == QStringLiteral("active") || status == QStringLiteral("trialing"))
            && expiresAt > now) startsAt = expiresAt;
    }
    const qint64 expiresAt = startsAt + billingPeriodSeconds;

    QSqlQuery upsert(db);
    upsert.prepare("INSERT INTO auth_subscriptions(user_id,status,starts_at,expires_at,updated_at) "
                   "VALUES(?, 'active', ?, ?, ?) ON CONFLICT(user_id) DO UPDATE SET "
                   "status='active', starts_at=excluded.starts_at, expires_at=excluded.expires_at, "
                   "updated_at=excluded.updated_at");
    upsert.addBindValue(userId);
    upsert.addBindValue(startsAt);
    upsert.addBindValue(expiresAt);
    upsert.addBindValue(now);
    if (!upsert.exec()) {
        if (error) *error = upsert.lastError().text();
        db.rollback();
        return false;
    }

    const QJsonObject payload{{"provider", "yookassa"}, {"paymentId", paymentId},
                              {"amountKopecks", amountKopecks}, {"startsAt", startsAt},
                              {"expiresAt", expiresAt}};
    QSqlQuery event(db);
    event.prepare("INSERT INTO auth_subscription_events(event_id,user_id,action,payload,created_at) "
                  "VALUES(?, ?, 'grant', ?, ?)");
    event.addBindValue(eventId);
    event.addBindValue(userId);
    event.addBindValue(QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)));
    event.addBindValue(now);
    if (!event.exec() || !db.commit()) {
        if (error) *error = event.lastError().text().isEmpty() ? db.lastError().text() : event.lastError().text();
        db.rollback();
        return false;
    }
    return true;
}

bool SubscriptionService::startTrial(QSqlDatabase &db, const QString &userId)
{
    constexpr qint64 trialDurationSeconds = 30LL * 24 * 60 * 60;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const qint64 expiresAt = now + trialDurationSeconds;

    QSqlQuery subscription(db);
    subscription.prepare("INSERT INTO auth_subscriptions(user_id,status,starts_at,expires_at,updated_at) "
                         "VALUES(?, 'trialing', ?, ?, ?)");
    subscription.addBindValue(userId);
    subscription.addBindValue(now);
    subscription.addBindValue(expiresAt);
    subscription.addBindValue(now);
    if (!subscription.exec()) return false;

    const QJsonObject payload{{"status", "trialing"}, {"startsAt", now}, {"expiresAt", expiresAt}};
    QSqlQuery event(db);
    event.prepare("INSERT INTO auth_subscription_events(event_id,user_id,action,payload,created_at) "
                  "VALUES(?, ?, 'grant', ?, ?)");
    event.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
    event.addBindValue(userId);
    event.addBindValue(QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)));
    event.addBindValue(now);
    return event.exec();
}

bool SubscriptionService::initialize(QSqlDatabase &db, QString *error)
{
    QFile schema(QStringLiteral(":/subscriptions/001_subscriptions.sql"));
    if (!schema.open(QIODevice::ReadOnly)) {
        if (error) *error = schema.errorString();
        return false;
    }
    if (!db.transaction()) {
        if (error) *error = db.lastError().text();
        return false;
    }
    const QStringList statements = QString::fromUtf8(schema.readAll()).split(';');
    for (const QString &statement : statements) {
        if (statement.trimmed().isEmpty()) continue;
        QSqlQuery query(db);
        if (!query.exec(statement)) {
            if (error) *error = query.lastError().text();
            db.rollback();
            return false;
        }
    }
    if (!db.commit()) {
        if (error) *error = db.lastError().text();
        db.rollback();
        return false;
    }
    return true;
}

bool SubscriptionService::read(QSqlDatabase &db, const QString &userId,
                               QJsonObject &subscription, QString *error)
{
    // Always query the shared database, never cache access in the JWT.
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    subscription = {{"active", false}, {"status", "none"}, {"serverTime", now},
                    {"startsAt", QJsonValue::Null}, {"expiresAt", QJsonValue::Null},
                    {"remainingSeconds", 0}};
    QSqlQuery query(db);
    query.prepare("SELECT status, starts_at, expires_at FROM auth_subscriptions WHERE user_id=?");
    query.addBindValue(userId);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    if (!query.next()) return true;

    const QString storedStatus = query.value(0).toString();
    const qint64 starts = query.value(1).toLongLong();
    const qint64 expires = query.value(2).toLongLong();
    const bool eligible = storedStatus == "active" || storedStatus == "trialing";
    const bool active = eligible && starts <= now && now < expires;
    const QString status = !eligible ? QStringLiteral("revoked")
        : now >= expires ? QStringLiteral("expired")
        : starts > now ? QStringLiteral("scheduled") : storedStatus;
    subscription.insert("active", active);
    subscription.insert("status", status);
    subscription.insert("startsAt", starts);
    subscription.insert("expiresAt", expires);
    subscription.insert("remainingSeconds", active ? expires - now : qint64(0));
    return true;
}
