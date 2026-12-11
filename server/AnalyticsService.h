#pragma once
#include "ForumService.h"
#include "RateLimiter.h"
#include <QSqlDatabase>

// Uses AuthService's connection, on the server event-loop thread.
class AnalyticsService {
public:
    static bool initialize(QSqlDatabase db, QString *error);
    void collect(QSqlDatabase db, const ForumRequest &request, ForumResponse &response);
private:
    RateLimiter m_limiter{30, 60};
};
