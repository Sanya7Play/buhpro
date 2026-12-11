#include "ForumRepository.h"
#include "PersistentStoragePath.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

#include <algorithm>

namespace {
QString queryError(const QString &prefix, const QSqlQuery &query)
{
    return prefix + QStringLiteral(": ") + query.lastError().text();
}

QString databaseError(const QString &prefix, const QSqlDatabase &database)
{
    return prefix + QStringLiteral(": ") + database.lastError().text();
}

QString isoTimeMinutesAgo(int minutes)
{
    return QDateTime::currentDateTimeUtc()
        .addSecs(-static_cast<qint64>(minutes) * 60)
        .toString(Qt::ISODateWithMs);
}

struct CategorySeed {
    const char *id;
    const char *slug;
    const char *name;
    const char *icon;
    const char *color;
    int order;
};

const CategorySeed kCategorySeeds[] = {
    {"labor-law", "labor-law", "Трудовое право", "briefcase", "#8266C9", 1},
    {"taxes", "taxes", "Налоги", "calculator", "#C28A3B", 2},
    {"contracts", "contracts", "Договоры", "document", "#4E82C2", 3},
    {"dismissal", "dismissal", "Увольнение", "user-remove", "#C86678", 4},
    {"inspections", "inspections", "Проверки", "search-document", "#7568B3", 5},
    {"documents", "documents", "Документы", "clipboard", "#2998CF", 6},
    {"salary-payments", "salary-payments", "Зарплата и выплаты", "wallet", "#D17942", 7},
    {"leave-sick", "leave-sick", "Отпуска и больничные", "calendar", "#5A8ED0", 8},
    {"working-time", "working-time", "Рабочее время", "clock", "#B36A9D", 9},
    {"work-safety", "work-safety", "Охрана труда", "shield", "#6E74C5", 10},
    {"labor-disputes", "labor-disputes", "Трудовые споры", "scales", "#A36B4D", 11},
    {"social-benefits", "social-benefits", "Социальные гарантии", "heart", "#C65A8B", 12}
};

}

ForumRepository::ForumRepository(const QString &databasePath)
    : m_databasePath(databasePath.trimmed()),
      m_connectionName(QStringLiteral("forum-%1")
                           .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
}

