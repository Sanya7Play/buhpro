#pragma once
#include <QObject>
#include <QDateTime>
#include <QProcess>
#include <QTimer>

// A separate worker process keeps PDF layout and SQLite reads off the HTTPS event loop.
class DailyAnalyticsReporter : public QObject {
    Q_OBJECT
public:
    explicit DailyAnalyticsReporter(const QString &databasePath,QObject *parent=nullptr);
    ~DailyAnalyticsReporter() override;
    void start();
    void checkNow();
    static QDate dueDate(const QDateTime &now,const QTime &timeUtc);
signals:
    void jobFinished(bool success);
private:
    void finished(int exitCode,QProcess::ExitStatus status);
    QString m_database,m_directory,m_python,m_script;
    QTime m_timeUtc;
    QDate m_completeThrough,m_target;
    QProcess m_process;
    QTimer m_timer,m_timeout;
    int m_timeoutMs=180000;
    bool m_enabled=true,m_started=false,m_timedOut=false;
};
