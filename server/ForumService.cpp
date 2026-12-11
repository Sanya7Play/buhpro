#include "ForumService.h"

#include <QCryptographicHash>
#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>

ForumService::ForumService(const QString &databasePath, bool seedDemoData)
    : m_repository(databasePath),
      m_seedDemoData(seedDemoData)
{
}

bool ForumService::initialize(QString *errorMessage)
{
    m_ready = m_repository.open(m_seedDemoData, errorMessage);
    return m_ready;
}

bool ForumService::isReady() const
{
    return m_ready && m_repository.isOpen();
}

QString ForumService::databasePath() const
{
    return m_repository.databasePath();
}

ForumService::Actor ForumService::actorFromPayload(const QJsonObject &payload)
{
    Actor actor;
    actor.id = payload.value(QStringLiteral("sub")).toString().trimmed();
    if (actor.id.isEmpty())
        actor.id = QStringLiteral("demo-user");

    actor.displayName = payload.value(QStringLiteral("name")).toString().trimmed();
    if (actor.displayName.isEmpty()) {
        actor.displayName = payload.value(QStringLiteral("display_name"))
                                .toString().trimmed();
    }
    if (actor.displayName.isEmpty()) {
        actor.displayName = payload.value(QStringLiteral("preferred_username"))
                                .toString().trimmed();
    }
    if (actor.displayName.isEmpty())
        actor.displayName = actor.id == QStringLiteral("demo-user")
                                ? QStringLiteral("Пользователь")
                                : actor.id;

    static const QStringList palette = {
        QStringLiteral("#7650C6"), QStringLiteral("#5E9BAD"),
        QStringLiteral("#2998CF"), QStringLiteral("#8C72D5"),
        QStringLiteral("#7D8588"), QStringLiteral("#55A4C8")
    };
    const QByteArray digest = QCryptographicHash::hash(actor.id.toUtf8(),
                                                       QCryptographicHash::Sha256);
    const int paletteIndex = digest.isEmpty()
                                 ? 0
                                 : static_cast<unsigned char>(digest.at(0)) % palette.size();
    actor.avatarColor = palette.at(paletteIndex);
    return actor;
}

