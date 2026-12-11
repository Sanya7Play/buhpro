#include "AnalyticsService.h"
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>
#include <cmath>

namespace {
void fail(ForumResponse &res, int status, const char *reason, const char *code) {
    res.statusCode=status; res.reasonPhrase=reason; res.body={{"code",code},{"error",code}};
}
bool uuid(const QString &s) {
    return !QUuid(s).isNull() && QUuid(s).toString(QUuid::WithoutBraces)==s;
}
}

bool AnalyticsService::initialize(QSqlDatabase db, QString *error) {
    if (!db.transaction()) { if(error)*error=db.lastError().text(); return false; }
    const QStringList statements={
        "CREATE TABLE IF NOT EXISTS analytics_meta(key TEXT PRIMARY KEY,value TEXT NOT NULL)",
        "INSERT OR IGNORE INTO analytics_meta VALUES('schema_version','1')",
        "INSERT OR IGNORE INTO analytics_meta VALUES('collection_started_at',strftime('%s','now'))",
        "CREATE TABLE IF NOT EXISTS analytics_events("
        "user_id TEXT NOT NULL REFERENCES auth_accounts(user_id) ON DELETE CASCADE,"
        "event_id TEXT NOT NULL,event_name TEXT NOT NULL,occurred_at INTEGER NOT NULL,"
        "received_at INTEGER NOT NULL,source TEXT NOT NULL CHECK(source IN ('client','server')),"
        "client_version TEXT NOT NULL DEFAULT '',session_id TEXT NOT NULL DEFAULT '',screen TEXT NOT NULL DEFAULT '',"
        "PRIMARY KEY(user_id,event_id))",
        "CREATE INDEX IF NOT EXISTS analytics_event_time ON analytics_events(occurred_at,user_id,event_name)",
        "CREATE INDEX IF NOT EXISTS analytics_user_time ON analytics_events(user_id,occurred_at)",
        // Triggers commit with the business operation, including rollback and idempotent retries.
        "CREATE TRIGGER IF NOT EXISTS analytics_registration AFTER INSERT ON auth_accounts BEGIN "
        "INSERT INTO analytics_events(user_id,event_id,event_name,occurred_at,received_at,source) "
        "VALUES(NEW.user_id,'registration','account_registered',strftime('%s','now'),strftime('%s','now'),'server'); END",
        "CREATE TRIGGER IF NOT EXISTS analytics_support AFTER INSERT ON support_requests BEGIN "
        "INSERT INTO analytics_events(user_id,event_id,event_name,occurred_at,received_at,source) "
        "VALUES(NEW.user_id,'support:'||NEW.id,'support_submitted',strftime('%s','now'),strftime('%s','now'),'server'); END",
        "CREATE TRIGGER IF NOT EXISTS analytics_topic AFTER INSERT ON forum_topics "
        "WHEN EXISTS(SELECT 1 FROM auth_accounts WHERE user_id=NEW.author_id) BEGIN "
        "INSERT INTO analytics_events(user_id,event_id,event_name,occurred_at,received_at,source) "
        "VALUES(NEW.author_id,'topic:'||NEW.id,'forum_topic_created',strftime('%s','now'),strftime('%s','now'),'server'); END",
        "CREATE TRIGGER IF NOT EXISTS analytics_reply AFTER INSERT ON forum_posts "
        "WHEN NEW.position>0 AND EXISTS(SELECT 1 FROM auth_accounts WHERE user_id=NEW.author_id) BEGIN "
        "INSERT INTO analytics_events(user_id,event_id,event_name,occurred_at,received_at,source) "
        "VALUES(NEW.author_id,'reply:'||NEW.id,'forum_reply_created',strftime('%s','now'),strftime('%s','now'),'server'); END"
    };
    QSqlQuery q(db);
    for(const auto &sql:statements) if(!q.exec(sql)) {
        if(error)*error=q.lastError().text(); db.rollback(); return false;
    }
    if(!q.exec("SELECT value FROM analytics_meta WHERE key='schema_version'")||!q.next()||q.value(0).toString()!="1"){
        if(error)*error="Unsupported analytics schema version";db.rollback();return false;
    }
    q.finish();
    if(!db.commit()){if(error)*error=db.lastError().text();db.rollback();return false;}
    return true;
}

