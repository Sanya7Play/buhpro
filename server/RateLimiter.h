#ifndef RATELIMITER_H
#define RATELIMITER_H

#pragma once

#include <QHash>
#include <QList>
#include <QMutex>
#include <QString>

class RateLimiter
{
public:
    RateLimiter(int maxRequests = 60, int windowSeconds = 60);

    bool allow(const QString &clientKey);
    void setLimits(int maxRequests, int windowSeconds);

private:
    struct Entry {
        QList<qint64> timestamps;
    };

    QHash<QString, Entry> clients;
    QMutex mutex;

    int maxRequests;
    int windowSeconds;

    qint64 now() const;
};

#endif // RATELIMITER_H