QJsonObject ForumService::parseJsonBody(const ForumRequest &request,
                                        bool &ok,
                                        QString &errorMessage)
{
    ok = false;
    errorMessage.clear();
    const QString contentType = request.headers.value(QStringLiteral("content-type"));
    if (!contentType.startsWith(QStringLiteral("application/json"),
                                Qt::CaseInsensitive)) {
        errorMessage = QStringLiteral("Ожидается Content-Type: application/json");
        return {};
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(request.body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        errorMessage = QStringLiteral("Тело запроса должно содержать корректный JSON-объект");
        return {};
    }
    ok = true;
    return document.object();
}

QString ForumService::queryValue(const ForumRequest &request, const QString &name)
{
    const QUrl url = QUrl::fromEncoded(request.target.toUtf8(), QUrl::StrictMode);
    return QUrlQuery(url).queryItemValue(name, QUrl::FullyDecoded).trimmed();
}

int ForumService::queryInt(const ForumRequest &request,
                           const QString &name,
                           int defaultValue,
                           int minimum,
                           int maximum)
{
    bool ok = false;
    const int value = queryValue(request, name).toInt(&ok);
    return ok ? std::clamp(value, minimum, maximum) : defaultValue;
}

qint64 ForumService::queryInt64(const ForumRequest &request,
                               const QString &name,
                               qint64 defaultValue,
                               qint64 minimum)
{
    bool ok = false;
    const qint64 value = queryValue(request, name).toLongLong(&ok);
    return ok ? qMax(minimum, value) : defaultValue;
}

QStringList ForumService::jsonStringList(const QJsonValue &value)
{
    QStringList result;
    if (!value.isArray())
        return result;
    for (const QJsonValue &entry : value.toArray()) {
        const QString text = entry.toString().trimmed();
        if (!text.isEmpty() && !result.contains(text, Qt::CaseInsensitive))
            result.append(text);
        if (result.size() >= 8)
            break;
    }
    return result;
}

bool ForumService::validClientId(const QString &value)
{
    static const QRegularExpression expression(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_-]{7,79}$"));
    return expression.match(value).hasMatch();
}

QByteArray ForumService::reasonForStatus(int statusCode)
{
    switch (statusCode) {
    case 200: return QByteArrayLiteral("OK");
    case 201: return QByteArrayLiteral("Created");
    case 400: return QByteArrayLiteral("Bad Request");
    case 403: return QByteArrayLiteral("Forbidden");
    case 404: return QByteArrayLiteral("Not Found");
    case 409: return QByteArrayLiteral("Conflict");
    case 413: return QByteArrayLiteral("Payload Too Large");
    case 415: return QByteArrayLiteral("Unsupported Media Type");
    case 422: return QByteArrayLiteral("Unprocessable Content");
    case 500: return QByteArrayLiteral("Internal Server Error");
    case 503: return QByteArrayLiteral("Service Unavailable");
    default: return QByteArrayLiteral("Error");
    }
}

void ForumService::setErrorResponse(ForumResponse &response,
                                    int statusCode,
                                    const QString &code,
                                    const QString &message)
{
    response.statusCode = statusCode;
    response.reasonPhrase = reasonForStatus(statusCode);
    response.body = QJsonObject{
        {QStringLiteral("error"), message},
        {QStringLiteral("code"), code}
    };
}

int ForumService::statusForRepositoryError(const QString &error)
{
    if (error.contains(QStringLiteral("not found"), Qt::CaseInsensitive))
        return 404;
    if (error.contains(QStringLiteral("closed"), Qt::CaseInsensitive))
        return 409;
    if (error.contains(QStringLiteral("only topic author"), Qt::CaseInsensitive))
        return 403;
    if (error.contains(QStringLiteral("cannot be solution"), Qt::CaseInsensitive))
        return 422;
    if (error.contains(QStringLiteral("UNIQUE constraint"), Qt::CaseInsensitive))
        return 409;
    return 500;
}

QString ForumService::codeForRepositoryError(const QString &error)
{
    if (error == QStringLiteral("topic not found"))
        return QStringLiteral("topic_not_found");
    if (error == QStringLiteral("post not found")
        || error == QStringLiteral("reply target not found")) {
        return QStringLiteral("post_not_found");
    }
    if (error == QStringLiteral("category not found"))
        return QStringLiteral("category_not_found");
    if (error == QStringLiteral("topic is closed"))
        return QStringLiteral("topic_closed");
    if (error == QStringLiteral("only topic author can select solution"))
        return QStringLiteral("solution_forbidden");
    if (error == QStringLiteral("opening post cannot be solution"))
        return QStringLiteral("invalid_solution");
    if (error.contains(QStringLiteral("UNIQUE constraint"), Qt::CaseInsensitive))
        return QStringLiteral("duplicate_id");
    return QStringLiteral("forum_database_error");
}

bool ForumService::handle(const ForumRequest &request, ForumResponse &response)
{
    if (!request.path.startsWith(QStringLiteral("/api/forum/v1")))
        return false;

    if (!isReady()) {
        setErrorResponse(response, 503, QStringLiteral("forum_unavailable"),
                         QStringLiteral("Хранилище форума недоступно"));
        return true;
    }

    if (request.path == QStringLiteral("/api/forum/v1/me"))
        return handleProfile(request, response);

    if (request.method == QStringLiteral("GET"))
        return handleGet(request, response);
    if (request.method == QStringLiteral("POST"))
        return handlePost(request, response);

    setErrorResponse(response, 400, QStringLiteral("method_not_allowed"),
                     QStringLiteral("Метод не поддерживается"));
    response.statusCode = 405;
    response.reasonPhrase = QByteArrayLiteral("Method Not Allowed");
    response.headers.append({QByteArrayLiteral("Allow"), QByteArrayLiteral("GET, POST")});
    return true;
}

bool ForumService::handleGet(const ForumRequest &request, ForumResponse &response)
{
    const Actor actor = actorFromPayload(request.authPayload);
    QString error;

    if (request.path == QStringLiteral("/api/forum/v1/home")) {
        QJsonArray categoryItems = m_repository.categories(&error);
        if (!error.isEmpty()) {
            setErrorResponse(response, 500, QStringLiteral("forum_database_error"), error);
            return true;
        }
        categoryItems.prepend(QJsonObject{
            {QStringLiteral("id"), QStringLiteral("all")},
            {QStringLiteral("slug"), QStringLiteral("all")},
            {QStringLiteral("name"), QStringLiteral("Все")},
            {QStringLiteral("icon"), QStringLiteral("all")},
            {QStringLiteral("accentColor"), QStringLiteral("#7650C6")},
            {QStringLiteral("sortOrder"), 0}
        });

        const int limit = queryInt(request, QStringLiteral("limit"), 20, 1, 100);
        QJsonObject topicPage = m_repository.listTopics(
            queryValue(request, QStringLiteral("category")),
            queryValue(request, QStringLiteral("tag")),
            queryValue(request, QStringLiteral("q")),
            QStringLiteral("featured"),
            queryValue(request, QStringLiteral("cursor")),
            limit,
            actor.id,
            &error);
        if (!error.isEmpty()) {
            setErrorResponse(response, 500, QStringLiteral("forum_database_error"), error);
            return true;
        }

        const QJsonArray popular = m_repository.popularTopics(5, &error);
        if (!error.isEmpty()) {
            setErrorResponse(response, 500, QStringLiteral("forum_database_error"), error);
            return true;
        }
        const QJsonArray replies = m_repository.latestReplies(actor.id, 5, &error);
        if (!error.isEmpty()) {
            setErrorResponse(response, 500, QStringLiteral("forum_database_error"), error);
            return true;
        }
        const QJsonArray tags = m_repository.popularTags(8, &error);
        if (!error.isEmpty()) {
            setErrorResponse(response, 500, QStringLiteral("forum_database_error"), error);
            return true;
        }
        const qint64 syncCursor = m_repository.currentChangeCursor(&error);
        if (!error.isEmpty()) {
            setErrorResponse(response, 500, QStringLiteral("forum_database_error"), error);
            return true;
        }

        response.body = QJsonObject{
            {QStringLiteral("categories"), categoryItems},
            {QStringLiteral("topics"), topicPage.value(QStringLiteral("items"))},
            {QStringLiteral("nextCursor"), topicPage.value(QStringLiteral("nextCursor"))},
            {QStringLiteral("popularTopics"), popular},
            {QStringLiteral("latestReplies"), replies},
            {QStringLiteral("popularTags"), tags},
            {QStringLiteral("syncCursor"), static_cast<double>(syncCursor)},
            {QStringLiteral("serverTime"),
             QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}
        };
        return true;
    }

    if (request.path == QStringLiteral("/api/forum/v1/categories")) {
        response.body = QJsonObject{
            {QStringLiteral("items"), m_repository.categories(&error)}
        };
    } else if (request.path == QStringLiteral("/api/forum/v1/topics")
               || request.path == QStringLiteral("/api/forum/v1/search")) {
        QString search = queryValue(request, QStringLiteral("q"));
        if (request.path.endsWith(QStringLiteral("/search")) && search.isEmpty()) {
            setErrorResponse(response, 400, QStringLiteral("query_required"),
                             QStringLiteral("Укажите строку поиска в параметре q"));
            return true;
        }
        response.body = m_repository.listTopics(
            queryValue(request, QStringLiteral("category")),
            queryValue(request, QStringLiteral("tag")),
            search,
            queryValue(request, QStringLiteral("sort")),
            queryValue(request, QStringLiteral("cursor")),
            queryInt(request, QStringLiteral("limit"), 20, 1, 100),
            actor.id,
            &error);
    } else if (request.path == QStringLiteral("/api/forum/v1/popular")) {
        response.body = QJsonObject{
            {QStringLiteral("items"),
             m_repository.popularTopics(
                 queryInt(request, QStringLiteral("limit"), 5, 1, 50), &error)}
        };
    } else if (request.path == QStringLiteral("/api/forum/v1/latest-replies")) {
        response.body = QJsonObject{
            {QStringLiteral("items"),
             m_repository.latestReplies(
                 actor.id, queryInt(request, QStringLiteral("limit"), 5, 1, 50), &error)}
        };
    } else if (request.path == QStringLiteral("/api/forum/v1/tags")) {
        response.body = QJsonObject{
            {QStringLiteral("items"),
             m_repository.popularTags(
                 queryInt(request, QStringLiteral("limit"), 50, 1, 50), &error)}
        };
    } else if (request.path == QStringLiteral("/api/forum/v1/sync")) {
        response.body = m_repository.changes(
            queryInt64(request, QStringLiteral("after"), 0, 0),
            queryInt(request, QStringLiteral("limit"), 200, 1, 500),
            &error);
    } else {
        static const QRegularExpression postsPattern(
            QStringLiteral("^/api/forum/v1/topics/([^/]+)/posts$"));
        static const QRegularExpression topicPattern(
            QStringLiteral("^/api/forum/v1/topics/([^/]+)$"));
        QRegularExpressionMatch match = postsPattern.match(request.path);
        if (match.hasMatch()) {
            const QString topicId = match.captured(1);
            const int limit = queryInt(request, QStringLiteral("limit"), 50, 1, 200);
            const int offset = queryInt(request, QStringLiteral("offset"), 0, 0, 1000000);
            m_repository.topic(topicId, actor.id, &error);
            const QJsonArray postItems = error.isEmpty()
                                             ? m_repository.posts(topicId,
                                                                  limit + 1,
                                                                  offset,
                                                                  actor.id,
                                                                  queryValue(request,
                                                                             QStringLiteral("sort")),
                                                                  &error)
                                             : QJsonArray();
            if (error.isEmpty()) {
                QJsonArray visible = postItems;
                const bool hasMore = visible.size() > limit;
                if (hasMore)
                    visible.removeLast();
                response.body = QJsonObject{
                    {QStringLiteral("items"), visible},
                    {QStringLiteral("nextOffset"),
                     hasMore ? QJsonValue(offset + limit) : QJsonValue()}
                };
            }
        } else {
            match = topicPattern.match(request.path);
            if (!match.hasMatch()) {
                setErrorResponse(response, 404, QStringLiteral("route_not_found"),
                                 QStringLiteral("Маршрут форума не найден"));
                return true;
            }
            const QString topicId = match.captured(1);
            const QJsonObject topicObject = m_repository.topic(topicId, actor.id, &error);
            if (error.isEmpty()) {
                const QJsonArray postItems = m_repository.posts(
                    topicId,
                    200,
                    0,
                    actor.id,
                    queryValue(request, QStringLiteral("sort")),
                    &error);
                if (error.isEmpty()) {
                    response.body = QJsonObject{
                        {QStringLiteral("topic"), topicObject},
                        {QStringLiteral("posts"), postItems}
                    };
                }
            }
        }
    }

    if (!error.isEmpty()) {
        setErrorResponse(response,
                         statusForRepositoryError(error),
                         codeForRepositoryError(error),
                         error);
    }
    return true;
}

bool ForumService::handlePost(const ForumRequest &request, ForumResponse &response)
{
    if (request.path == QStringLiteral("/api/forum/v1/topics"))
        return handleCreateTopic(request, response);

    static const QRegularExpression postsPattern(
        QStringLiteral("^/api/forum/v1/topics/([^/]+)/posts$"));
    static const QRegularExpression viewPattern(
        QStringLiteral("^/api/forum/v1/topics/([^/]+)/view$"));
    static const QRegularExpression readPattern(
        QStringLiteral("^/api/forum/v1/topics/([^/]+)/read$"));
    static const QRegularExpression likePattern(
        QStringLiteral("^/api/forum/v1/posts/([^/]+)/like$"));
    static const QRegularExpression solutionPattern(
        QStringLiteral("^/api/forum/v1/topics/([^/]+)/solution$"));

    QRegularExpressionMatch match = likePattern.match(request.path);
    if (match.hasMatch())
        return handleSetPostLike(request, match.captured(1), response);

    match = solutionPattern.match(request.path);
    if (match.hasMatch())
        return handleSetSolution(request, match.captured(1), response);

    match = postsPattern.match(request.path);
    if (match.hasMatch())
        return handleCreatePost(request, match.captured(1), response);

    QString error;
    match = viewPattern.match(request.path);
    if (match.hasMatch()) {
        QJsonObject result;
        if (!m_repository.incrementView(match.captured(1), result, &error)) {
            setErrorResponse(response, statusForRepositoryError(error),
                             codeForRepositoryError(error), error);
        } else {
            response.body = result;
        }
        return true;
    }

    match = readPattern.match(request.path);
    if (match.hasMatch()) {
        const Actor actor = actorFromPayload(request.authPayload);
        if (!m_repository.markRead(actor.id, match.captured(1), &error)) {
            setErrorResponse(response, statusForRepositoryError(error),
                             codeForRepositoryError(error), error);
        } else {
            response.body = QJsonObject{
                {QStringLiteral("topicId"), match.captured(1)},
                {QStringLiteral("isUnread"), false}
            };
        }
        return true;
    }

    setErrorResponse(response, 404, QStringLiteral("route_not_found"),
                     QStringLiteral("Маршрут форума не найден"));
    return true;
}

bool ForumService::handleCreateTopic(const ForumRequest &request,
                                     ForumResponse &response)
{
    bool parsed = false;
    QString parseError;
    const QJsonObject body = parseJsonBody(request, parsed, parseError);
    if (!parsed) {
        const int status = request.headers.value(QStringLiteral("content-type")).isEmpty()
                               ? 415
                               : 400;
        setErrorResponse(response, status, QStringLiteral("invalid_json"), parseError);
        return true;
    }

    const QString categoryId = body.value(QStringLiteral("categoryId")).toString().trimmed();
    const QString title = body.value(QStringLiteral("title")).toString().trimmed();
    const QString text = body.value(QStringLiteral("body")).toString().trimmed();
    if (categoryId.isEmpty()) {
        setErrorResponse(response, 422, QStringLiteral("category_required"),
                         QStringLiteral("Выберите категорию темы"));
        return true;
    }
    if (title.size() < 5 || title.size() > 200) {
        setErrorResponse(response, 422, QStringLiteral("invalid_title"),
                         QStringLiteral("Заголовок должен содержать от 5 до 200 символов"));
        return true;
    }
    if (text.isEmpty() || text.size() > 20000) {
        setErrorResponse(response, 422, QStringLiteral("invalid_body"),
                         QStringLiteral("Текст темы должен содержать от 1 до 20000 символов"));
        return true;
    }

    QString topicId = body.value(QStringLiteral("id")).toString().trimmed();
    if (topicId.isEmpty())
        topicId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!validClientId(topicId)) {
        setErrorResponse(response, 422, QStringLiteral("invalid_id"),
                         QStringLiteral("Некорректный идентификатор темы"));
        return true;
    }

    const QString requestId = request.headers
                                  .value(QStringLiteral("x-idempotency-key"))
                                  .trimmed().isEmpty()
                                  ? request.headers.value(QStringLiteral("x-request-id")).trimmed()
                                  : request.headers.value(QStringLiteral("x-idempotency-key")).trimmed();
    QJsonObject storedResponse;
    QString error;
    const bool foundStored = m_repository.findIdempotentResponse(requestId,
                                                                 storedResponse,
                                                                 &error);
    if (!error.isEmpty()) {
        setErrorResponse(response, 500, QStringLiteral("forum_database_error"), error);
        return true;
    }
    if (foundStored) {
        response.statusCode = 201;
        response.reasonPhrase = reasonForStatus(201);
        response.body = storedResponse;
        response.headers.append({QByteArrayLiteral("X-Idempotent-Replay"),
                                 QByteArrayLiteral("true")});
        return true;
    }

    const Actor actor = actorFromPayload(request.authPayload);
    QJsonObject topicObject;
    if (!m_repository.createTopic(topicId,
                                  actor.id,
                                  actor.displayName,
                                  actor.avatarColor,
                                  categoryId,
                                  title,
                                  text,
                                  jsonStringList(body.value(QStringLiteral("tags"))),
                                  topicObject,
                                  &error)) {
        setErrorResponse(response, statusForRepositoryError(error),
                         codeForRepositoryError(error), error);
        return true;
    }

    response.statusCode = 201;
    response.reasonPhrase = reasonForStatus(201);
    response.body = QJsonObject{{QStringLiteral("topic"), topicObject}};
    if (!requestId.isEmpty()
        && !m_repository.storeIdempotentResponse(requestId, response.body, &error)) {
        qWarning() << "Cannot store forum topic idempotency result:" << error;
    }
    return true;
}

