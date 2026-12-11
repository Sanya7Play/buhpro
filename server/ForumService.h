#pragma once

#include "ForumRepository.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>

struct ForumRequest
{
    QString method;
    QString target;
    QString path;
    QHash<QString, QString> headers;
    QByteArray body;
    QJsonObject authPayload;
};

struct ForumResponse
{
    int statusCode = 200;
    QByteArray reasonPhrase = QByteArrayLiteral("OK");
    QJsonObject body;
    QList<QPair<QByteArray, QByteArray>> headers;
};

class ForumService
{
public:
    ForumService(const QString &databasePath, bool seedDemoData);

    bool initialize(QString *errorMessage = nullptr);
    bool isReady() const;
    QString databasePath() const;

    bool handle(const ForumRequest &request, ForumResponse &response);

private:
    struct Actor {
        QString id;
        QString displayName;
        QString avatarColor;
    };

    static Actor actorFromPayload(const QJsonObject &payload);
    static QJsonObject parseJsonBody(const ForumRequest &request,
                                     bool &ok,
                                     QString &errorMessage);
    static QString queryValue(const ForumRequest &request, const QString &name);
    static int queryInt(const ForumRequest &request,
                        const QString &name,
                        int defaultValue,
                        int minimum,
                        int maximum);
    static qint64 queryInt64(const ForumRequest &request,
                            const QString &name,
                            qint64 defaultValue,
                            qint64 minimum);
    static QStringList jsonStringList(const QJsonValue &value);
    static bool validClientId(const QString &value);
    static QByteArray reasonForStatus(int statusCode);

    static void setErrorResponse(ForumResponse &response,
                                 int statusCode,
                                 const QString &code,
                                 const QString &message);
    static int statusForRepositoryError(const QString &error);
    static QString codeForRepositoryError(const QString &error);

    bool handleProfile(const ForumRequest &request, ForumResponse &response);
    bool handleGet(const ForumRequest &request, ForumResponse &response);
    bool handlePost(const ForumRequest &request, ForumResponse &response);
    bool handleCreateTopic(const ForumRequest &request, ForumResponse &response);
    bool handleCreatePost(const ForumRequest &request,
                          const QString &topicId,
                          ForumResponse &response);
    bool handleSetPostLike(const ForumRequest &request,
                           const QString &postId,
                           ForumResponse &response);
    bool handleSetSolution(const ForumRequest &request,
                           const QString &topicId,
                           ForumResponse &response);

    ForumRepository m_repository;
    bool m_seedDemoData = true;
    bool m_ready = false;
};