ForumRepository::~ForumRepository()
{
    if (m_database.isValid())
        m_database.close();
    m_database = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

void ForumRepository::setError(QString *errorMessage, const QString &message)
{
    if (errorMessage)
        *errorMessage = message;
}

QString ForumRepository::nowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QString ForumRepository::previewFromBody(const QString &body)
{
    QString preview = body;
    preview.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    preview = preview.trimmed();
    if (preview.size() > 220)
        preview = preview.left(217) + QStringLiteral("...");
    return preview;
}

QString ForumRepository::normalizedSearchText(const QString &value)
{
    QString normalized = value.normalized(QString::NormalizationForm_C).toCaseFolded();
    normalized.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    return normalized.trimmed();
}

QString ForumRepository::tagSlug(const QString &value)
{
    const QString source = normalizedSearchText(value);
    QString result;
    bool previousDash = false;
    for (const QChar character : source) {
        if (character.isLetterOrNumber()) {
            result.append(character);
            previousDash = false;
        } else if (!previousDash && !result.isEmpty()) {
            result.append(QLatin1Char('-'));
            previousDash = true;
        }
    }
    while (result.endsWith(QLatin1Char('-')))
        result.chop(1);
    return result.left(80);
}

int ForumRepository::cursorOffset(const QString &cursor)
{
    if (cursor.trimmed().isEmpty())
        return 0;

    QByteArray encoded = cursor.trimmed().toLatin1();
    const int remainder = encoded.size() % 4;
    if (remainder)
        encoded.append(QByteArray(4 - remainder, '='));
    bool ok = false;
    const int offset = QByteArray::fromBase64(encoded, QByteArray::Base64UrlEncoding).toInt(&ok);
    return ok && offset >= 0 ? offset : 0;
}

QString ForumRepository::encodeCursor(int offset)
{
    return QString::fromLatin1(
        QByteArray::number(offset).toBase64(
            QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

bool ForumRepository::open(bool seedDemoData, QString *errorMessage)
{
    if(!PersistentStoragePath::validate(m_databasePath,errorMessage))return false;
    QDir().mkpath(QFileInfo(m_databasePath).absolutePath());

    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    if (!m_database.isValid()) {
        setError(errorMessage,
                 QStringLiteral("Драйвер QSQLITE недоступен. Установите плагин Qt SQLite."));
        return false;
    }

    m_database.setDatabaseName(m_databasePath);
    if (!m_database.open()) {
        setError(errorMessage, databaseError(QStringLiteral("Не удалось открыть базу форума"),
                                             m_database));
        return false;
    }

    if (!execStatement(QStringLiteral("PRAGMA foreign_keys = ON"), errorMessage)
        || !execStatement(QStringLiteral("PRAGMA journal_mode = WAL"), errorMessage)
        || !execStatement(QStringLiteral("PRAGMA synchronous = NORMAL"), errorMessage)
        || !execStatement(QStringLiteral("PRAGMA busy_timeout = 5000"), errorMessage)
        || !createSchema(errorMessage)
        || !upsertCategories(errorMessage)) {
        return false;
    }

    if (seedDemoData && !seed(errorMessage))
        return false;

    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool ForumRepository::isOpen() const
{
    return m_database.isOpen();
}

QString ForumRepository::databasePath() const
{
    return m_databasePath;
}

bool ForumRepository::execStatement(const QString &sql, QString *errorMessage) const
{
    QSqlQuery query(m_database);
    if (!query.exec(sql)) {
        setError(errorMessage, queryError(QStringLiteral("Ошибка SQL"), query));
        return false;
    }
    return true;
}

bool ForumRepository::createSchema(QString *errorMessage)
{
    // Additive migration; existing forum data is retained.
    const QStringList statements = {
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_meta ("
            "key TEXT PRIMARY KEY, value TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_categories ("
            "id TEXT PRIMARY KEY, slug TEXT NOT NULL UNIQUE, name TEXT NOT NULL, "
            "icon_key TEXT NOT NULL, accent_color TEXT NOT NULL, "
            "sort_order INTEGER NOT NULL DEFAULT 0, is_active INTEGER NOT NULL DEFAULT 1)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_users ("
            "id TEXT PRIMARY KEY, display_name TEXT NOT NULL, avatar_color TEXT NOT NULL, "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_user_avatars ("
            "user_id TEXT PRIMARY KEY, avatar_url TEXT NOT NULL DEFAULT '', "
            "storage_key TEXT NOT NULL DEFAULT '', mime_type TEXT NOT NULL DEFAULT '', "
            "byte_size INTEGER NOT NULL DEFAULT 0, updated_at TEXT NOT NULL, "
            "FOREIGN KEY(user_id) REFERENCES forum_users(id) ON DELETE CASCADE)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_topics ("
            "id TEXT PRIMARY KEY, category_id TEXT NOT NULL, author_id TEXT NOT NULL, "
            "title TEXT NOT NULL, preview TEXT NOT NULL, search_text TEXT NOT NULL, "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL, last_post_at TEXT NOT NULL, "
            "reply_count INTEGER NOT NULL DEFAULT 0, view_count INTEGER NOT NULL DEFAULT 0, "
            "popularity_score REAL NOT NULL DEFAULT 0, featured_order INTEGER NOT NULL DEFAULT 0, "
            "latest_sidebar_order INTEGER NOT NULL DEFAULT 0, "
            "status TEXT NOT NULL DEFAULT 'open', revision INTEGER NOT NULL DEFAULT 1, "
            "accepted_post_id TEXT, deleted_at TEXT, "
            "FOREIGN KEY(category_id) REFERENCES forum_categories(id), "
            "FOREIGN KEY(author_id) REFERENCES forum_users(id))"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_posts ("
            "id TEXT PRIMARY KEY, topic_id TEXT NOT NULL, author_id TEXT NOT NULL, "
            "reply_to_id TEXT, position INTEGER NOT NULL, body TEXT NOT NULL, "
            "search_text TEXT NOT NULL, "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL, "
            "revision INTEGER NOT NULL DEFAULT 1, like_count INTEGER NOT NULL DEFAULT 0, "
            "deleted_at TEXT, "
            "FOREIGN KEY(topic_id) REFERENCES forum_topics(id) ON DELETE CASCADE, "
            "FOREIGN KEY(author_id) REFERENCES forum_users(id), "
            "FOREIGN KEY(reply_to_id) REFERENCES forum_posts(id))"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_tags ("
            "id TEXT PRIMARY KEY, slug TEXT NOT NULL UNIQUE, name TEXT NOT NULL, "
            "display_order INTEGER NOT NULL DEFAULT 100)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_topic_tags ("
            "topic_id TEXT NOT NULL, tag_id TEXT NOT NULL, "
            "PRIMARY KEY(topic_id, tag_id), "
            "FOREIGN KEY(topic_id) REFERENCES forum_topics(id) ON DELETE CASCADE, "
            "FOREIGN KEY(tag_id) REFERENCES forum_tags(id) ON DELETE CASCADE)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_subscriptions ("
            "user_id TEXT NOT NULL, topic_id TEXT NOT NULL, created_at TEXT NOT NULL, "
            "PRIMARY KEY(user_id, topic_id), "
            "FOREIGN KEY(topic_id) REFERENCES forum_topics(id) ON DELETE CASCADE)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_read_state ("
            "user_id TEXT NOT NULL, topic_id TEXT NOT NULL, last_read_post_id TEXT, "
            "last_read_at TEXT NOT NULL, PRIMARY KEY(user_id, topic_id), "
            "FOREIGN KEY(topic_id) REFERENCES forum_topics(id) ON DELETE CASCADE)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_change_log ("
            "sequence INTEGER PRIMARY KEY AUTOINCREMENT, entity_type TEXT NOT NULL, "
            "entity_id TEXT NOT NULL, operation TEXT NOT NULL, changed_at TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_idempotency ("
            "request_id TEXT PRIMARY KEY, response_json TEXT NOT NULL, created_at TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS forum_post_likes ("
            "post_id TEXT NOT NULL, user_id TEXT NOT NULL, created_at TEXT NOT NULL, "
            "PRIMARY KEY(post_id, user_id), "
            "FOREIGN KEY(post_id) REFERENCES forum_posts(id) ON DELETE CASCADE, "
            "FOREIGN KEY(user_id) REFERENCES forum_users(id) ON DELETE CASCADE)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_forum_topics_activity "
            "ON forum_topics(last_post_at DESC, id DESC)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_forum_topics_category "
            "ON forum_topics(category_id, last_post_at DESC)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_forum_topics_search "
            "ON forum_topics(search_text)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_forum_posts_topic "
            "ON forum_posts(topic_id, position)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_forum_posts_created "
            "ON forum_posts(created_at DESC)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_forum_posts_search "
            "ON forum_posts(search_text)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_forum_post_likes_post "
            "ON forum_post_likes(post_id)"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_forum_changes_sequence "
            "ON forum_change_log(sequence)"),
    };

    for (const QString &statement : statements) {
        if (!execStatement(statement, errorMessage))
            return false;
    }

    if (!ensureColumn(QStringLiteral("forum_topics"),
                      QStringLiteral("accepted_post_id"),
                      QStringLiteral("TEXT"),
                      errorMessage)
        || !ensureColumn(QStringLiteral("forum_posts"),
                         QStringLiteral("like_count"),
                         QStringLiteral("INTEGER NOT NULL DEFAULT 0"),
                         errorMessage)) {
        return false;
    }

    if (!ensureColumn(QStringLiteral("forum_users"), QStringLiteral("profile_email"), QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
        || !ensureColumn(QStringLiteral("forum_users"), QStringLiteral("profile_phone"), QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
        || !ensureColumn(QStringLiteral("forum_users"), QStringLiteral("profile_job_title"), QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
        || !ensureColumn(QStringLiteral("forum_users"), QStringLiteral("profile_revision"), QStringLiteral("INTEGER NOT NULL DEFAULT 0"), errorMessage))
        return false;
    return execStatement(
        QStringLiteral("INSERT OR REPLACE INTO forum_meta(key, value) "
                       "VALUES('schema_version', '4')"),
        errorMessage);
}

bool ForumRepository::ensureColumn(const QString &table,
                                   const QString &column,
                                   const QString &definition,
                                   QString *errorMessage)
{
    QSqlQuery columns(m_database);
    if (!columns.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось проверить схему форума"), columns));
        return false;
    }
    while (columns.next()) {
        if (columns.value(1).toString() == column)
            return true;
    }

    return execStatement(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
                             .arg(table, column, definition),
                         errorMessage);
}

bool ForumRepository::upsertCategories(QString *errorMessage)
{
    if (!m_database.transaction()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось начать обновление категорий"),
                               m_database));
        return false;
    }

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO forum_categories("
        "id, slug, name, icon_key, accent_color, sort_order, is_active) "
        "VALUES(:id, :slug, :name, :icon, :color, :sort, 1) "
        "ON CONFLICT(id) DO UPDATE SET "
        "slug = excluded.slug, name = excluded.name, icon_key = excluded.icon_key, "
        "accent_color = excluded.accent_color, sort_order = excluded.sort_order, "
        "is_active = 1"));
    for (const CategorySeed &item : kCategorySeeds) {
        query.bindValue(QStringLiteral(":id"), QString::fromUtf8(item.id));
        query.bindValue(QStringLiteral(":slug"), QString::fromUtf8(item.slug));
        query.bindValue(QStringLiteral(":name"), QString::fromUtf8(item.name));
        query.bindValue(QStringLiteral(":icon"), QString::fromUtf8(item.icon));
        query.bindValue(QStringLiteral(":color"), QString::fromLatin1(item.color));
        query.bindValue(QStringLiteral(":sort"), item.order);
        if (!query.exec()) {
            setError(errorMessage,
                     queryError(QStringLiteral("Не удалось обновить категории форума"),
                                query));
            m_database.rollback();
            return false;
        }
    }

    if (!m_database.commit()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось сохранить категории форума"),
                               m_database));
        m_database.rollback();
        return false;
    }
    return true;
}

bool ForumRepository::seed(QString *errorMessage)
{
    QSqlQuery countQuery(m_database);
    if (!countQuery.exec(QStringLiteral("SELECT COUNT(*) FROM forum_topics"))
        || !countQuery.next()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось проверить данные форума"), countQuery));
        return false;
    }
    if (countQuery.value(0).toInt() > 0)
        return true;

    if (!m_database.transaction()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось начать заполнение форума"), m_database));
        return false;
    }

    struct UserSeed {
        const char *id;
        const char *name;
        const char *color;
    };
    const UserSeed userSeeds[] = {
        {"maria-ivanova", "Мария Иванова", "#5E9BAD"},
        {"alexey-petrov", "Алексей Петров", "#7650C6"},
        {"ekaterina-smirnova", "Екатерина Смирнова", "#7D8588"},
        {"olga-sokolova", "Ольга Соколова", "#8C72D5"},
        {"sergey-volkov", "Сергей Волков", "#55A4C8"},
        {"demo-user", "Пользователь", "#7650C6"}
    };
    const QString seedTime = nowUtc();
    QSqlQuery userQuery(m_database);
    userQuery.prepare(QStringLiteral(
        "INSERT INTO forum_users(id, display_name, avatar_color, created_at, updated_at) "
        "VALUES(:id, :name, :color, :created, :updated)"));
    for (const UserSeed &item : userSeeds) {
        userQuery.bindValue(QStringLiteral(":id"), QString::fromUtf8(item.id));
        userQuery.bindValue(QStringLiteral(":name"), QString::fromUtf8(item.name));
        userQuery.bindValue(QStringLiteral(":color"), QString::fromLatin1(item.color));
        userQuery.bindValue(QStringLiteral(":created"), seedTime);
        userQuery.bindValue(QStringLiteral(":updated"), seedTime);
        if (!userQuery.exec()) {
            setError(errorMessage,
                     queryError(QStringLiteral("Не удалось добавить пользователей форума"),
                                userQuery));
            m_database.rollback();
            return false;
        }
    }

    struct TagSeed {
        const char *id;
        const char *name;
        int order;
    };
    const TagSeed tagSeeds[] = {
        {"dismissal", "увольнение", 1},
        {"salary", "зарплата", 2},
        {"contract", "договор", 3},
        {"vacation", "отпуск", 4},
        {"ndfl", "НДФЛ", 5},
        {"compensation", "компенсация", 6},
        {"overtime", "переработки", 7},
        {"probation", "испытательный срок", 8}
    };
    QSqlQuery tagQuery(m_database);
    tagQuery.prepare(QStringLiteral(
        "INSERT INTO forum_tags(id, slug, name, display_order) "
        "VALUES(:id, :slug, :name, :display_order)"));
    for (const TagSeed &item : tagSeeds) {
        tagQuery.bindValue(QStringLiteral(":id"), QString::fromUtf8(item.id));
        tagQuery.bindValue(QStringLiteral(":slug"), QString::fromUtf8(item.id));
        tagQuery.bindValue(QStringLiteral(":name"), QString::fromUtf8(item.name));
        tagQuery.bindValue(QStringLiteral(":display_order"), item.order);
        if (!tagQuery.exec()) {
            setError(errorMessage,
                     queryError(QStringLiteral("Не удалось добавить теги форума"), tagQuery));
            m_database.rollback();
            return false;
        }
    }

    struct TopicSeed {
        const char *id;
        const char *category;
        const char *author;
        const char *title;
        const char *preview;
        int createdMinutesAgo;
        int lastPostMinutesAgo;
        int replies;
        int views;
        double popularity;
        int featuredOrder;
        int latestSidebarOrder;
        const char *tags;
    };
    const TopicSeed topicSeeds[] = {
        {"topic-vacation-pay", "labor-law", "maria-ivanova",
         "Работодатель не выплачивает отпускные - как действовать?",
         "Уже две недели после отпуска, а деньги так и не поступили. Куда обращаться и какие мои права?",
         2880, 12, 12, 248, 25.0, 1, 0, "vacation,compensation,salary"},
        {"topic-ndfl-gph", "taxes", "alexey-petrov",
         "Нужно ли платить НДФЛ по договору ГПХ?",
         "Заключил договор ГПХ с физлицом. Обязан ли я удерживать НДФЛ и платить за него налоги?",
         4320, 35, 8, 158, 20.0, 2, 0, "ndfl,contract"},
        {"topic-rent-contract", "documents", "ekaterina-smirnova",
         "Как проверить договор аренды перед подписанием?",
         "На что обратить внимание, чтобы потом не возникло проблем с арендодателем?",
         7200, 60, 15, 312, 22.0, 3, 0, "contract"},
        {"topic-salary-delay-compensation", "labor-law", "olga-sokolova",
         "Как получить компенсацию за задержку зарплаты?",
         "Работодатель задерживает выплату заработной платы. Как рассчитать и потребовать компенсацию?",
         10080, 240, 24, 548, 100.0, 0, 0, "salary,compensation"},
        {"topic-probation-rights", "labor-law", "sergey-volkov",
         "Испытательный срок - права работника",
         "Какие ограничения действуют во время испытательного срока и может ли работодатель его продлить?",
         8640, 360, 17, 138, 90.0, 0, 0, "probation"},
        {"topic-dismissal-sick-leave", "dismissal", "maria-ivanova",
         "Можно ли уволить во время больничного?",
         "Разбираемся, допускается ли увольнение работника, находящегося на больничном.",
         11520, 480, 30, 760, 80.0, 0, 0, "dismissal"},
        {"topic-weekend-extra-pay", "labor-law", "alexey-petrov",
         "Доплата за работу в выходные",
         "Как должна оплачиваться работа в выходной или праздничный день?",
         5760, 300, 9, 50, 70.0, 0, 0, "salary,overtime"},
        {"topic-employer-claim", "documents", "ekaterina-smirnova",
         "Как составить претензию работодателю?",
         "Какие сведения включить в письменную претензию и как подтвердить её получение?",
         6480, 420, 11, 80, 60.0, 0, 0, "contract"},
        {"topic-salary-delay", "labor-law", "olga-sokolova",
         "Задержка зарплаты", "Что делать при нарушении срока выплаты заработной платы?",
         1440, 5, 1, 42, 15.0, 0, 1, "salary"},
        {"topic-gph-check", "contracts", "sergey-volkov",
         "Проверка договора ГПХ", "Какие условия договора ГПХ необходимо проверить до подписания?",
         1500, 10, 1, 38, 14.0, 0, 2, "contract"},
        {"topic-redundancy", "dismissal", "maria-ivanova",
         "Увольнение по сокращению", "Какие выплаты и сроки предусмотрены при сокращении штата?",
         1800, 30, 1, 64, 13.0, 0, 3, "dismissal,compensation"},
        {"topic-vacation-compensation", "labor-law", "alexey-petrov",
         "Компенсация за отпуск", "Когда неиспользованный отпуск можно заменить денежной компенсацией?",
         2100, 120, 1, 55, 12.0, 0, 4, "vacation,compensation"},
        {"topic-overtime-pay", "labor-law", "ekaterina-smirnova",
         "Доплата за переработки", "Как учитывать и оплачивать сверхурочную работу?",
         2400, 180, 1, 71, 11.0, 0, 5, "overtime,salary"}
    };

    QSqlQuery topicQuery(m_database);
    topicQuery.prepare(QStringLiteral(
        "INSERT INTO forum_topics("
        "id, category_id, author_id, title, preview, search_text, created_at, updated_at, "
        "last_post_at, reply_count, view_count, popularity_score, featured_order, "
        "latest_sidebar_order, status, revision) "
        "VALUES(:id, :category, :author, :title, :preview, :search, :created, :updated, "
        ":last_post, :replies, :views, :popularity, :featured, :latest_sidebar, 'open', 1)"));
    QSqlQuery postQuery(m_database);
    postQuery.prepare(QStringLiteral(
        "INSERT INTO forum_posts("
        "id, topic_id, author_id, reply_to_id, position, body, search_text, "
        "created_at, updated_at, revision) "
        "VALUES(:id, :topic, :author, NULL, :position, :body, :post_search, "
        ":created, :updated, 1)"));
    QSqlQuery topicTagQuery(m_database);
    topicTagQuery.prepare(QStringLiteral(
        "INSERT INTO forum_topic_tags(topic_id, tag_id) VALUES(:topic, :tag)"));

    const QStringList replyTexts = {
        QStringLiteral("Рекомендую сначала направить работодателю письменное обращение и сохранить подтверждение отправки."),
        QStringLiteral("Проверьте сроки и условия в договоре, а также соберите расчётные документы."),
        QStringLiteral("Если вопрос не решится, можно обратиться в трудовую инспекцию или получить консультацию юриста."),
        QStringLiteral("Важно зафиксировать даты, суммы и все ответы работодателя."),
        QStringLiteral("Спасибо за разъяснение. Дополнительно уточню этот вопрос в кадровой службе.")
    };

    for (const TopicSeed &item : topicSeeds) {
        const QString id = QString::fromUtf8(item.id);
        const QString title = QString::fromUtf8(item.title);
        const QString preview = QString::fromUtf8(item.preview);
        const QString createdAt = isoTimeMinutesAgo(item.createdMinutesAgo);
        const QString lastPostAt = isoTimeMinutesAgo(item.lastPostMinutesAgo);

        topicQuery.bindValue(QStringLiteral(":id"), id);
        topicQuery.bindValue(QStringLiteral(":category"), QString::fromUtf8(item.category));
        topicQuery.bindValue(QStringLiteral(":author"), QString::fromUtf8(item.author));
        topicQuery.bindValue(QStringLiteral(":title"), title);
        topicQuery.bindValue(QStringLiteral(":preview"), preview);
        topicQuery.bindValue(QStringLiteral(":search"), normalizedSearchText(title + QLatin1Char(' ') + preview));
        topicQuery.bindValue(QStringLiteral(":created"), createdAt);
        topicQuery.bindValue(QStringLiteral(":updated"), lastPostAt);
        topicQuery.bindValue(QStringLiteral(":last_post"), lastPostAt);
        topicQuery.bindValue(QStringLiteral(":replies"), item.replies);
        topicQuery.bindValue(QStringLiteral(":views"), item.views);
        topicQuery.bindValue(QStringLiteral(":popularity"), item.popularity);
        topicQuery.bindValue(QStringLiteral(":featured"), item.featuredOrder);
        topicQuery.bindValue(QStringLiteral(":latest_sidebar"), item.latestSidebarOrder);
        if (!topicQuery.exec()) {
            setError(errorMessage,
                     queryError(QStringLiteral("Не удалось добавить темы форума"), topicQuery));
            m_database.rollback();
            return false;
        }

        postQuery.bindValue(QStringLiteral(":id"), id + QStringLiteral("-post-0"));
        postQuery.bindValue(QStringLiteral(":topic"), id);
        postQuery.bindValue(QStringLiteral(":author"), QString::fromUtf8(item.author));
        postQuery.bindValue(QStringLiteral(":position"), 0);
        postQuery.bindValue(QStringLiteral(":body"), preview);
        postQuery.bindValue(QStringLiteral(":post_search"), normalizedSearchText(preview));
        postQuery.bindValue(QStringLiteral(":created"), createdAt);
        postQuery.bindValue(QStringLiteral(":updated"), createdAt);
        if (!postQuery.exec()) {
            setError(errorMessage,
                     queryError(QStringLiteral("Не удалось добавить исходные сообщения"), postQuery));
            m_database.rollback();
            return false;
        }

        for (int position = 1; position <= item.replies; ++position) {
            const qint64 totalSpan = qMax(1, item.createdMinutesAgo - item.lastPostMinutesAgo);
            const int minutesAgo = position == item.replies
                                       ? item.lastPostMinutesAgo
                                       : item.createdMinutesAgo
                                             - static_cast<int>((totalSpan * position)
                                                                / qMax(1, item.replies));
            const QString replyTime = isoTimeMinutesAgo(minutesAgo);
            const QString replyAuthor = position % 2 == 0
                                            ? QStringLiteral("olga-sokolova")
                                            : QStringLiteral("sergey-volkov");
            postQuery.bindValue(QStringLiteral(":id"),
                                id + QStringLiteral("-post-") + QString::number(position));
            postQuery.bindValue(QStringLiteral(":topic"), id);
            postQuery.bindValue(QStringLiteral(":author"), replyAuthor);
            postQuery.bindValue(QStringLiteral(":position"), position);
            const QString replyText = replyTexts.at((position - 1) % replyTexts.size());
            postQuery.bindValue(QStringLiteral(":body"), replyText);
            postQuery.bindValue(QStringLiteral(":post_search"),
                                normalizedSearchText(replyText));
            postQuery.bindValue(QStringLiteral(":created"), replyTime);
            postQuery.bindValue(QStringLiteral(":updated"), replyTime);
            if (!postQuery.exec()) {
                setError(errorMessage,
                         queryError(QStringLiteral("Не удалось добавить ответы форума"), postQuery));
                m_database.rollback();
                return false;
            }
        }

        const QStringList itemTags = QString::fromLatin1(item.tags).split(
            QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &tag : itemTags) {
            topicTagQuery.bindValue(QStringLiteral(":topic"), id);
            topicTagQuery.bindValue(QStringLiteral(":tag"), tag);
            if (!topicTagQuery.exec()) {
                setError(errorMessage,
                         queryError(QStringLiteral("Не удалось связать тему и тег"),
                                    topicTagQuery));
                m_database.rollback();
                return false;
            }
        }
    }

    QSqlQuery metaQuery(m_database);
    if (!metaQuery.exec(QStringLiteral(
            "INSERT OR REPLACE INTO forum_meta(key, value) VALUES('demo_seed', 'sketch-v1')"))) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось сохранить версию тестовых данных"),
                            metaQuery));
        m_database.rollback();
        return false;
    }

    if (!m_database.commit()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось сохранить тестовые данные форума"),
                               m_database));
        m_database.rollback();
        return false;
    }
    return true;
}

QJsonArray ForumRepository::categories(QString *errorMessage) const
{
    QJsonArray result;
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT id, slug, name, icon_key, accent_color, sort_order "
            "FROM forum_categories WHERE is_active = 1 ORDER BY sort_order, name"))) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить категории"), query));
        return result;
    }

    while (query.next()) {
        result.append(QJsonObject{
            {QStringLiteral("id"), query.value(0).toString()},
            {QStringLiteral("slug"), query.value(1).toString()},
            {QStringLiteral("name"), query.value(2).toString()},
            {QStringLiteral("icon"), query.value(3).toString()},
            {QStringLiteral("accentColor"), query.value(4).toString()},
            {QStringLiteral("sortOrder"), query.value(5).toInt()}
        });
    }
    if (errorMessage)
        errorMessage->clear();
    return result;
}

