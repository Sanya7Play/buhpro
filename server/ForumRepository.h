#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

class ForumRepository
{
public:
    explicit ForumRepository(const QString &databasePath);
    ~ForumRepository();

    ForumRepository(const ForumRepository &) = delete;
    ForumRepository &operator=(const ForumRepository &) = delete;

    bool open(bool seedDemoData, QString *errorMessage = nullptr);
    bool isOpen() const;
    QString databasePath() const;

    QJsonObject userProfile(const QString &userId, const QString &name,
                            const QString &color, QString *errorMessage = nullptr);
    bool updateUserProfile(const QString &userId, const QString &name,
                           const QString &color, const QJsonObject &patch,
                           QJsonObject &result, QString *errorMessage = nullptr);

    QJsonArray categories(QString *errorMessage = nullptr) const;
    QJsonObject listTopics(const QString &category,
                           const QString &tag,
                           const QString &search,
                           const QString &sort,
                           const QString &cursor,
                           int limit,
                           const QString &userId,
                           QString *errorMessage = nullptr) const;
    QJsonObject topic(const QString &topicId,
                      const QString &userId,
                      QString *errorMessage = nullptr) const;
    QJsonArray posts(const QString &topicId,
                     int limit,
                     int offset,
                     const QString &userId,
                     const QString &sort,
                     QString *errorMessage = nullptr) const;
    QJsonArray popularTopics(int limit, QString *errorMessage = nullptr) const;
    QJsonArray latestReplies(const QString &userId,
                             int limit,
                             QString *errorMessage = nullptr) const;
    QJsonArray popularTags(int limit, QString *errorMessage = nullptr) const;

    bool createTopic(const QString &topicId,
                     const QString &authorId,
                     const QString &authorName,
                     const QString &avatarColor,
                     const QString &categoryId,
                     const QString &title,
                     const QString &body,
                     const QStringList &tags,
                     QJsonObject &outTopic,
                     QString *errorMessage = nullptr);
    bool createPost(const QString &postId,
                    const QString &topicId,
                    const QString &authorId,
                    const QString &authorName,
                    const QString &avatarColor,
                    const QString &body,
                    const QString &replyToId,
                    QJsonObject &outPost,
                    QString *errorMessage = nullptr);
    bool incrementView(const QString &topicId,
                       QJsonObject &outResult,
                       QString *errorMessage = nullptr);
    bool markRead(const QString &userId,
                  const QString &topicId,
                  QString *errorMessage = nullptr);
    bool setPostLiked(const QString &postId,
                      const QString &userId,
                      const QString &displayName,
                      const QString &avatarColor,
                      bool liked,
                      QJsonObject &outResult,
                      QString *errorMessage = nullptr);
    bool setAcceptedPost(const QString &topicId,
                         const QString &postId,
                         const QString &userId,
                         QJsonObject &outResult,
                         QString *errorMessage = nullptr);

    QJsonObject changes(qint64 afterCursor,
                        int limit,
                        QString *errorMessage = nullptr) const;
    qint64 currentChangeCursor(QString *errorMessage = nullptr) const;

    bool findIdempotentResponse(const QString &requestId,
                                QJsonObject &outResponse,
                                QString *errorMessage = nullptr) const;
    bool storeIdempotentResponse(const QString &requestId,
                                 const QJsonObject &response,
                                 QString *errorMessage = nullptr);

private:
    bool createSchema(QString *errorMessage);
    bool ensureColumn(const QString &table,
                      const QString &column,
                      const QString &definition,
                      QString *errorMessage);
    bool upsertCategories(QString *errorMessage);
    bool seed(QString *errorMessage);
    bool execStatement(const QString &sql, QString *errorMessage) const;
    bool ensureUser(const QString &id,
                    const QString &displayName,
                    const QString &avatarColor,
                    QString *errorMessage);
    bool appendChange(const QString &entityType,
                      const QString &entityId,
                      const QString &operation,
                      QString *errorMessage);

    QJsonObject topicFromQuery(class QSqlQuery &query,
                               const QString &userId,
                               QString *errorMessage) const;
    QJsonObject postById(const QString &postId,
                         const QString &userId,
                         QString *errorMessage) const;
    QJsonArray tagsForTopic(const QString &topicId, QString *errorMessage) const;
    bool isTopicUnread(const QString &topicId,
                       const QString &lastPostAt,
                       const QString &userId,
                       QString *errorMessage) const;

    static QString nowUtc();
    static QString previewFromBody(const QString &body);
    static QString normalizedSearchText(const QString &value);
    static QString tagSlug(const QString &value);
    static int cursorOffset(const QString &cursor);
    static QString encodeCursor(int offset);
    static void setError(QString *errorMessage, const QString &message);

    QString m_databasePath;
    QString m_connectionName;
    QSqlDatabase m_database;
};