void AnalyticsService::collect(QSqlDatabase db,const ForumRequest &req,ForumResponse &res) {
    res.headers.append(QPair<QByteArray,QByteArray>{"Cache-Control","no-store"});
    if(req.path!="/api/analytics/v1/events"){fail(res,404,"Not Found","not_found");return;}
    if(req.method!="POST"){fail(res,405,"Method Not Allowed","method_not_allowed");res.headers.append(QPair<QByteArray,QByteArray>{"Allow","POST"});return;}
    const auto doc=QJsonDocument::fromJson(req.body);const auto body=doc.object();
    const auto events=body.value("events").toArray();
    if(req.body.size()>65536||!doc.isObject()||body.size()!=1||events.isEmpty()||events.size()>50){fail(res,400,"Bad Request","invalid_batch");return;}
    const qint64 now=QDateTime::currentSecsSinceEpoch();
    const QStringList names={"app_opened","app_active","screen_viewed","document_opened"};
    const QStringList screens={"documents","forum","profile","settings"};
    static const QRegularExpression version("^[A-Za-z0-9][A-Za-z0-9._+-]{0,39}$");
    // Validate the whole batch before writing anything. Arbitrary properties/PII are rejected.
    for(const auto &value:events){
        const auto e=value.toObject();const double at=e.value("occurredAt").toDouble(-1);
        if(!value.isObject()||e.size()!=6||!uuid(e.value("eventId").toString())||!uuid(e.value("sessionId").toString())
           ||!names.contains(e.value("name").toString())||!screens.contains(e.value("screen").toString())
           ||(e.value("name").toString()=="document_opened"&&e.value("screen").toString()!="documents")
           ||!version.match(e.value("clientVersion").toString()).hasMatch()
           ||!e.value("occurredAt").isDouble()||!std::isfinite(at)||std::floor(at)!=at||at<now-7*86400||at>now+300){
            fail(res,400,"Bad Request","invalid_event");return;
        }
    }
    const QString user=req.authPayload.value("sub").toString();
    if(!m_limiter.allow(user)){fail(res,429,"Too Many Requests","rate_limited");res.headers.append(QPair<QByteArray,QByteArray>{"Retry-After","60"});return;}
    if(!db.transaction()){fail(res,503,"Service Unavailable","analytics_unavailable");return;}
    int inserted=0;
    for(const auto &value:events){
        const auto e=value.toObject();
        QSqlQuery previous(db);previous.prepare("SELECT event_name,occurred_at,client_version,session_id,screen,source FROM analytics_events WHERE user_id=? AND event_id=?");
        previous.addBindValue(user);previous.addBindValue(e.value("eventId").toString());
        if(!previous.exec()){db.rollback();fail(res,503,"Service Unavailable","analytics_unavailable");return;}
        if(previous.next()){
            const bool same=previous.value(0).toString()==e.value("name").toString()
                &&previous.value(1).toLongLong()==qint64(e.value("occurredAt").toDouble())
                &&previous.value(2).toString()==e.value("clientVersion").toString()
                &&previous.value(3).toString()==e.value("sessionId").toString()
                &&previous.value(4).toString()==e.value("screen").toString()&&previous.value(5).toString()=="client";
            if(!same){db.rollback();fail(res,409,"Conflict","event_conflict");return;}
            continue;
        }
        previous.finish();
        QSqlQuery q(db);q.prepare("INSERT INTO analytics_events(user_id,event_id,event_name,occurred_at,received_at,source,client_version,session_id,screen) VALUES(?,?,?,?,?,'client',?,?,?)");
        q.addBindValue(user);q.addBindValue(e.value("eventId").toString());q.addBindValue(e.value("name").toString());
        q.addBindValue(qint64(e.value("occurredAt").toDouble()));q.addBindValue(now);
        q.addBindValue(e.value("clientVersion").toString());q.addBindValue(e.value("sessionId").toString());q.addBindValue(e.value("screen").toString());
        if(!q.exec()){db.rollback();fail(res,503,"Service Unavailable","analytics_unavailable");return;}
        ++inserted;
    }
    if(!db.commit()){db.rollback();fail(res,503,"Service Unavailable","analytics_unavailable");return;}
    res.body={{"accepted",events.size()},{"inserted",inserted},{"duplicates",events.size()-inserted}};
}