QJsonArray ForumRepository::tagsForTopic(const QString &topicId,
                                         QString *errorMessage) const
{
    QJsonArray result;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT g.id, g.slug, g.name FROM forum_tags g "
        "JOIN forum_topic_tags tt ON tt.tag_id = g.id "
        "WHERE tt.topic_id = :topic ORDER BY g.display_order, g.name"));
    query.bindValue(QStringLiteral(":topic"), topicId);
    if (!query.exec()) {
        setError(errorMessage, queryError(QStringLiteral("Не удалось получить теги темы"), query));
        return result;
    }
    while (query.next()) {
        result.append(QJsonObject{
            {QStringLiteral("id"), query.value(0).toString()},
            {QStringLiteral("slug"), query.value(1).toString()},
            {QStringLiteral("name"), query.value(2).toString()}
        });
    }
    return result;
}

bool ForumRepository::isTopicUnread(const QString &topicId,
                                    const QString &lastPostAt,
                                    const QString &userId,
                                    QString *errorMessage) const
{
    if (userId.isEmpty())
        return true;

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT last_read_at FROM forum_read_state "
        "WHERE user_id = :user AND topic_id = :topic"));
    query.bindValue(QStringLiteral(":user"), userId);
    query.bindValue(QStringLiteral(":topic"), topicId);
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось проверить состояние чтения"), query));
        return true;
    }
    if (!query.next())
        return true;
    return query.value(0).toString() < lastPostAt;
}