bool ForumService::handleCreatePost(const ForumRequest &request,
                                    const QString &topicId,
                                    ForumResponse &response)
{
    bool parsed = false;
    QString parseError;
    const QJsonObject body = parseJsonBody(request, parsed, parseError);
    if (!parsed) {
        const int status = request.headers.value(QStringLiteral("content-type")).isEmpty()
                               ? 415
                               : 400;
        setErrorResponse(response, status, QStringLiteral("invalid_json"), parseError);
        return true;
    }

    const QString text = body.value(QStringLiteral("body")).toString().trimmed();
    if (text.isEmpty() || text.size() > 20000) {
        setErrorResponse(response, 422, QStringLiteral("invalid_body"),
                         QStringLiteral("Ответ должен содержать от 1 до 20000 символов"));
        return true;
    }

    QString postId = body.value(QStringLiteral("id")).toString().trimmed();
    if (postId.isEmpty())
        postId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!validClientId(postId)) {
        setErrorResponse(response, 422, QStringLiteral("invalid_id"),
                         QStringLiteral("Некорректный идентификатор ответа"));
        return true;
    }

    const QString requestId = request.headers
                                  .value(QStringLiteral("x-idempotency-key"))
                                  .trimmed().isEmpty()
                                  ? request.headers.value(QStringLiteral("x-request-id")).trimmed()
                                  : request.headers.value(QStringLiteral("x-idempotency-key")).trimmed();
    QJsonObject storedResponse;
    QString error;
    const bool foundStored = m_repository.findIdempotentResponse(requestId,
                                                                 storedResponse,
                                                                 &error);
    if (!error.isEmpty()) {
        setErrorResponse(response, 500, QStringLiteral("forum_database_error"), error);
        return true;
    }
    if (foundStored) {
        response.statusCode = 201;
        response.reasonPhrase = reasonForStatus(201);
        response.body = storedResponse;
        response.headers.append({QByteArrayLiteral("X-Idempotent-Replay"),
                                 QByteArrayLiteral("true")});
        return true;
    }

    const Actor actor = actorFromPayload(request.authPayload);
    QJsonObject postObject;
    if (!m_repository.createPost(postId,
                                 topicId,
                                 actor.id,
                                 actor.displayName,
                                 actor.avatarColor,
                                 text,
                                 body.value(QStringLiteral("replyToId")).toString(),
                                 postObject,
                                 &error)) {
        setErrorResponse(response, statusForRepositoryError(error),
                         codeForRepositoryError(error), error);
        return true;
    }

    response.statusCode = 201;
    response.reasonPhrase = reasonForStatus(201);
    response.body = QJsonObject{{QStringLiteral("post"), postObject}};
    if (!requestId.isEmpty()
        && !m_repository.storeIdempotentResponse(requestId, response.body, &error)) {
        qWarning() << "Cannot store forum post idempotency result:" << error;
    }
    return true;
}

