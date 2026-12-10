#pragma once

#include "assistant_host.h"
#include "attempt_log.h"
#include "bank_queue.h"
#include "exercise_bank.h"
#include "metadata_catalog.h"
#include "progress.h"
#include "repo_scanner.h"
#include "session_store.h"
#include "test_generator.h"

#include <QObject>
#include <QHash>
#include <QVariantList>
#include <QVariantMap>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QPointer>
#include <QProcess>
#include <QTimer>

namespace Reviewer {

class WebBridge : public QObject {
    Q_OBJECT

public:
    explicit WebBridge(QString repoRoot, QObject *parent = nullptr);
    ~WebBridge() override;

    Q_INVOKABLE QVariantMap bootstrap();
    Q_INVOKABLE QVariantMap generateTest(const QVariantMap &configMap);
    Q_INVOKABLE QVariantMap saveSession(const QVariantMap &payload);
    Q_INVOKABLE QVariantList loadHistory();
    Q_INVOKABLE void openUrl(const QString &url);

    Q_INVOKABLE QVariantMap ringStatus();
    Q_INVOKABLE QVariantMap ringStart(const QVariantMap &payload);
    Q_INVOKABLE QVariantMap ringHelp(const QVariantMap &payload);
    Q_INVOKABLE QVariantMap ringSave(const QVariantMap &payload);
    Q_INVOKABLE QVariantMap ringCheck(const QVariantMap &payload);
    Q_INVOKABLE QVariantMap ringClose(const QVariantMap &payload);
    Q_INVOKABLE QVariantMap ringDiscard(const QVariantMap &payload);
    Q_INVOKABLE QVariantMap assistantAsk(const QVariantMap &payload);
    Q_INVOKABLE QVariantMap assistantJob();
    Q_INVOKABLE QVariantMap assistantCancel(const QVariantMap &payload);

private:
    bool ensureCatalog(QString *errorMessage = nullptr);
    QVariantMap questionToMap(const Question &question) const;
    QVariantList questionLibraryToList(const QList<Question> &questions) const;
    QVariantMap testConfigToMap(const TestConfig &config) const;
    QVariantMap sessionToMap(const SessionRecord &record) const;
    QVariantList sessionsToList(const QList<SessionRecord> &sessions) const;
    TestConfig configFromMap(const QVariantMap &configMap, QString *errorMessage = nullptr) const;

    QVariantMap assistantPayload();
    QVariantMap progressPayload(const QList<SessionRecord> &sessions);
    QVariantMap queuePayload();
    QVariantMap libraryPayload();
    QVariantList anchorRowsFor(const QString &anchors, const QList<BankRow> &rows) const;
    QVariantMap attemptToMap(const RingAttempt &attempt) const;
    QVariantMap queueItemToMap(const QueueItem &item) const;
    RoadmapInfo roadmap();
    RingAttempt makeAttempt(const BankRow &row, const QString &mode);
    SessionRecord buildSessionRecord(const RingAttempt &attempt, const QString &outcome) const;
    ReviewLogEntry buildLogEntry(const RingAttempt &attempt, const QString &outcome);

    QString m_repoRoot;
    RepoScanner m_repoScanner;
    MetadataCatalog m_metadataCatalog;
    TestGenerator m_testGenerator;
    SessionStore m_sessionStore;
    QList<Question> m_questions;
    QList<Question> m_fullCatalog;
    bool m_catalogLoaded = false;
    TestConfig m_activeConfig;
    QList<Question> m_activeQuestions;
    QDateTime m_activeStartedAt;

    AssistantHost m_assistantHost;
    BankQueue m_bankQueue;
    ExerciseBank m_exerciseBank;
    QString m_exercisesError;
    AttemptLog m_attemptLog;
    QList<RingAttempt> m_attempts;
    QString m_runningAttemptId;
    bool m_attemptsLoaded = false;
    QString m_attemptsError;
    QStringList m_closedAttemptIds;
    RoadmapInfo m_roadmap;
    bool m_roadmapLoaded = false;
    QVariantMap m_job;
    QString m_jobAttemptId;
    QTemporaryDir m_judgeTemp;
    QPointer<QProcess> m_judgeProcess;
    QElapsedTimer m_attemptClock;
    QTimer m_judgeTimeout;
    QByteArray m_judgeStdout;
    QByteArray m_judgeStderr;
    qint64 m_activeRemainderMs = 0;
    void assistantFinished(const QString &jobId, const AssistantResult &result);
    QVariantMap startCoachJob(const QString &prompt, AssistantMode mode, const QString &purpose, const QString &attemptId = QString());
    QVariantMap publicExercise(const QVariantMap &exercise, bool reveal = false) const;
    QHash<QString, VariantUse> variantHistory(const QString &moduleId) const;
    RingAttempt *findAttempt(const QString &id);
    RingAttempt *runningAttempt();
    RingAttempt *focusedAttempt();
    bool settleClock();
    bool persistAttempts(QString *error = nullptr);
    void pauseRunningAttempts(QStringList *pausedIds = nullptr);
    bool startJudge(const QString &attemptId, const QString &answer, QString *error);
    bool jobRunning() const;
    void stopJudgeProcess();
    void publishJudgeFailure(const QVariantMap &feedback, const QString &error);
};

} // namespace Reviewer