QJsonObject ForumRepository::topicFromQuery(QSqlQuery &query,
                                            const QString &userId,
                                            QString *errorMessage) const
{
    const QString topicId = query.value(0).toString();
    const QString lastPostAt = query.value(5).toString();
    QString childError;
    const QJsonArray tags = tagsForTopic(topicId, &childError);
    if (!childError.isEmpty()) {
        setError(errorMessage, childError);
        return {};
    }
    const bool unread = isTopicUnread(topicId, lastPostAt, userId, &childError);
    if (!childError.isEmpty()) {
        setError(errorMessage, childError);
        return {};
    }

    return QJsonObject{
        {QStringLiteral("id"), topicId},
        {QStringLiteral("title"), query.value(1).toString()},
        {QStringLiteral("preview"), query.value(2).toString()},
        {QStringLiteral("createdAt"), query.value(3).toString()},
        {QStringLiteral("updatedAt"), query.value(4).toString()},
        {QStringLiteral("lastActivityAt"), lastPostAt},
        {QStringLiteral("replyCount"), query.value(6).toInt()},
        {QStringLiteral("commentCount"), query.value(6).toInt()},
        {QStringLiteral("viewCount"), static_cast<double>(query.value(7).toLongLong())},
        {QStringLiteral("status"), query.value(8).toString()},
        {QStringLiteral("revision"), query.value(9).toInt()},
        {QStringLiteral("isUnread"), unread},
        {QStringLiteral("category"), QJsonObject{
             {QStringLiteral("id"), query.value(12).toString()},
             {QStringLiteral("slug"), query.value(13).toString()},
             {QStringLiteral("name"), query.value(14).toString()},
             {QStringLiteral("icon"), query.value(15).toString()},
             {QStringLiteral("accentColor"), query.value(16).toString()}
         }},
        {QStringLiteral("author"), QJsonObject{
             {QStringLiteral("id"), query.value(17).toString()},
             {QStringLiteral("displayName"), query.value(18).toString()},
             {QStringLiteral("avatarColor"), query.value(19).toString()},
             {QStringLiteral("avatarUrl"), query.value(20).toString()}
         }},
        {QStringLiteral("acceptedPostId"),
         query.value(21).isNull() ? QJsonValue() : QJsonValue(query.value(21).toString())},
        {QStringLiteral("canAcceptSolution"), query.value(17).toString() == userId},
        {QStringLiteral("tags"), tags}
    };
}

QJsonObject ForumRepository::listTopics(const QString &category,
                                        const QString &tag,
                                        const QString &search,
                                        const QString &sort,
                                        const QString &cursor,
                                        int limit,
                                        const QString &userId,
                                        QString *errorMessage) const
{
    limit = std::clamp(limit, 1, 100);
    const int offset = cursorOffset(cursor);

    QString sql = QStringLiteral(
        "SELECT t.id, t.title, t.preview, t.created_at, t.updated_at, t.last_post_at, "
        "t.reply_count, t.view_count, t.status, t.revision, t.popularity_score, "
        "t.featured_order, c.id, c.slug, c.name, c.icon_key, c.accent_color, "
        "u.id, u.display_name, u.avatar_color, COALESCE(ua.avatar_url, ''), "
        "t.accepted_post_id "
        "FROM forum_topics t "
        "JOIN forum_categories c ON c.id = t.category_id "
        "JOIN forum_users u ON u.id = t.author_id "
        "LEFT JOIN forum_user_avatars ua ON ua.user_id = u.id "
        "WHERE t.deleted_at IS NULL AND t.status != 'hidden' ");

    const QString normalizedCategory = category.trimmed();
    const QString normalizedTag = tag.trimmed();
    const QString normalizedSearch = normalizedSearchText(search);
    if (!normalizedCategory.isEmpty() && normalizedCategory != QStringLiteral("all"))
        sql += QStringLiteral("AND (c.id = :category OR c.slug = :category) ");
    if (!normalizedTag.isEmpty()) {
        sql += QStringLiteral(
            "AND EXISTS (SELECT 1 FROM forum_topic_tags x "
            "JOIN forum_tags g ON g.id = x.tag_id "
            "WHERE x.topic_id = t.id AND (g.id = :tag OR g.slug = :tag)) ");
    }
    if (!normalizedSearch.isEmpty()) {
        sql += QStringLiteral(
            "AND (t.search_text LIKE :search ESCAPE '\\' OR EXISTS ("
            "SELECT 1 FROM forum_posts sp WHERE sp.topic_id = t.id "
            "AND sp.deleted_at IS NULL AND sp.search_text LIKE :search ESCAPE '\\')) ");
    }

    const QString normalizedSort = sort.trimmed().toLower();
    if (normalizedSort == QStringLiteral("popular")) {
        sql += QStringLiteral("ORDER BY t.popularity_score DESC, t.last_post_at DESC, t.id DESC ");
    } else if (normalizedSort == QStringLiteral("new")) {
        sql += QStringLiteral("ORDER BY t.created_at DESC, t.id DESC ");
    } else if (normalizedSort == QStringLiteral("featured")) {
        sql += QStringLiteral(
            "ORDER BY CASE WHEN t.featured_order > 0 THEN 0 ELSE 1 END, "
            "t.featured_order, t.last_post_at DESC, t.id DESC ");
    } else {
        sql += QStringLiteral("ORDER BY t.last_post_at DESC, t.id DESC ");
    }
    sql += QStringLiteral("LIMIT :limit OFFSET :offset");

    QSqlQuery query(m_database);
    query.prepare(sql);
    if (!normalizedCategory.isEmpty() && normalizedCategory != QStringLiteral("all"))
        query.bindValue(QStringLiteral(":category"), normalizedCategory);
    if (!normalizedTag.isEmpty())
        query.bindValue(QStringLiteral(":tag"), normalizedTag);
    if (!normalizedSearch.isEmpty()) {
        QString pattern = normalizedSearch;
        pattern.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
        pattern.replace(QLatin1Char('%'), QStringLiteral("\\%"));
        pattern.replace(QLatin1Char('_'), QStringLiteral("\\_"));
        query.bindValue(QStringLiteral(":search"), QLatin1Char('%') + pattern + QLatin1Char('%'));
    }
    query.bindValue(QStringLiteral(":limit"), limit + 1);
    query.bindValue(QStringLiteral(":offset"), offset);
    if (!query.exec()) {
        setError(errorMessage, queryError(QStringLiteral("Не удалось получить темы"), query));
        return {};
    }

    QJsonArray items;
    bool hasMore = false;
    while (query.next()) {
        if (items.size() >= limit) {
            hasMore = true;
            break;
        }
        QString childError;
        const QJsonObject value = topicFromQuery(query, userId, &childError);
        if (!childError.isEmpty()) {
            setError(errorMessage, childError);
            return {};
        }
        items.append(value);
    }

    QJsonObject result{
        {QStringLiteral("items"), items},
        {QStringLiteral("limit"), limit}
    };
    result.insert(QStringLiteral("nextCursor"),
                  hasMore ? QJsonValue(encodeCursor(offset + limit)) : QJsonValue());
    if (errorMessage)
        errorMessage->clear();
    return result;
}

QJsonObject ForumRepository::topic(const QString &topicId,
                                   const QString &userId,
                                   QString *errorMessage) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT t.id, t.title, t.preview, t.created_at, t.updated_at, t.last_post_at, "
        "t.reply_count, t.view_count, t.status, t.revision, t.popularity_score, "
        "t.featured_order, c.id, c.slug, c.name, c.icon_key, c.accent_color, "
        "u.id, u.display_name, u.avatar_color, COALESCE(ua.avatar_url, ''), "
        "t.accepted_post_id "
        "FROM forum_topics t "
        "JOIN forum_categories c ON c.id = t.category_id "
        "JOIN forum_users u ON u.id = t.author_id "
        "LEFT JOIN forum_user_avatars ua ON ua.user_id = u.id "
        "WHERE t.id = :id AND t.deleted_at IS NULL AND t.status != 'hidden'"));
    query.bindValue(QStringLiteral(":id"), topicId);
    if (!query.exec()) {
        setError(errorMessage, queryError(QStringLiteral("Не удалось получить тему"), query));
        return {};
    }
    if (!query.next()) {
        setError(errorMessage, QStringLiteral("topic not found"));
        return {};
    }
    QJsonObject result = topicFromQuery(query, userId, errorMessage);
    if (errorMessage && errorMessage->isEmpty())
        errorMessage->clear();
    return result;
}

QJsonArray ForumRepository::posts(const QString &topicId,
                                  int limit,
                                  int offset,
                                  const QString &userId,
                                  const QString &sort,
                                  QString *errorMessage) const
{
    limit = std::clamp(limit, 1, 200);
    offset = qMax(0, offset);

    QString orderClause;
    const QString normalizedSort = sort.trimmed().toLower();
    if (normalizedSort == QStringLiteral("oldest")) {
        orderClause = QStringLiteral(
            "ORDER BY CASE WHEN p.position = 0 THEN 0 ELSE 1 END, "
            "p.created_at ASC, p.id ASC ");
    } else if (normalizedSort == QStringLiteral("popular")) {
        orderClause = QStringLiteral(
            "ORDER BY CASE WHEN p.position = 0 THEN 0 ELSE 1 END, "
            "p.like_count DESC, p.created_at DESC, p.id DESC ");
    } else {
        orderClause = QStringLiteral(
            "ORDER BY CASE WHEN p.position = 0 THEN 0 ELSE 1 END, "
            "p.created_at DESC, p.id DESC ");
    }

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT p.id, p.topic_id, p.reply_to_id, p.position, p.body, p.created_at, "
        "p.updated_at, p.revision, u.id, u.display_name, u.avatar_color, "
        "COALESCE(ua.avatar_url, ''), p.like_count, "
        "EXISTS(SELECT 1 FROM forum_post_likes l "
        "WHERE l.post_id = p.id AND l.user_id = :user), "
        "CASE WHEN t.accepted_post_id = p.id THEN 1 ELSE 0 END, "
        "ru.id, ru.display_name, ru.avatar_color, COALESCE(rua.avatar_url, ''), rp.body "
        "FROM forum_posts p "
        "JOIN forum_users u ON u.id = p.author_id "
        "JOIN forum_topics t ON t.id = p.topic_id "
        "LEFT JOIN forum_user_avatars ua ON ua.user_id = u.id "
        "LEFT JOIN forum_posts rp ON rp.id = p.reply_to_id "
        "LEFT JOIN forum_users ru ON ru.id = rp.author_id "
        "LEFT JOIN forum_user_avatars rua ON rua.user_id = ru.id "
        "WHERE p.topic_id = :topic AND p.deleted_at IS NULL ")
                  + orderClause
                  + QStringLiteral("LIMIT :limit OFFSET :offset"));
    query.bindValue(QStringLiteral(":topic"), topicId);
    query.bindValue(QStringLiteral(":user"), userId);
    query.bindValue(QStringLiteral(":limit"), limit);
    query.bindValue(QStringLiteral(":offset"), offset);
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить сообщения темы"), query));
        return {};
    }

    QJsonArray result;
    while (query.next()) {
        QJsonObject post{
            {QStringLiteral("id"), query.value(0).toString()},
            {QStringLiteral("topicId"), query.value(1).toString()},
            {QStringLiteral("position"), query.value(3).toInt()},
            {QStringLiteral("body"), query.value(4).toString()},
            {QStringLiteral("createdAt"), query.value(5).toString()},
            {QStringLiteral("updatedAt"), query.value(6).toString()},
            {QStringLiteral("revision"), query.value(7).toInt()},
            {QStringLiteral("likeCount"), query.value(12).toInt()},
            {QStringLiteral("likedByMe"), query.value(13).toBool()},
            {QStringLiteral("isSolution"), query.value(14).toBool()},
            {QStringLiteral("author"), QJsonObject{
                 {QStringLiteral("id"), query.value(8).toString()},
                 {QStringLiteral("displayName"), query.value(9).toString()},
                 {QStringLiteral("avatarColor"), query.value(10).toString()},
                 {QStringLiteral("avatarUrl"), query.value(11).toString()}
             }}
        };
        if (query.value(2).isNull()) {
            post.insert(QStringLiteral("replyToId"), QJsonValue());
            post.insert(QStringLiteral("replyTo"), QJsonValue());
        } else {
            post.insert(QStringLiteral("replyToId"), query.value(2).toString());
            post.insert(QStringLiteral("replyTo"), QJsonObject{
                {QStringLiteral("postId"), query.value(2).toString()},
                {QStringLiteral("body"), query.value(19).toString()},
                {QStringLiteral("author"), QJsonObject{
                     {QStringLiteral("id"), query.value(15).toString()},
                     {QStringLiteral("displayName"), query.value(16).toString()},
                     {QStringLiteral("avatarColor"), query.value(17).toString()},
                     {QStringLiteral("avatarUrl"), query.value(18).toString()}
                 }}
            });
        }
        result.append(post);
    }
    if (errorMessage)
        errorMessage->clear();
    return result;
}

