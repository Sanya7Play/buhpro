#include "DailyAnalyticsReporter.h"
#include "PersistentStoragePath.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>

DailyAnalyticsReporter::DailyAnalyticsReporter(const QString &databasePath,QObject *parent)
    :QObject(parent),m_database(databasePath.trimmed()) {
    const QFileInfo db(m_database);
    m_directory=qEnvironmentVariable("ANALYTICS_REPORT_DIR",db.absolutePath()+"/"+db.fileName()+"-reports");
#ifdef Q_OS_WIN
    const QString defaultPython="python";
#else
    const QString defaultPython="python3";
#endif
    m_python=qEnvironmentVariable("ANALYTICS_REPORT_PYTHON",defaultPython);
    m_script=qEnvironmentVariable("ANALYTICS_REPORT_SCRIPT",QCoreApplication::applicationDirPath()+"/analytics/analytics_pdf.py");
    m_enabled=qEnvironmentVariable("ANALYTICS_REPORT_ENABLED","1")!="0";
    QString pathError;
    if(!PersistentStoragePath::validate(m_database,&pathError)
        ||!PersistentStoragePath::validate(m_directory,&pathError)) {
        qWarning().noquote()<<pathError<<"; PDF reports disabled";m_enabled=false;
    }
    const QString time=qEnvironmentVariable("ANALYTICS_REPORT_TIME_UTC","03:10");
    m_timeUtc=QTime::fromString(time,"HH:mm");
    bool valid=false;
    const int seconds=qEnvironmentVariableIntValue("ANALYTICS_REPORT_TIMEOUT_SECONDS",&valid);
    if(valid&&seconds>=5&&seconds<=3600)m_timeoutMs=seconds*1000;
    else if(qEnvironmentVariableIsSet("ANALYTICS_REPORT_TIMEOUT_SECONDS")){
        qWarning()<<"Invalid ANALYTICS_REPORT_TIMEOUT_SECONDS: expected 5..3600; PDF reports disabled";m_enabled=false;
    }
    if(!m_timeUtc.isValid()||m_timeUtc.toString("HH:mm")!=time||m_directory.trimmed().isEmpty()||m_python.trimmed().isEmpty()){
        qWarning()<<"Invalid daily PDF report configuration; expected HH:mm UTC and non-empty paths; reports disabled";m_enabled=false;
    }
    m_timer.setInterval(60000);m_timeout.setSingleShot(true);
    connect(&m_timer,&QTimer::timeout,this,&DailyAnalyticsReporter::checkNow);
    connect(&m_timeout,&QTimer::timeout,this,[this]{m_timedOut=true;m_process.kill();});
    connect(&m_process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,&DailyAnalyticsReporter::finished);
    connect(&m_process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
        if(error==QProcess::FailedToStart){
            m_timeout.stop();qWarning()<<"Cannot start daily PDF worker:"<<m_process.errorString();emit jobFinished(false);
        }
    });
}
DailyAnalyticsReporter::~DailyAnalyticsReporter(){
    m_timer.stop();m_timeout.stop();m_process.disconnect(this);
    if(m_process.state()!=QProcess::NotRunning){m_process.kill();m_process.waitForFinished(3000);}
}
QDate DailyAnalyticsReporter::dueDate(const QDateTime &now,const QTime &timeUtc){
    const auto utc=now.toUTC();return utc.time()>=timeUtc?utc.date():utc.date().addDays(-1);
}
void DailyAnalyticsReporter::start(){
    if(m_started)return;m_started=true;
    if(!m_enabled){qInfo()<<"Daily cohort PDF reports are disabled";return;}
    qInfo()<<"Daily cohort PDF at"<<m_timeUtc.toString("HH:mm")<<"UTC; output:"<<m_directory;
    m_timer.start();QTimer::singleShot(0,this,&DailyAnalyticsReporter::checkNow);
}
void DailyAnalyticsReporter::checkNow(){
    if(!m_started||!m_enabled||m_process.state()!=QProcess::NotRunning)return;
    const QDate target=dueDate(QDateTime::currentDateTimeUtc(),m_timeUtc);
    if(m_completeThrough>=target)return;
    if(!QFileInfo::exists(m_script)){qWarning()<<"Daily PDF worker script not found:"<<m_script;return;}
    m_target=target;m_timedOut=false;
    m_process.setProgram(m_python);
    m_process.setArguments({m_script,"--db",m_database,"--output-dir",m_directory,"--through",target.toString(Qt::ISODate)});
    m_process.start();m_timeout.start(m_timeoutMs);
}
void DailyAnalyticsReporter::finished(int exitCode,QProcess::ExitStatus status){
    m_timeout.stop();
    const QByteArray output=m_process.readAllStandardOutput();
    const QByteArray errors=m_process.readAllStandardError().right(8192);
    const auto doc=QJsonDocument::fromJson(output);const auto result=doc.object();
    const auto outcome=result.value("status").toString();
    const bool ok=!m_timedOut&&status==QProcess::NormalExit&&exitCode==0&&doc.isObject()
        &&(outcome=="created"||outcome=="up_to_date"||outcome=="busy");
    if(ok){
        if(QDate::fromString(result.value("complete_through").toString(),Qt::ISODate)==m_target)m_completeThrough=m_target;
        if(outcome=="created")qInfo()<<"Daily cohort PDF generated; cutoff:"<<result.value("as_of").toString();
    }else qWarning()<<"Daily PDF generation failed; will retry in one minute. Timeout:"<<m_timedOut<<"Exit:"<<exitCode<<errors;
    emit jobFinished(ok);
}