bool ForumService::handleSetPostLike(const ForumRequest &request,
                                     const QString &postId,
                                     ForumResponse &response)
{
    bool parsed = false;
    QString parseError;
    const QJsonObject body = parseJsonBody(request, parsed, parseError);
    if (!parsed) {
        const int status = request.headers.value(QStringLiteral("content-type")).isEmpty()
                               ? 415
                               : 400;
        setErrorResponse(response, status, QStringLiteral("invalid_json"), parseError);
        return true;
    }
    if (!body.value(QStringLiteral("liked")).isBool()) {
        setErrorResponse(response, 422, QStringLiteral("liked_required"),
                         QStringLiteral("Поле liked должно содержать true или false"));
        return true;
    }

    const Actor actor = actorFromPayload(request.authPayload);
    QString error;
    QJsonObject result;
    if (!m_repository.setPostLiked(postId,
                                   actor.id,
                                   actor.displayName,
                                   actor.avatarColor,
                                   body.value(QStringLiteral("liked")).toBool(),
                                   result,
                                   &error)) {
        setErrorResponse(response, statusForRepositoryError(error),
                         codeForRepositoryError(error), error);
    } else {
        response.body = result;
    }
    return true;
}

bool ForumService::handleSetSolution(const ForumRequest &request,
                                     const QString &topicId,
                                     ForumResponse &response)
{
    bool parsed = false;
    QString parseError;
    const QJsonObject body = parseJsonBody(request, parsed, parseError);
    if (!parsed) {
        const int status = request.headers.value(QStringLiteral("content-type")).isEmpty()
                               ? 415
                               : 400;
        setErrorResponse(response, status, QStringLiteral("invalid_json"), parseError);
        return true;
    }

    const QString postId = body.value(QStringLiteral("postId")).toString().trimmed();
    if (!postId.isEmpty() && !validClientId(postId)) {
        setErrorResponse(response, 422, QStringLiteral("invalid_id"),
                         QStringLiteral("Некорректный идентификатор решения"));
        return true;
    }

    const Actor actor = actorFromPayload(request.authPayload);
    QString error;
    QJsonObject result;
    if (!m_repository.setAcceptedPost(topicId, postId, actor.id, result, &error)) {
        setErrorResponse(response, statusForRepositoryError(error),
                         codeForRepositoryError(error), error);
    } else {
        response.body = result;
    }
    return true;
}


