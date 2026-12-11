#include "RateLimiter.h"

#include <QDateTime>
#include <QMutexLocker>

RateLimiter::RateLimiter(int maxRequests, int windowSeconds)
    : maxRequests(maxRequests),
      windowSeconds(windowSeconds)
{
}

void RateLimiter::setLimits(int maxReq, int windowSec)
{
    QMutexLocker locker(&mutex);
    maxRequests = maxReq;
    windowSeconds = windowSec;
}

qint64 RateLimiter::now() const
{
    return QDateTime::currentSecsSinceEpoch();
}

bool RateLimiter::allow(const QString &clientKey)
{
    QMutexLocker locker(&mutex);

    const qint64 currentTime = now();
    auto &entry = clients[clientKey];

    while (!entry.timestamps.isEmpty() &&
           currentTime - entry.timestamps.first() >= windowSeconds) {
        entry.timestamps.removeFirst();
    }

    if (entry.timestamps.size() >= maxRequests)
        return false;

    entry.timestamps.append(currentTime);

    // Простая очистка, чтобы QHash не рос бесконечно на большом числе IP.
    for (auto it = clients.begin(); it != clients.end(); ) {
        while (!it->timestamps.isEmpty() &&
               currentTime - it->timestamps.first() >= windowSeconds) {
            it->timestamps.removeFirst();
        }

        if (it->timestamps.isEmpty())
            it = clients.erase(it);
        else
            ++it;
    }

    return true;
}
