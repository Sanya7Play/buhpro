#include "AuthService.h"
#include "SubscriptionService.h"
#include "PersistentStoragePath.h"
#include "Jwt.h"
#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QSqlError>
#include <QUuid>
#include <QVariant>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {
constexpr int Iterations = 600000;
constexpr int SessionSeconds = 3600;
constexpr qint64 RememberSeconds = 30 * 24 * 3600;
QString tokenHash(const QString &token) { return QString::fromLatin1(QCryptographicHash::hash(token.toUtf8(),QCryptographicHash::Sha256).toHex()); }
void fail(ForumResponse &r,int status,const char *code,const QString &message) {
    r.statusCode=status;
    switch(status) {
    case 400:r.reasonPhrase="Bad Request";break;
    case 401:r.reasonPhrase="Unauthorized";break;
    case 403:r.reasonPhrase="Forbidden";break;
    case 404:r.reasonPhrase="Not Found";break;
    case 405:r.reasonPhrase="Method Not Allowed";break;
    case 409:r.reasonPhrase="Conflict";break;
    case 429:r.reasonPhrase="Too Many Requests";break;
    default:r.reasonPhrase="Service Unavailable";
    }
    r.body={{"code",code},{"error",message}};
}
QByteArray derive(const QString &password,const QByteArray &salt,int iterations) {
    QByteArray bytes=password.toUtf8(),result(32,0);
    const bool ok=PKCS5_PBKDF2_HMAC(bytes.constData(),int(bytes.size()),
       reinterpret_cast<const unsigned char*>(salt.constData()),int(salt.size()),
       iterations,EVP_sha256(),int(result.size()),reinterpret_cast<unsigned char*>(result.data()))==1;
    OPENSSL_cleanse(bytes.data(),size_t(bytes.size()));
    return ok?result:QByteArray();
}
}
AuthService::AuthService(const QString &path):m_path(path),m_connection("auth-"+QUuid::createUuid().toString(QUuid::WithoutBraces)){}
AuthService::~AuthService(){m_db.close();m_db=QSqlDatabase();QSqlDatabase::removeDatabase(m_connection);}
bool AuthService::initialize(QString *error) {
    if(!PersistentStoragePath::validate(m_path,error))return false;
    m_db=QSqlDatabase::addDatabase("QSQLITE",m_connection);m_db.setDatabaseName(m_path);
    m_db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
    if(!m_db.open()){if(error)*error=m_db.lastError().text();return false;}
    QSqlQuery q(m_db);q.exec("PRAGMA foreign_keys=ON");
    m_ready=q.exec("CREATE TABLE IF NOT EXISTS auth_accounts ("
        "user_id TEXT PRIMARY KEY REFERENCES forum_users(id) ON DELETE CASCADE,"
        "email TEXT NOT NULL UNIQUE, salt BLOB NOT NULL, password_hash BLOB NOT NULL,"
        "iterations INTEGER NOT NULL, created_at TEXT NOT NULL)");
    if(m_ready) m_ready=q.exec("CREATE TABLE IF NOT EXISTS auth_sessions ("
        "jti TEXT PRIMARY KEY, user_id TEXT NOT NULL REFERENCES auth_accounts(user_id) ON DELETE CASCADE, expires_at INTEGER NOT NULL)");
    if(m_ready) m_ready=q.exec("CREATE TABLE IF NOT EXISTS auth_refresh (hash TEXT PRIMARY KEY,user_id TEXT NOT NULL REFERENCES auth_accounts(user_id) ON DELETE CASCADE,expires_at INTEGER NOT NULL)");
    if(m_ready) m_ready=q.exec("CREATE TABLE IF NOT EXISTS auth_session_refresh (jti TEXT PRIMARY KEY REFERENCES auth_sessions(jti) ON DELETE CASCADE,refresh_hash TEXT NOT NULL REFERENCES auth_refresh(hash) ON DELETE CASCADE)");
    if(m_ready) m_ready=q.exec("CREATE TABLE IF NOT EXISTS support_requests (id TEXT PRIMARY KEY,user_id TEXT NOT NULL REFERENCES auth_accounts(user_id) ON DELETE CASCADE,client_id TEXT NOT NULL,subject TEXT NOT NULL,message TEXT NOT NULL,created_at TEXT NOT NULL,UNIQUE(user_id,client_id))");
    if(m_ready) m_ready=q.exec("CREATE INDEX IF NOT EXISTS support_user_date ON support_requests(user_id,created_at DESC,id DESC)");
    if(!m_ready && error)*error=q.lastError().text();
    if(m_ready)m_ready=AnalyticsService::initialize(m_db,error);
    if(m_ready)m_ready=SubscriptionService::initialize(m_db,error);
    return m_ready;
}
bool AuthService::requireSubscription(const QJsonObject &payload, ForumResponse &res) {
    QJsonObject subscription;
    if (!m_ready || !SubscriptionService::read(m_db,payload.value("sub").toString(),subscription)) {
        fail(res,503,"subscription_unavailable",QStringLiteral("Не удалось проверить подписку. Повторите попытку."));
        return false;
    }
    if (!subscription.value("active").toBool()) {
        fail(res,403,"subscription_required",QStringLiteral("Для доступа нужна действующая подписка."));
        res.body.insert("subscription",subscription);
        return false;
    }
    return true;
}
void AuthService::handleSubscription(const ForumRequest &req, ForumResponse &res) {
    res.headers.append(QPair<QByteArray,QByteArray>{"Cache-Control","no-store"});
	if (req.path == "/api/subscription/v1/payment-grant") {
		if (req.method != "POST") {
			fail(res,405,"method_not_allowed",QStringLiteral("Ожидается POST")); return;
		}
		const QByteArray expected = qEnvironmentVariable("BUHPRO_BILLING_SECRET").toUtf8();
		const QByteArray supplied = req.headers.value("x-billing-secret").toUtf8();
		unsigned char difference = expected.size() == supplied.size() ? 0 : 1;
		const int compareLength = qMax(expected.size(), supplied.size());
		for (int i = 0; i < compareLength; ++i) {
			const unsigned char a = i < expected.size() ? static_cast<unsigned char>(expected.at(i)) : 0;
			const unsigned char b = i < supplied.size() ? static_cast<unsigned char>(supplied.at(i)) : 0;
			difference |= static_cast<unsigned char>(a ^ b);
		}
		if (expected.size() < 32 || difference != 0) {
			fail(res,401,"unauthorized",QStringLiteral("Недействительная подпись сервиса оплаты")); return;
		}
		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(req.body, &parseError);
		const QJsonObject body = document.object();
		const QString paymentId = body.value("paymentId").toString();
		const QString userId = body.value("userId").toString();
		const qint64 amountKopecks = body.value("amountKopecks").toVariant().toLongLong();
		if (parseError.error != QJsonParseError::NoError || !document.isObject()
			|| body.size() != 3 || paymentId.isEmpty() || userId.isEmpty()) {
			fail(res,400,"invalid_input",QStringLiteral("Некорректные данные платежа")); return;
		}
		QString error;
		if (!SubscriptionService::applyPayment(m_db,paymentId,userId,amountKopecks,&error)) {
			fail(res,409,"payment_not_applied",QStringLiteral("Не удалось применить платеж")); return;
		}
		res.body={{"ok",true}};
		return;
	}
    if(req.path!="/api/subscription/v1/me") {
        fail(res,404,"not_found",QStringLiteral("Маршрут не найден"));return;
    }
    if(req.method!="GET") {
        fail(res,405,"method_not_allowed",QStringLiteral("Ожидается GET"));
        res.headers.append(QPair<QByteArray,QByteArray>{"Allow","GET"});return;
    }
    if(req.authPayload.value("iss").toString()!="native-auth"||!isSessionActive(req.authPayload)) {
        fail(res,401,"unauthorized",QStringLiteral("Войдите в приложение"));return;
    }
    QJsonObject subscription;
    if(!m_ready||!SubscriptionService::read(m_db,req.authPayload.value("sub").toString(),subscription)) {
        fail(res,503,"subscription_unavailable",QStringLiteral("Не удалось проверить подписку."));return;
    }
    res.body={{"subscription",subscription}};
}
bool AuthService::isSessionActive(const QJsonObject &payload) {
    if(!m_ready)return false;
    QSqlQuery q(m_db);q.prepare("SELECT 1 FROM auth_sessions WHERE jti=? AND user_id=? AND expires_at>?");
    q.addBindValue(payload.value("jti").toString());q.addBindValue(payload.value("sub").toString());
    q.addBindValue(QDateTime::currentSecsSinceEpoch());return q.exec()&&q.next();
}
void AuthService::handle(const ForumRequest &req,const QString &peerIp,ForumResponse &res) {
    res.headers.append(QPair<QByteArray,QByteArray>{"Cache-Control","no-store"});
    res.headers.append(QPair<QByteArray,QByteArray>{"Pragma","no-cache"});
    if(!m_ready){fail(res,503,"auth_unavailable",QStringLiteral("Сервис входа недоступен"));return;}
    if(req.method!="POST") {fail(res,405,"method_not_allowed",QStringLiteral("Ожидается POST"));res.headers.append(QPair<QByteArray,QByteArray>{"Allow","POST"});return;}
    const bool login=req.path=="/api/auth/v1/login",reg=req.path=="/api/auth/v1/register";
    if(req.path=="/api/auth/v1/logout") {
        const QString header=req.headers.value("authorization");QJsonObject payload;
        if(!header.startsWith("Bearer ")||!JwtManager::verifyToken(header.mid(7),payload)
           ||payload.value("iss").toString()!="native-auth"||!isSessionActive(payload)) {
            fail(res,401,"unauthorized",QStringLiteral("Сессия завершена"));return;
        }
        if(!m_db.transaction()){fail(res,503,"auth_unavailable",QStringLiteral("Не удалось завершить сессию"));return;}
        QSqlQuery device(m_db);device.prepare("SELECT refresh_hash FROM auth_session_refresh WHERE jti=?");device.addBindValue(payload.value("jti").toString());
        bool ok=device.exec();QString hash;if(ok&&device.next())hash=device.value(0).toString();device.finish();
        QSqlQuery revoke(m_db);revoke.prepare("DELETE FROM auth_sessions WHERE jti=? OR jti IN (SELECT jti FROM auth_session_refresh WHERE refresh_hash=?)");
        revoke.addBindValue(payload.value("jti").toString());revoke.addBindValue(hash);ok=ok&&revoke.exec();
        QSqlQuery forget(m_db);forget.prepare("DELETE FROM auth_refresh WHERE hash=?");forget.addBindValue(hash);ok=ok&&forget.exec();
        if(!ok||!m_db.commit()){m_db.rollback();fail(res,503,"auth_unavailable",QStringLiteral("Не удалось завершить сессию"));return;}
        res.body={{"ok",true}};return;
    }
    if(req.path=="/api/auth/v1/refresh") {
        if(!m_refreshLimiter.allow(peerIp)){fail(res,429,"rate_limited",QStringLiteral("Повторите попытку через минуту"));return;}
        const auto body=QJsonDocument::fromJson(req.body).object();
        const QString refresh=body.value("refreshToken").toString();
        if(req.body.size()>1024||body.size()!=1||!QRegularExpression("^[A-Za-z0-9_-]{43}$").match(refresh).hasMatch()) {fail(res,401,"invalid_session",QStringLiteral("Войдите снова"));return;}
        QSqlQuery q(m_db);q.prepare("SELECT a.user_id,u.display_name,a.email FROM auth_refresh r JOIN auth_accounts a ON a.user_id=r.user_id JOIN forum_users u ON u.id=a.user_id WHERE r.hash=? AND r.expires_at>?");
        q.addBindValue(tokenHash(refresh));q.addBindValue(QDateTime::currentSecsSinceEpoch());
        if(!q.exec()){fail(res,503,"auth_unavailable",QStringLiteral("Сервис входа недоступен"));return;}
        if(!q.next()){fail(res,401,"invalid_session",QStringLiteral("Сохранённая сессия завершена. Войдите снова."));return;}
        const QString id=q.value(0).toString(),name=q.value(1).toString(),email=q.value(2).toString();q.finish();
        issueSession(id,name,email,refresh,res);return;
    }
    if(!login&&!reg){fail(res,404,"not_found",QStringLiteral("Маршрут не найден"));return;}
    if(!m_ipLimiter.allow(peerIp)||!m_globalLimiter.allow("all")) {
        fail(res,429,"rate_limited",QStringLiteral("Слишком много попыток. Подождите минуту."));res.headers.append(QPair<QByteArray,QByteArray>{"Retry-After","60"});return;
    }
    if(reg&&qEnvironmentVariable("AUTH_ALLOW_REGISTRATION","1")!="1") {
        fail(res,403,"registration_disabled",QStringLiteral("Регистрация отключена. Обратитесь к администратору."));return;
    }
    if(req.body.size()>8192){fail(res,400,"invalid_input",QStringLiteral("Слишком большой запрос"));return;}
    QJsonParseError parse;const auto doc=QJsonDocument::fromJson(req.body,&parse);
    const QJsonObject body=doc.object();
    QStringList allowed={"email","password"};if(reg)allowed<<"displayName";
    bool fieldsOk=parse.error==QJsonParseError::NoError&&doc.isObject();
    for(auto it=body.begin();it!=body.end();++it)fieldsOk &= allowed.contains(it.key())&&it.value().isString();
    const QString email=body.value("email").toString().trimmed().toLower();
    const QString password=body.value("password").toString(); // Never trim passwords.
    const QString name=body.value("displayName").toString().trimmed();
    static const QRegularExpression mail(QStringLiteral("^[A-Za-z0-9.!#$%&'*+/=?^_`{|}~-]+@[A-Za-z0-9](?:[A-Za-z0-9.-]*[A-Za-z0-9])?\\.[A-Za-z]{2,63}$"));
    if(!fieldsOk||email.size()>254||!mail.match(email).hasMatch()||password.isEmpty()||password.size()>128
        ||(reg&&(password.size()<12||name.size()<2||name.size()>80||name.contains(QRegularExpression("[\\x00-\\x1F]"))))) {
        fail(res,400,"invalid_input",QStringLiteral("Проверьте email и пароль. Для регистрации: имя 2–80 символов, пароль 12–128 символов."));return;
    }
    QString id,displayName;
    if(reg) {
        QByteArray salt(16,0);if(RAND_bytes(reinterpret_cast<unsigned char*>(salt.data()),int(salt.size()))!=1){fail(res,503,"auth_unavailable",QStringLiteral("Не удалось создать учётную запись"));return;}
        const QByteArray hash=derive(password,salt,Iterations);
        if(hash.isEmpty()||!m_db.transaction()){fail(res,503,"auth_unavailable",QStringLiteral("Не удалось создать учётную запись"));return;}
        QSqlQuery exists(m_db);exists.prepare("SELECT 1 FROM auth_accounts WHERE email=?");exists.addBindValue(email);
        if(!exists.exec()){m_db.rollback();fail(res,503,"auth_unavailable",QStringLiteral("Сервис входа недоступен"));return;}
        if(exists.next()){m_db.rollback();fail(res,409,"account_exists",QStringLiteral("Не удалось зарегистрировать этот email. Попробуйте войти или обратитесь в поддержку."));return;}
        id=QUuid::createUuid().toString(QUuid::WithoutBraces);displayName=name;
        const QString now=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        QSqlQuery user(m_db);user.prepare("INSERT INTO forum_users(id,display_name,avatar_color,created_at,updated_at,profile_email) VALUES(?,?,?,?,?,?)");
        for(const QString &v:{id,name,QString("#7254BF"),now,now,email})user.addBindValue(v);
        QSqlQuery account(m_db);account.prepare("INSERT INTO auth_accounts(user_id,email,salt,password_hash,iterations,created_at) VALUES(?,?,?,?,?,?)");
        account.addBindValue(id);account.addBindValue(email);account.addBindValue(salt);account.addBindValue(hash);account.addBindValue(Iterations);account.addBindValue(now);
        if(!user.exec()||!account.exec()||!SubscriptionService::startTrial(m_db,id)||!m_db.commit()) {m_db.rollback();fail(res,503,"auth_unavailable",QStringLiteral("Не удалось создать учётную запись. Повторите попытку."));return;}
        // Registration starts a trial; a separate login issues the session.
        res.statusCode=201;res.reasonPhrase="Created";res.body={{"registered",true}};return;
    }
    QSqlQuery q(m_db);q.prepare("SELECT a.user_id,u.display_name,a.salt,a.password_hash,a.iterations FROM auth_accounts a JOIN forum_users u ON u.id=a.user_id WHERE a.email=?");q.addBindValue(email);
    if(!q.exec()){fail(res,503,"auth_unavailable",QStringLiteral("Сервис входа недоступен"));return;}
    const bool found=q.next();
    const QByteArray salt=found?q.value(2).toByteArray():QByteArray(16,'x');
    const QByteArray expected=found?q.value(3).toByteArray():QByteArray(32,0);
    const int rounds=found?q.value(4).toInt():Iterations;
    if(rounds<Iterations||rounds>2000000||salt.size()!=16||expected.size()!=32){fail(res,503,"auth_unavailable",QStringLiteral("Сервис входа недоступен"));return;}
    QByteArray actual=derive(password,salt,rounds);
    const bool equal=actual.size()==32 && CRYPTO_memcmp(actual.constData(),expected.constData(),32)==0;
    OPENSSL_cleanse(actual.data(),size_t(actual.size()));
    if(!found||!equal){fail(res,401,"invalid_credentials",QStringLiteral("Неверный email или пароль"));return;}
    id=q.value(0).toString();displayName=q.value(1).toString();
    issueSession(id,displayName,email,{},res);
}
void AuthService::issueSession(const QString &id,const QString &displayName,const QString &email,QString refresh,ForumResponse &res) {
    const bool existing=!refresh.isEmpty();
    if(!existing){QByteArray bytes(32,0);if(RAND_bytes(reinterpret_cast<unsigned char*>(bytes.data()),32)!=1){fail(res,503,"auth_unavailable",QStringLiteral("Не удалось создать сессию"));return;}refresh=QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));}
    QJsonObject claims{{"iss","native-auth"},{"sub",id},{"name",displayName},{"scope","documents:read forum:read forum:write"}};
    const QString token=JwtManager::createToken(claims,SessionSeconds);QJsonObject issued;
    if(token.isEmpty()||!JwtManager::verifyToken(token,issued)||!m_db.transaction()){fail(res,503,"auth_unavailable",QStringLiteral("Не удалось создать сессию"));return;}
    const qint64 now=QDateTime::currentSecsSinceEpoch();const QString hash=tokenHash(refresh);
    QSqlQuery cleanup(m_db);cleanup.prepare("DELETE FROM auth_sessions WHERE expires_at<=?");cleanup.addBindValue(now);bool ok=cleanup.exec();
    cleanup.prepare("DELETE FROM auth_refresh WHERE expires_at<=?");cleanup.addBindValue(now);ok=ok&&cleanup.exec();
    QSqlQuery device(m_db);
    if(existing){device.prepare("UPDATE auth_refresh SET expires_at=? WHERE hash=? AND user_id=? AND expires_at>?");device.addBindValue(now+RememberSeconds);device.addBindValue(hash);device.addBindValue(id);device.addBindValue(now);}
    else {device.prepare("INSERT INTO auth_refresh(hash,user_id,expires_at) VALUES(?,?,?)");device.addBindValue(hash);device.addBindValue(id);device.addBindValue(now+RememberSeconds);}
    ok=ok&&device.exec()&&device.numRowsAffected()==1;
    QSqlQuery session(m_db);session.prepare("INSERT INTO auth_sessions(jti,user_id,expires_at) VALUES(?,?,?)");
    session.addBindValue(issued.value("jti").toString());session.addBindValue(id);session.addBindValue(issued.value("exp").toVariant().toLongLong());ok=ok&&session.exec();
    QSqlQuery map(m_db);map.prepare("INSERT INTO auth_session_refresh(jti,refresh_hash) VALUES(?,?)");map.addBindValue(issued.value("jti").toString());map.addBindValue(hash);ok=ok&&map.exec();
    if(!ok||!m_db.commit()){m_db.rollback();fail(res,503,"auth_unavailable",QStringLiteral("Не удалось сохранить сессию"));return;}
    res.body={{"accessToken",token},{"refreshToken",refresh},{"tokenType","Bearer"},{"expiresIn",SessionSeconds},
              {"user",QJsonObject{{"id",id},{"displayName",displayName},{"email",email}}}};
}
void AuthService::handleSupport(const ForumRequest &req,ForumResponse &res) {
    const QString user=req.authPayload.value("sub").toString();
    if(!m_ready){fail(res,503,"support_unavailable",QStringLiteral("Поддержка временно недоступна"));return;}
    if(req.authPayload.value("iss").toString()!="native-auth"||!isSessionActive(req.authPayload)){fail(res,401,"unauthorized",QStringLiteral("Войдите в приложение"));return;}
    if(req.path!="/api/support/v1/requests"){fail(res,404,"not_found",QStringLiteral("Маршрут не найден"));return;}
    auto item=[](const QSqlQuery &q){return QJsonObject{{"id",q.value(0).toString()},{"subject",q.value(1).toString()},{"message",q.value(2).toString()},{"createdAt",q.value(3).toString()}};};
    if(req.method=="GET") {
        QUrlQuery params(QUrl::fromEncoded(req.target.toUtf8()));bool valid=true;int offset=0;
        if(params.hasQueryItem("offset"))offset=params.queryItemValue("offset").toInt(&valid);
        if(!valid||offset<0||offset>1000000){fail(res,400,"invalid_input",QStringLiteral("Некорректная страница"));return;}
        QSqlQuery q(m_db);q.prepare("SELECT id,subject,message,created_at FROM support_requests WHERE user_id=? ORDER BY created_at DESC,id DESC LIMIT 31 OFFSET ?");q.addBindValue(user);q.addBindValue(offset);
        if(!q.exec()){fail(res,503,"support_unavailable",QStringLiteral("Не удалось загрузить обращения"));return;}
        QJsonArray items;bool more=false;while(q.next()){if(items.size()==30){more=true;break;}items.append(item(q));}
        res.body={{"items",items},{"hasMore",more}};return;
    }
    if(req.method!="POST"){fail(res,405,"method_not_allowed",QStringLiteral("Ожидается GET или POST"));return;}
    const auto body=QJsonDocument::fromJson(req.body).object();
    const QString clientId=body.value("clientRequestId").toString(),subject=body.value("subject").toString().trimmed(),message=body.value("message").toString().trimmed();
    if(req.body.size()>32768||body.size()!=3||QUuid(clientId).isNull()||subject.size()<3||subject.size()>120||message.size()<10||message.size()>5000||subject.contains(QRegularExpression("[\\x00-\\x1F]"))||message.contains(QChar(0))){fail(res,400,"invalid_input",QStringLiteral("Тема: 3–120 символов. Описание: 10–5000 символов."));return;}
    QSqlQuery previous(m_db);previous.prepare("SELECT id,subject,message,created_at FROM support_requests WHERE user_id=? AND client_id=?");previous.addBindValue(user);previous.addBindValue(clientId);
    if(!previous.exec()){fail(res,503,"support_unavailable",QStringLiteral("Не удалось проверить обращение"));return;}
    if(previous.next()) {if(previous.value(1).toString()!=subject||previous.value(2).toString()!=message){fail(res,409,"request_conflict",QStringLiteral("Измените обращение и отправьте снова"));return;}res.body={{"request",item(previous)}};return;}
    if(!m_supportLimiter.allow(user)){fail(res,429,"rate_limited",QStringLiteral("Слишком много обращений. Подождите минуту."));return;}
    const QString id=QUuid::createUuid().toString(QUuid::WithoutBraces),date=QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    QSqlQuery insert(m_db);insert.prepare("INSERT INTO support_requests(id,user_id,client_id,subject,message,created_at) VALUES(?,?,?,?,?,?)");for(const auto &v:{id,user,clientId,subject,message,date})insert.addBindValue(v);
    if(!insert.exec()){fail(res,503,"support_unavailable",QStringLiteral("Не удалось отправить обращение. Повторите попытку."));return;}
    res.statusCode=201;res.reasonPhrase="Created";res.body={{"request",QJsonObject{{"id",id},{"subject",subject},{"message",message},{"createdAt",date}}}};
}

void AuthService::handleAnalytics(const ForumRequest &req,ForumResponse &res) {
    if(!m_ready){fail(res,503,"analytics_unavailable","analytics unavailable");return;}
    if(req.authPayload.value("iss").toString()!="native-auth"||!isSessionActive(req.authPayload)){
        fail(res,401,"unauthorized","active native-auth session required");return;
    }
    m_analytics.collect(m_db,req,res);
}