bool ForumService::handleProfile(const ForumRequest &request, ForumResponse &response)
{
    const QString userId = request.authPayload.value("sub").toString().trimmed();
    if (userId.isEmpty()) {
        setErrorResponse(response,401,QStringLiteral("unauthorized"),QStringLiteral("Для профиля необходим вход в приложение"));
        return true;
    }
    const Actor actor = actorFromPayload(request.authPayload);
    QString error;
    if (request.method == QStringLiteral("GET")) {
        response.body = QJsonObject{{"profile",m_repository.userProfile(userId,actor.displayName,actor.avatarColor,&error)}};
    } else if (request.method == QStringLiteral("POST")) {
        bool ok=false;
        QJsonObject patch=parseJsonBody(request,ok,error);
        auto invalid=[&](const QString &message) {
            setErrorResponse(response,422,QStringLiteral("invalid_profile"),message);return true;
        };
        if (!ok) return invalid(error);
        const QStringList allowed={"displayName","email","phone","jobTitle","revision","avatarData"};
        for (auto it=patch.begin();it!=patch.end();++it)
            if (!allowed.contains(it.key())) return invalid(QStringLiteral("Неизвестное поле профиля"));
        for (const QString &field : {QStringLiteral("displayName"),QStringLiteral("email"),QStringLiteral("phone"),QStringLiteral("jobTitle")}) {
            if (!patch.value(field).isString()) return invalid(QStringLiteral("Заполните текстовые поля профиля"));
            patch.insert(field,patch.value(field).toString().trimmed());
        }
        const QString name=patch.value("displayName").toString(), email=patch.value("email").toString();
        if (name.isEmpty() || name.size()>120) return invalid(QStringLiteral("Имя должно содержать от 1 до 120 символов"));
        if (email.size()>254 || (!email.isEmpty() && !QRegularExpression(QStringLiteral("^[^\\s@]+@[^\\s@]+\\.[^\\s@]+$")).match(email).hasMatch()))
            return invalid(QStringLiteral("Укажите корректный email"));
        if (patch.value("phone").toString().size()>40 || patch.value("jobTitle").toString().size()>100)
            return invalid(QStringLiteral("Телефон или должность слишком длинные"));
        const double revision=patch.value("revision").toDouble(-1);
        if (!patch.value("revision").isDouble() || revision<0 || revision>2147483646 || revision!=int(revision))
            return invalid(QStringLiteral("Обновите профиль перед сохранением"));
        if (patch.contains("avatarData")) {
            if (!patch.value("avatarData").isString()) return invalid(QStringLiteral("Некорректный аватар"));
            const QString data=patch.value("avatarData").toString();
            if (!data.isEmpty()) {
                if (data.size()>700000 || !(data.startsWith("data:image/jpeg;base64,") || data.startsWith("data:image/png;base64,")))
                    return invalid(QStringLiteral("Аватар должен быть PNG или JPEG размером до 512 КБ"));
                const auto decoded=QByteArray::fromBase64Encoding(data.section(',',1).toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
                if (!decoded || decoded.decoded.size()>512*1024) return invalid(QStringLiteral("Некорректный аватар"));
                QByteArray bytes=decoded.decoded;QBuffer buffer(&bytes);buffer.open(QIODevice::ReadOnly);
                QImageReader reader(&buffer);const QSize size=reader.size();const QByteArray format=reader.format();
                if ((format!="png" && format!="jpeg") || !size.isValid() || size.width()>1024 || size.height()>1024)
                    return invalid(QStringLiteral("Аватар должен быть не больше 1024 × 1024 пикселей"));
                QImage img=reader.read();
                if (img.isNull()) return invalid(QStringLiteral("Не удалось прочитать аватар"));
                QByteArray encoded;QBuffer out(&encoded);out.open(QIODevice::WriteOnly);
                if (format=="jpeg") encoded=bytes;
                else if (!img.save(&out,"JPEG",95)) return invalid(QStringLiteral("Не удалось обработать аватар"));
                patch.insert("avatarData",QStringLiteral("data:image/jpeg;base64,")+QString::fromLatin1(encoded.toBase64()));
            }
        }
        QJsonObject result;
        if (m_repository.updateUserProfile(userId,actor.displayName,actor.avatarColor,patch,result,&error))
            response.body=QJsonObject{{"profile",result}};
        else if (error==QStringLiteral("profile_conflict")) {
            setErrorResponse(response,409,QStringLiteral("profile_conflict"),QStringLiteral("Профиль изменён в другом окне. Обновите данные и повторите сохранение."));
            return true;
        }
    } else {
        setErrorResponse(response,405,QStringLiteral("method_not_allowed"),QStringLiteral("Метод не поддерживается"));
        return true;
    }
    if (!error.isEmpty()) setErrorResponse(response,500,QStringLiteral("profile_database_error"),QStringLiteral("Не удалось обработать профиль"));
    return true;
}