QJsonObject ForumRepository::postById(const QString &postId,
                                      const QString &userId,
                                      QString *errorMessage) const
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT p.id, p.topic_id, p.reply_to_id, p.position, p.body, p.created_at, "
        "p.updated_at, p.revision, u.id, u.display_name, u.avatar_color, "
        "COALESCE(ua.avatar_url, ''), p.like_count, "
        "EXISTS(SELECT 1 FROM forum_post_likes l "
        "WHERE l.post_id = p.id AND l.user_id = :user), "
        "CASE WHEN t.accepted_post_id = p.id THEN 1 ELSE 0 END, "
        "ru.id, ru.display_name, ru.avatar_color, COALESCE(rua.avatar_url, ''), rp.body "
        "FROM forum_posts p "
        "JOIN forum_users u ON u.id = p.author_id "
        "JOIN forum_topics t ON t.id = p.topic_id "
        "LEFT JOIN forum_user_avatars ua ON ua.user_id = u.id "
        "LEFT JOIN forum_posts rp ON rp.id = p.reply_to_id "
        "LEFT JOIN forum_users ru ON ru.id = rp.author_id "
        "LEFT JOIN forum_user_avatars rua ON rua.user_id = ru.id "
        "WHERE p.id = :id AND p.deleted_at IS NULL"));
    query.bindValue(QStringLiteral(":id"), postId);
    query.bindValue(QStringLiteral(":user"), userId);
    if (!query.exec()) {
        setError(errorMessage, queryError(QStringLiteral("Не удалось получить сообщение"), query));
        return {};
    }
    if (!query.next()) {
        setError(errorMessage, QStringLiteral("post not found"));
        return {};
    }

    QJsonObject result{
        {QStringLiteral("id"), query.value(0).toString()},
        {QStringLiteral("topicId"), query.value(1).toString()},
        {QStringLiteral("position"), query.value(3).toInt()},
        {QStringLiteral("body"), query.value(4).toString()},
        {QStringLiteral("createdAt"), query.value(5).toString()},
        {QStringLiteral("updatedAt"), query.value(6).toString()},
        {QStringLiteral("revision"), query.value(7).toInt()},
        {QStringLiteral("likeCount"), query.value(12).toInt()},
        {QStringLiteral("likedByMe"), query.value(13).toBool()},
        {QStringLiteral("isSolution"), query.value(14).toBool()},
        {QStringLiteral("author"), QJsonObject{
             {QStringLiteral("id"), query.value(8).toString()},
             {QStringLiteral("displayName"), query.value(9).toString()},
             {QStringLiteral("avatarColor"), query.value(10).toString()},
             {QStringLiteral("avatarUrl"), query.value(11).toString()}
         }}
    };
    if (query.value(2).isNull()) {
        result.insert(QStringLiteral("replyToId"), QJsonValue());
        result.insert(QStringLiteral("replyTo"), QJsonValue());
    } else {
        result.insert(QStringLiteral("replyToId"), query.value(2).toString());
        result.insert(QStringLiteral("replyTo"), QJsonObject{
            {QStringLiteral("postId"), query.value(2).toString()},
            {QStringLiteral("body"), query.value(19).toString()},
            {QStringLiteral("author"), QJsonObject{
                 {QStringLiteral("id"), query.value(15).toString()},
                 {QStringLiteral("displayName"), query.value(16).toString()},
                 {QStringLiteral("avatarColor"), query.value(17).toString()},
                 {QStringLiteral("avatarUrl"), query.value(18).toString()}
             }}
        });
    }
    if (errorMessage)
        errorMessage->clear();
    return result;
}

QJsonArray ForumRepository::popularTopics(int limit, QString *errorMessage) const
{
    limit = std::clamp(limit, 1, 50);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT id, title, view_count FROM forum_topics "
        "WHERE deleted_at IS NULL AND status != 'hidden' AND popularity_score > 0 "
        "ORDER BY popularity_score DESC, last_post_at DESC, id DESC LIMIT :limit"));
    query.bindValue(QStringLiteral(":limit"), limit);
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить популярные темы"), query));
        return {};
    }
    QJsonArray result;
    int rank = 1;
    while (query.next()) {
        result.append(QJsonObject{
            {QStringLiteral("rank"), rank++},
            {QStringLiteral("id"), query.value(0).toString()},
            {QStringLiteral("title"), query.value(1).toString()},
            {QStringLiteral("viewCount"), static_cast<double>(query.value(2).toLongLong())}
        });
    }
    if (errorMessage)
        errorMessage->clear();
    return result;
}

QJsonArray ForumRepository::latestReplies(const QString &userId,
                                          int limit,
                                          QString *errorMessage) const
{
    limit = std::clamp(limit, 1, 50);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT p.id, p.topic_id, t.title, p.created_at, u.id, u.display_name, "
        "u.avatar_color, COALESCE(ua.avatar_url, ''), t.last_post_at "
        "FROM forum_posts p "
        "JOIN forum_posts addressed ON addressed.id = p.reply_to_id "
        "JOIN forum_topics t ON t.id = p.topic_id "
        "JOIN forum_users u ON u.id = p.author_id "
        "LEFT JOIN forum_user_avatars ua ON ua.user_id = u.id "
        "WHERE p.position > 0 AND p.deleted_at IS NULL AND t.deleted_at IS NULL "
        "AND addressed.deleted_at IS NULL AND addressed.author_id = :user "
        "AND p.author_id != :user "
        "AND t.status != 'hidden' "
        "ORDER BY p.created_at DESC, p.id DESC LIMIT :limit"));
    query.bindValue(QStringLiteral(":user"), userId);
    query.bindValue(QStringLiteral(":limit"), limit);
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить новые ответы"), query));
        return {};
    }
    QJsonArray result;
    while (query.next()) {
        QString readError;
        const bool unread = isTopicUnread(query.value(1).toString(),
                                          query.value(8).toString(),
                                          userId,
                                          &readError);
        if (!readError.isEmpty()) {
            setError(errorMessage, readError);
            return {};
        }
        result.append(QJsonObject{
            {QStringLiteral("id"), query.value(0).toString()},
            {QStringLiteral("topicId"), query.value(1).toString()},
            {QStringLiteral("topicTitle"), query.value(2).toString()},
            {QStringLiteral("displayTitle"),
             QStringLiteral("Re: ") + query.value(2).toString()},
            {QStringLiteral("createdAt"), query.value(3).toString()},
            {QStringLiteral("isUnread"), unread},
            {QStringLiteral("author"), QJsonObject{
                 {QStringLiteral("id"), query.value(4).toString()},
                 {QStringLiteral("displayName"), query.value(5).toString()},
                 {QStringLiteral("avatarColor"), query.value(6).toString()},
                 {QStringLiteral("avatarUrl"), query.value(7).toString()}
             }}
        });
    }
    if (errorMessage)
        errorMessage->clear();
    return result;
}

QJsonArray ForumRepository::popularTags(int limit, QString *errorMessage) const
{
    limit = std::clamp(limit, 1, 50);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT g.id, g.slug, g.name, COUNT(tt.topic_id) AS topic_count "
        "FROM forum_tags g LEFT JOIN forum_topic_tags tt ON tt.tag_id = g.id "
        "GROUP BY g.id, g.slug, g.name, g.display_order "
        "ORDER BY g.display_order, topic_count DESC, g.name LIMIT :limit"));
    query.bindValue(QStringLiteral(":limit"), limit);
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить популярные теги"), query));
        return {};
    }
    QJsonArray result;
    while (query.next()) {
        result.append(QJsonObject{
            {QStringLiteral("id"), query.value(0).toString()},
            {QStringLiteral("slug"), query.value(1).toString()},
            {QStringLiteral("name"), query.value(2).toString()},
            {QStringLiteral("topicCount"), query.value(3).toInt()}
        });
    }
    if (errorMessage)
        errorMessage->clear();
    return result;
}

