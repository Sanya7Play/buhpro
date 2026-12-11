#pragma once
#include "ForumService.h"
#include "RateLimiter.h"
#include "AnalyticsService.h"
#include <QSqlDatabase>

// Owned by HttpServer; all calls run on its event-loop thread, like ForumService.
class AuthService {
public:
    explicit AuthService(const QString &databasePath);
    ~AuthService();
    bool initialize(QString *error);
    bool isSessionActive(const QJsonObject &payload);
    bool requireSubscription(const QJsonObject &payload, ForumResponse &response);
    void handleSubscription(const ForumRequest &request, ForumResponse &response);
    void handle(const ForumRequest &request, const QString &peerIp, ForumResponse &response);
    void handleSupport(const ForumRequest &request, ForumResponse &response);
    void handleAnalytics(const ForumRequest &request, ForumResponse &response);
private:
    AnalyticsService m_analytics;
    void issueSession(const QString &id,const QString &name,const QString &email,QString refresh,ForumResponse &response);
    QSqlDatabase m_db;
    QString m_path, m_connection;
    RateLimiter m_ipLimiter{12,60};
    RateLimiter m_globalLimiter{60,60};
    RateLimiter m_refreshLimiter{60,60};
    RateLimiter m_supportLimiter{5,60};
    bool m_ready = false;
};