bool ForumRepository::ensureUser(const QString &id,
                                 const QString &displayName,
                                 const QString &avatarColor,
                                 QString *errorMessage)
{
    if (id.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("user id is required"));
        return false;
    }

    const QString timestamp = nowUtc();
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO forum_users(id, display_name, avatar_color, created_at, updated_at) "
        "VALUES(:id, :name, :color, :created, :updated) "
        "ON CONFLICT(id) DO UPDATE SET display_name = CASE WHEN forum_users.profile_revision > 0 "
        "THEN forum_users.display_name ELSE excluded.display_name END, "
        "avatar_color = excluded.avatar_color, updated_at = excluded.updated_at"));
    query.bindValue(QStringLiteral(":id"), id);
    query.bindValue(QStringLiteral(":name"),
                    displayName.trimmed().isEmpty() ? QStringLiteral("Пользователь")
                                                    : displayName.trimmed().left(120));
    query.bindValue(QStringLiteral(":color"),
                    avatarColor.trimmed().isEmpty() ? QStringLiteral("#7650C6")
                                                   : avatarColor.trimmed().left(16));
    query.bindValue(QStringLiteral(":created"), timestamp);
    query.bindValue(QStringLiteral(":updated"), timestamp);
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось сохранить пользователя форума"), query));
        return false;
    }
    return true;
}

bool ForumRepository::appendChange(const QString &entityType,
                                   const QString &entityId,
                                   const QString &operation,
                                   QString *errorMessage)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO forum_change_log(entity_type, entity_id, operation, changed_at) "
        "VALUES(:type, :id, :operation, :changed)"));
    query.bindValue(QStringLiteral(":type"), entityType);
    query.bindValue(QStringLiteral(":id"), entityId);
    query.bindValue(QStringLiteral(":operation"), operation);
    query.bindValue(QStringLiteral(":changed"), nowUtc());
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось записать изменение форума"), query));
        return false;
    }
    return true;
}

bool ForumRepository::createTopic(const QString &topicId,
                                  const QString &authorId,
                                  const QString &authorName,
                                  const QString &avatarColor,
                                  const QString &categoryId,
                                  const QString &title,
                                  const QString &body,
                                  const QStringList &tags,
                                  QJsonObject &outTopic,
                                  QString *errorMessage)
{
    outTopic = {};
    QSqlQuery categoryQuery(m_database);
    categoryQuery.prepare(QStringLiteral(
        "SELECT id FROM forum_categories "
        "WHERE is_active = 1 AND (id = :category OR slug = :category)"));
    categoryQuery.bindValue(QStringLiteral(":category"), categoryId.trimmed());
    if (!categoryQuery.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось проверить категорию"), categoryQuery));
        return false;
    }
    if (!categoryQuery.next()) {
        setError(errorMessage, QStringLiteral("category not found"));
        return false;
    }
    const QString resolvedCategoryId = categoryQuery.value(0).toString();

    if (!m_database.transaction()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось начать создание темы"), m_database));
        return false;
    }
    QString operationError;
    if (!ensureUser(authorId, authorName, avatarColor, &operationError)) {
        m_database.rollback();
        setError(errorMessage, operationError);
        return false;
    }

    const QString timestamp = nowUtc();
    const QString normalizedTitle = title.trimmed();
    const QString normalizedBody = body.trimmed();
    const QString preview = previewFromBody(normalizedBody);

    QSqlQuery topicQuery(m_database);
    topicQuery.prepare(QStringLiteral(
        "INSERT INTO forum_topics("
        "id, category_id, author_id, title, preview, search_text, created_at, updated_at, "
        "last_post_at, reply_count, view_count, popularity_score, featured_order, "
        "latest_sidebar_order, status, revision) "
        "VALUES(:id, :category, :author, :title, :preview, :search, :created, :updated, "
        ":last_post, 0, 0, 0, 0, 0, 'open', 1)"));
    topicQuery.bindValue(QStringLiteral(":id"), topicId);
    topicQuery.bindValue(QStringLiteral(":category"), resolvedCategoryId);
    topicQuery.bindValue(QStringLiteral(":author"), authorId);
    topicQuery.bindValue(QStringLiteral(":title"), normalizedTitle);
    topicQuery.bindValue(QStringLiteral(":preview"), preview);
    topicQuery.bindValue(QStringLiteral(":search"),
                         normalizedSearchText(normalizedTitle + QLatin1Char(' ') + preview));
    topicQuery.bindValue(QStringLiteral(":created"), timestamp);
    topicQuery.bindValue(QStringLiteral(":updated"), timestamp);
    topicQuery.bindValue(QStringLiteral(":last_post"), timestamp);
    if (!topicQuery.exec()) {
        m_database.rollback();
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось создать тему"), topicQuery));
        return false;
    }

    const QString firstPostId = topicId + QStringLiteral("-post-0");
    QSqlQuery postQuery(m_database);
    postQuery.prepare(QStringLiteral(
        "INSERT INTO forum_posts("
        "id, topic_id, author_id, position, body, search_text, "
        "created_at, updated_at, revision) "
        "VALUES(:id, :topic, :author, 0, :body, :search, :created, :updated, 1)"));
    postQuery.bindValue(QStringLiteral(":id"), firstPostId);
    postQuery.bindValue(QStringLiteral(":topic"), topicId);
    postQuery.bindValue(QStringLiteral(":author"), authorId);
    postQuery.bindValue(QStringLiteral(":body"), normalizedBody);
    postQuery.bindValue(QStringLiteral(":search"), normalizedSearchText(normalizedBody));
    postQuery.bindValue(QStringLiteral(":created"), timestamp);
    postQuery.bindValue(QStringLiteral(":updated"), timestamp);
    if (!postQuery.exec()) {
        m_database.rollback();
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось сохранить текст темы"), postQuery));
        return false;
    }

    int customTagOrder = 100;
    QStringList uniqueTags;
    for (const QString &tagNameValue : tags) {
        const QString tagName = tagNameValue.trimmed().left(80);
        const QString slug = tagSlug(tagName);
        if (tagName.isEmpty() || slug.isEmpty() || uniqueTags.contains(slug))
            continue;
        uniqueTags.append(slug);

        QSqlQuery insertTag(m_database);
        insertTag.prepare(QStringLiteral(
            "INSERT INTO forum_tags(id, slug, name, display_order) "
            "VALUES(:id, :slug, :name, :display_order) "
            "ON CONFLICT(slug) DO NOTHING"));
        insertTag.bindValue(QStringLiteral(":id"), slug);
        insertTag.bindValue(QStringLiteral(":slug"), slug);
        insertTag.bindValue(QStringLiteral(":name"), tagName);
        insertTag.bindValue(QStringLiteral(":display_order"), customTagOrder++);
        if (!insertTag.exec()) {
            m_database.rollback();
            setError(errorMessage,
                     queryError(QStringLiteral("Не удалось сохранить тег"), insertTag));
            return false;
        }

        QSqlQuery linkTag(m_database);
        linkTag.prepare(QStringLiteral(
            "INSERT OR IGNORE INTO forum_topic_tags(topic_id, tag_id) "
            "SELECT :topic, id FROM forum_tags WHERE slug = :slug"));
        linkTag.bindValue(QStringLiteral(":topic"), topicId);
        linkTag.bindValue(QStringLiteral(":slug"), slug);
        if (!linkTag.exec()) {
            m_database.rollback();
            setError(errorMessage,
                     queryError(QStringLiteral("Не удалось добавить тег к теме"), linkTag));
            return false;
        }
    }

    if (!appendChange(QStringLiteral("topic"), topicId, QStringLiteral("created"),
                      &operationError)
        || !appendChange(QStringLiteral("post"), firstPostId, QStringLiteral("created"),
                         &operationError)) {
        m_database.rollback();
        setError(errorMessage, operationError);
        return false;
    }

    if (!m_database.commit()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось завершить создание темы"), m_database));
        m_database.rollback();
        return false;
    }

    outTopic = topic(topicId, authorId, errorMessage);
    return !outTopic.isEmpty();
}

bool ForumRepository::createPost(const QString &postId,
                                 const QString &topicId,
                                 const QString &authorId,
                                 const QString &authorName,
                                 const QString &avatarColor,
                                 const QString &body,
                                 const QString &replyToId,
                                 QJsonObject &outPost,
                                 QString *errorMessage)
{
    outPost = {};
    if (!m_database.transaction()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось начать создание ответа"), m_database));
        return false;
    }

    QString operationError;
    if (!ensureUser(authorId, authorName, avatarColor, &operationError)) {
        m_database.rollback();
        setError(errorMessage, operationError);
        return false;
    }

    QSqlQuery topicQuery(m_database);
    topicQuery.prepare(QStringLiteral(
        "SELECT status, COALESCE(MAX(p.position), 0) "
        "FROM forum_topics t LEFT JOIN forum_posts p ON p.topic_id = t.id "
        "WHERE t.id = :topic AND t.deleted_at IS NULL GROUP BY t.id, t.status"));
    topicQuery.bindValue(QStringLiteral(":topic"), topicId);
    if (!topicQuery.exec() || !topicQuery.next()) {
        m_database.rollback();
        setError(errorMessage,
                 topicQuery.lastError().isValid()
                     ? queryError(QStringLiteral("Не удалось проверить тему"), topicQuery)
                     : QStringLiteral("topic not found"));
        return false;
    }
    if (topicQuery.value(0).toString() != QStringLiteral("open")) {
        m_database.rollback();
        setError(errorMessage, QStringLiteral("topic is closed"));
        return false;
    }
    const int position = topicQuery.value(1).toInt() + 1;

    if (!replyToId.trimmed().isEmpty()) {
        QSqlQuery replyQuery(m_database);
        replyQuery.prepare(QStringLiteral(
            "SELECT 1 FROM forum_posts WHERE id = :id AND topic_id = :topic "
            "AND deleted_at IS NULL"));
        replyQuery.bindValue(QStringLiteral(":id"), replyToId.trimmed());
        replyQuery.bindValue(QStringLiteral(":topic"), topicId);
        if (!replyQuery.exec() || !replyQuery.next()) {
            m_database.rollback();
            setError(errorMessage, QStringLiteral("reply target not found"));
            return false;
        }
    }

    const QString timestamp = nowUtc();
    QSqlQuery postQuery(m_database);
    postQuery.prepare(QStringLiteral(
        "INSERT INTO forum_posts("
        "id, topic_id, author_id, reply_to_id, position, body, search_text, "
        "created_at, updated_at, revision) "
        "VALUES(:id, :topic, :author, :reply_to, :position, :body, :search, "
        ":created, :updated, 1)"));
    postQuery.bindValue(QStringLiteral(":id"), postId);
    postQuery.bindValue(QStringLiteral(":topic"), topicId);
    postQuery.bindValue(QStringLiteral(":author"), authorId);
    if (replyToId.trimmed().isEmpty())
        postQuery.bindValue(QStringLiteral(":reply_to"), QVariant());
    else
        postQuery.bindValue(QStringLiteral(":reply_to"), replyToId.trimmed());
    postQuery.bindValue(QStringLiteral(":position"), position);
    postQuery.bindValue(QStringLiteral(":body"), body.trimmed());
    postQuery.bindValue(QStringLiteral(":search"), normalizedSearchText(body));
    postQuery.bindValue(QStringLiteral(":created"), timestamp);
    postQuery.bindValue(QStringLiteral(":updated"), timestamp);
    if (!postQuery.exec()) {
        m_database.rollback();
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось создать ответ"), postQuery));
        return false;
    }

    QSqlQuery updateTopic(m_database);
    updateTopic.prepare(QStringLiteral(
        "UPDATE forum_topics SET reply_count = reply_count + 1, "
        "last_post_at = :time, updated_at = :time, revision = revision + 1, "
        "popularity_score = popularity_score + 2 WHERE id = :topic"));
    updateTopic.bindValue(QStringLiteral(":time"), timestamp);
    updateTopic.bindValue(QStringLiteral(":topic"), topicId);
    if (!updateTopic.exec()
        || !appendChange(QStringLiteral("post"), postId, QStringLiteral("created"),
                         &operationError)
        || !appendChange(QStringLiteral("topic"), topicId, QStringLiteral("updated"),
                         &operationError)) {
        m_database.rollback();
        setError(errorMessage,
                 operationError.isEmpty()
                     ? queryError(QStringLiteral("Не удалось обновить тему"), updateTopic)
                     : operationError);
        return false;
    }

    if (!m_database.commit()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось завершить создание ответа"), m_database));
        m_database.rollback();
        return false;
    }

    outPost = postById(postId, authorId, errorMessage);
    return !outPost.isEmpty();
}

bool ForumRepository::incrementView(const QString &topicId,
                                    QJsonObject &outResult,
                                    QString *errorMessage)
{
    outResult = {};
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE forum_topics SET view_count = view_count + 1 "
        "WHERE id = :topic AND deleted_at IS NULL"));
    query.bindValue(QStringLiteral(":topic"), topicId);
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось увеличить число просмотров"), query));
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(errorMessage, QStringLiteral("topic not found"));
        return false;
    }

    QSqlQuery countQuery(m_database);
    countQuery.prepare(QStringLiteral(
        "SELECT view_count FROM forum_topics WHERE id = :topic"));
    countQuery.bindValue(QStringLiteral(":topic"), topicId);
    if (!countQuery.exec() || !countQuery.next()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить число просмотров"), countQuery));
        return false;
    }
    outResult = QJsonObject{
        {QStringLiteral("topicId"), topicId},
        {QStringLiteral("viewCount"), static_cast<double>(countQuery.value(0).toLongLong())}
    };
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool ForumRepository::markRead(const QString &userId,
                               const QString &topicId,
                               QString *errorMessage)
{
    QSqlQuery postQuery(m_database);
    postQuery.prepare(QStringLiteral(
        "SELECT id, created_at FROM forum_posts "
        "WHERE topic_id = :topic AND deleted_at IS NULL "
        "ORDER BY position DESC LIMIT 1"));
    postQuery.bindValue(QStringLiteral(":topic"), topicId);
    if (!postQuery.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить последнее сообщение"), postQuery));
        return false;
    }
    if (!postQuery.next()) {
        setError(errorMessage, QStringLiteral("topic not found"));
        return false;
    }

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO forum_read_state(user_id, topic_id, last_read_post_id, last_read_at) "
        "VALUES(:user, :topic, :post, :read_at) "
        "ON CONFLICT(user_id, topic_id) DO UPDATE SET "
        "last_read_post_id = excluded.last_read_post_id, "
        "last_read_at = excluded.last_read_at"));
    query.bindValue(QStringLiteral(":user"), userId);
    query.bindValue(QStringLiteral(":topic"), topicId);
    query.bindValue(QStringLiteral(":post"), postQuery.value(0).toString());
    query.bindValue(QStringLiteral(":read_at"), postQuery.value(1).toString());
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось отметить тему прочитанной"), query));
        return false;
    }
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool ForumRepository::setPostLiked(const QString &postId,
                                   const QString &userId,
                                   const QString &displayName,
                                   const QString &avatarColor,
                                   bool liked,
                                   QJsonObject &outResult,
                                   QString *errorMessage)
{
    outResult = {};
    if (!m_database.transaction()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось начать обновление лайка"),
                               m_database));
        return false;
    }

    QString operationError;
    if (!ensureUser(userId, displayName, avatarColor, &operationError)) {
        m_database.rollback();
        setError(errorMessage, operationError);
        return false;
    }

    QSqlQuery postQuery(m_database);
    postQuery.prepare(QStringLiteral(
        "SELECT id FROM forum_posts WHERE id = :post AND deleted_at IS NULL"));
    postQuery.bindValue(QStringLiteral(":post"), postId);
    if (!postQuery.exec() || !postQuery.next()) {
        m_database.rollback();
        setError(errorMessage,
                 postQuery.lastError().isValid()
                     ? queryError(QStringLiteral("Не удалось проверить ответ"), postQuery)
                     : QStringLiteral("post not found"));
        return false;
    }

    QSqlQuery likeQuery(m_database);
    if (liked) {
        likeQuery.prepare(QStringLiteral(
            "INSERT OR IGNORE INTO forum_post_likes(post_id, user_id, created_at) "
            "VALUES(:post, :user, :created)"));
        likeQuery.bindValue(QStringLiteral(":created"), nowUtc());
    } else {
        likeQuery.prepare(QStringLiteral(
            "DELETE FROM forum_post_likes WHERE post_id = :post AND user_id = :user"));
    }
    likeQuery.bindValue(QStringLiteral(":post"), postId);
    likeQuery.bindValue(QStringLiteral(":user"), userId);
    if (!likeQuery.exec()) {
        m_database.rollback();
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось обновить лайк"), likeQuery));
        return false;
    }

    QSqlQuery updateQuery(m_database);
    updateQuery.prepare(QStringLiteral(
        "UPDATE forum_posts SET like_count = ("
        "SELECT COUNT(*) FROM forum_post_likes WHERE post_id = :post), "
        "revision = revision + 1, updated_at = :updated WHERE id = :post"));
    updateQuery.bindValue(QStringLiteral(":post"), postId);
    updateQuery.bindValue(QStringLiteral(":updated"), nowUtc());
    if (!updateQuery.exec()
        || !appendChange(QStringLiteral("post"), postId,
                         QStringLiteral("updated"), &operationError)) {
        m_database.rollback();
        setError(errorMessage,
                 operationError.isEmpty()
                     ? queryError(QStringLiteral("Не удалось обновить счётчик лайков"),
                                  updateQuery)
                     : operationError);
        return false;
    }

    QSqlQuery resultQuery(m_database);
    resultQuery.prepare(QStringLiteral(
        "SELECT like_count FROM forum_posts WHERE id = :post"));
    resultQuery.bindValue(QStringLiteral(":post"), postId);
    if (!resultQuery.exec() || !resultQuery.next()) {
        m_database.rollback();
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить число лайков"), resultQuery));
        return false;
    }
    const int likeCount = resultQuery.value(0).toInt();

    if (!m_database.commit()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось сохранить лайк"), m_database));
        m_database.rollback();
        return false;
    }

    outResult = QJsonObject{
        {QStringLiteral("postId"), postId},
        {QStringLiteral("liked"), liked},
        {QStringLiteral("likeCount"), likeCount}
    };
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool ForumRepository::setAcceptedPost(const QString &topicId,
                                      const QString &postId,
                                      const QString &userId,
                                      QJsonObject &outResult,
                                      QString *errorMessage)
{
    outResult = {};
    if (!m_database.transaction()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось начать выбор решения"),
                               m_database));
        return false;
    }

    QSqlQuery topicQuery(m_database);
    topicQuery.prepare(QStringLiteral(
        "SELECT author_id FROM forum_topics "
        "WHERE id = :topic AND deleted_at IS NULL"));
    topicQuery.bindValue(QStringLiteral(":topic"), topicId);
    if (!topicQuery.exec() || !topicQuery.next()) {
        m_database.rollback();
        setError(errorMessage,
                 topicQuery.lastError().isValid()
                     ? queryError(QStringLiteral("Не удалось проверить тему"), topicQuery)
                     : QStringLiteral("topic not found"));
        return false;
    }
    if (topicQuery.value(0).toString() != userId) {
        m_database.rollback();
        setError(errorMessage,
                 QStringLiteral("only topic author can select solution"));
        return false;
    }

    const QString normalizedPostId = postId.trimmed();
    if (!normalizedPostId.isEmpty()) {
        QSqlQuery postQuery(m_database);
        postQuery.prepare(QStringLiteral(
            "SELECT position FROM forum_posts "
            "WHERE id = :post AND topic_id = :topic AND deleted_at IS NULL"));
        postQuery.bindValue(QStringLiteral(":post"), normalizedPostId);
        postQuery.bindValue(QStringLiteral(":topic"), topicId);
        if (!postQuery.exec() || !postQuery.next()) {
            m_database.rollback();
            setError(errorMessage, QStringLiteral("post not found"));
            return false;
        }
        if (postQuery.value(0).toInt() == 0) {
            m_database.rollback();
            setError(errorMessage, QStringLiteral("opening post cannot be solution"));
            return false;
        }
    }

    const QString timestamp = nowUtc();
    QSqlQuery updateQuery(m_database);
    updateQuery.prepare(QStringLiteral(
        "UPDATE forum_topics SET accepted_post_id = :post, updated_at = :updated, "
        "revision = revision + 1 WHERE id = :topic"));
    updateQuery.bindValue(QStringLiteral(":post"),
                          normalizedPostId.isEmpty() ? QVariant() : normalizedPostId);
    updateQuery.bindValue(QStringLiteral(":updated"), timestamp);
    updateQuery.bindValue(QStringLiteral(":topic"), topicId);
    QString operationError;
    if (!updateQuery.exec()
        || !appendChange(QStringLiteral("topic"), topicId,
                         QStringLiteral("updated"), &operationError)) {
        m_database.rollback();
        setError(errorMessage,
                 operationError.isEmpty()
                     ? queryError(QStringLiteral("Не удалось сохранить решение"), updateQuery)
                     : operationError);
        return false;
    }

    if (!m_database.commit()) {
        setError(errorMessage,
                 databaseError(QStringLiteral("Не удалось завершить выбор решения"),
                               m_database));
        m_database.rollback();
        return false;
    }

    outResult = QJsonObject{
        {QStringLiteral("topicId"), topicId},
        {QStringLiteral("acceptedPostId"),
         normalizedPostId.isEmpty() ? QJsonValue() : QJsonValue(normalizedPostId)}
    };
    if (errorMessage)
        errorMessage->clear();
    return true;
}

qint64 ForumRepository::currentChangeCursor(QString *errorMessage) const
{
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral(
            "SELECT COALESCE(MAX(sequence), 0) FROM forum_change_log"))
        || !query.next()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить курсор синхронизации"), query));
        return -1;
    }
    if (errorMessage)
        errorMessage->clear();
    return query.value(0).toLongLong();
}

QJsonObject ForumRepository::changes(qint64 afterCursor,
                                     int limit,
                                     QString *errorMessage) const
{
    afterCursor = qMax<qint64>(0, afterCursor);
    limit = std::clamp(limit, 1, 500);
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT sequence, entity_type, entity_id, operation, changed_at "
        "FROM forum_change_log WHERE sequence > :after "
        "ORDER BY sequence LIMIT :limit"));
    query.bindValue(QStringLiteral(":after"), afterCursor);
    query.bindValue(QStringLiteral(":limit"), limit);
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось получить изменения форума"), query));
        return {};
    }

    struct ChangeRow {
        qint64 sequence;
        QString type;
        QString id;
        QString operation;
        QString changedAt;
    };
    QList<ChangeRow> rows;
    while (query.next()) {
        rows.append(ChangeRow{
            query.value(0).toLongLong(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString()
        });
    }

    QJsonArray items;
    qint64 responseCursor = afterCursor;
    for (const ChangeRow &row : rows) {
        QJsonObject item{
            {QStringLiteral("cursor"), static_cast<double>(row.sequence)},
            {QStringLiteral("entity"), row.type},
            {QStringLiteral("entityId"), row.id},
            {QStringLiteral("operation"), row.operation},
            {QStringLiteral("changedAt"), row.changedAt}
        };
        QString childError;
        if (row.operation != QStringLiteral("deleted")) {
            if (row.type == QStringLiteral("topic")) {
                const QJsonObject data = topic(row.id, QString(), &childError);
                if (childError != QStringLiteral("topic not found"))
                    item.insert(QStringLiteral("data"), data);
            } else if (row.type == QStringLiteral("post")) {
                const QJsonObject data = postById(row.id, QString(), &childError);
                if (childError != QStringLiteral("post not found"))
                    item.insert(QStringLiteral("data"), data);
            }
        }
        if (!childError.isEmpty()
            && childError != QStringLiteral("topic not found")
            && childError != QStringLiteral("post not found")) {
            setError(errorMessage, childError);
            return {};
        }
        items.append(item);
        responseCursor = row.sequence;
    }

    QString cursorError;
    const qint64 serverCursor = currentChangeCursor(&cursorError);
    if (!cursorError.isEmpty()) {
        setError(errorMessage, cursorError);
        return {};
    }
    if (errorMessage)
        errorMessage->clear();
    return QJsonObject{
        {QStringLiteral("items"), items},
        {QStringLiteral("cursor"), static_cast<double>(responseCursor)},
        {QStringLiteral("serverCursor"), static_cast<double>(serverCursor)},
        {QStringLiteral("hasMore"), responseCursor < serverCursor}
    };
}

bool ForumRepository::findIdempotentResponse(const QString &requestId,
                                             QJsonObject &outResponse,
                                             QString *errorMessage) const
{
    outResponse = {};
    if (requestId.trimmed().isEmpty())
        return false;

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "SELECT response_json FROM forum_idempotency WHERE request_id = :id"));
    query.bindValue(QStringLiteral(":id"), requestId.trimmed());
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось проверить повторный запрос"), query));
        return false;
    }
    if (!query.next()) {
        if (errorMessage)
            errorMessage->clear();
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(query.value(0).toByteArray());
    if (!document.isObject()) {
        setError(errorMessage, QStringLiteral("Сохранённый ответ запроса повреждён"));
        return false;
    }
    outResponse = document.object();
    if (errorMessage)
        errorMessage->clear();
    return true;
}

bool ForumRepository::storeIdempotentResponse(const QString &requestId,
                                              const QJsonObject &response,
                                              QString *errorMessage)
{
    if (requestId.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("request id is required"));
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT OR IGNORE INTO forum_idempotency(request_id, response_json, created_at) "
        "VALUES(:id, :response, :created)"));
    query.bindValue(QStringLiteral(":id"), requestId.trimmed());
    query.bindValue(QStringLiteral(":response"),
                    QJsonDocument(response).toJson(QJsonDocument::Compact));
    query.bindValue(QStringLiteral(":created"), nowUtc());
    if (!query.exec()) {
        setError(errorMessage,
                 queryError(QStringLiteral("Не удалось сохранить результат запроса"), query));
        return false;
    }
    if (errorMessage)
        errorMessage->clear();
    return true;
}


QJsonObject ForumRepository::userProfile(const QString &userId, const QString &name,
                                        const QString &color, QString *errorMessage)
{
    if (errorMessage) errorMessage->clear();
    QSqlQuery exists(m_database);
    exists.prepare(QStringLiteral("SELECT id FROM forum_users WHERE id = ?"));
    exists.addBindValue(userId);
    if (!exists.exec()) { setError(errorMessage, exists.lastError().text()); return {}; }
    if (!exists.next() && !ensureUser(userId, name, color, errorMessage)) return {};
    QSqlQuery q(m_database);
    q.prepare(QStringLiteral(
        "SELECT u.display_name,u.profile_email,u.profile_phone,u.profile_job_title,"
        "u.created_at,u.profile_revision,COALESCE(a.avatar_url,''),u.avatar_color "
        "FROM forum_users u LEFT JOIN forum_user_avatars a ON a.user_id=u.id WHERE u.id=?"));
    q.addBindValue(userId);
    if (!q.exec() || !q.next()) { setError(errorMessage, q.lastError().text()); return {}; }
    QJsonObject profile{{"id",userId},{"displayName",q.value(0).toString()},
        {"email",q.value(1).toString()},{"phone",q.value(2).toString()},
        {"jobTitle",q.value(3).toString()},{"createdAt",q.value(4).toString()},
        {"revision",q.value(5).toInt()},{"avatarUrl",q.value(6).toString()},
        {"avatarColor",q.value(7).toString()}};
    QSqlQuery count(m_database);
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM forum_posts p JOIN forum_topics t ON t.id=p.topic_id "
                                 "WHERE p.author_id=? AND p.position>0 AND p.deleted_at IS NULL AND t.deleted_at IS NULL"));
    count.addBindValue(userId);
    if (!count.exec() || !count.next()) { setError(errorMessage,count.lastError().text()); return {}; }
    profile.insert("forumReplyCount",count.value(0).toInt());
    QSqlQuery recent(m_database);
    recent.prepare(QStringLiteral("SELECT p.id,p.topic_id,t.title,p.created_at FROM forum_posts p "
        "JOIN forum_topics t ON t.id=p.topic_id WHERE p.author_id=? AND p.position>0 "
        "AND p.deleted_at IS NULL AND t.deleted_at IS NULL ORDER BY p.created_at DESC,p.id DESC LIMIT 20"));
    recent.addBindValue(userId);
    if (!recent.exec()) { setError(errorMessage,recent.lastError().text()); return {}; }
    QJsonArray activity;
    while (recent.next()) activity.append(QJsonObject{{"kind","forum"},{"postId",recent.value(0).toString()},
        {"topicId",recent.value(1).toString()},{"title",recent.value(2).toString()},{"at",recent.value(3).toString()}});
    profile.insert("recentForumActivity",activity);
    return profile;
}

bool ForumRepository::updateUserProfile(const QString &userId, const QString &name,
                                        const QString &color, const QJsonObject &patch,
                                        QJsonObject &result, QString *errorMessage)
{
    const QJsonObject current = userProfile(userId,name,color,errorMessage);
    if (current.isEmpty()) return false;
    if (!m_database.transaction()) { setError(errorMessage,m_database.lastError().text()); return false; }
    auto fail = [&](const QString &error) { m_database.rollback(); setError(errorMessage,error); return false; };
    QSqlQuery q(m_database);
    q.prepare(QStringLiteral("UPDATE forum_users SET display_name=?,profile_email=?,profile_phone=?,"
        "profile_job_title=?,profile_revision=profile_revision+1,updated_at=? WHERE id=? AND profile_revision=?"));
    q.addBindValue(patch.value("displayName").toString());
    q.addBindValue(patch.value("email").toString());
    q.addBindValue(patch.value("phone").toString());
    q.addBindValue(patch.value("jobTitle").toString());
    q.addBindValue(nowUtc());q.addBindValue(userId);q.addBindValue(patch.value("revision").toInt(-1));
    if (!q.exec()) return fail(q.lastError().text());
    if (q.numRowsAffected()!=1) return fail(QStringLiteral("profile_conflict"));
    if (patch.contains("avatarData")) {
        QSqlQuery avatar(m_database);
        const QString data = patch.value("avatarData").toString();
        if (data.isEmpty()) {
            avatar.prepare(QStringLiteral("DELETE FROM forum_user_avatars WHERE user_id=?"));
            avatar.addBindValue(userId);
        } else {
            avatar.prepare(QStringLiteral("INSERT INTO forum_user_avatars(user_id,avatar_url,mime_type,byte_size,updated_at) "
                "VALUES(?,?,?,?,?) ON CONFLICT(user_id) DO UPDATE SET avatar_url=excluded.avatar_url,"
                "storage_key='',mime_type=excluded.mime_type,byte_size=excluded.byte_size,updated_at=excluded.updated_at"));
            avatar.addBindValue(userId);avatar.addBindValue(data);avatar.addBindValue(QStringLiteral("image/jpeg"));
            avatar.addBindValue(QByteArray::fromBase64(data.section(',',1).toLatin1()).size());avatar.addBindValue(nowUtc());
        }
        if (!avatar.exec()) return fail(avatar.lastError().text());
    }
    if (!appendChange(QStringLiteral("user"),userId,QStringLiteral("update"),errorMessage)) return fail(errorMessage ? *errorMessage : QStringLiteral("profile_update_failed"));
    if (!m_database.commit()) return fail(m_database.lastError().text());
    result = userProfile(userId,name,color,errorMessage);
    return !result.isEmpty();
}
