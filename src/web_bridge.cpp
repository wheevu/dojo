#include "web_bridge.h"

#include "app_paths.h"

#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QDebug>
#include <QHash>
#include <QSet>
#include <QUrl>
#include <QUuid>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QElapsedTimer>
#include <QProcess>
#include <QRegularExpression>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <signal.h>
#include <unistd.h>

#include <algorithm>

namespace Reviewer {

namespace {

QStringList toStringList(const QVariantList &values)
{
    QStringList result;
    result.reserve(values.size());
    for (const QVariant &value : values) {
        result << value.toString();
    }
    return result;
}

QVariantList categoryStats(const QList<Question> &questions)
{
    QHash<QString, int> counts;
    for (const Question &question : questions) {
        counts[question.category] += 1;
    }

    QStringList names = counts.keys();
    std::sort(names.begin(), names.end());

    QVariantList stats;
    for (const QString &name : names) {
        QVariantMap item;
        item["name"] = name;
        item["count"] = counts.value(name);
        stats.append(item);
    }
    return stats;
}

QVariantMap difficultyStats(const QList<Question> &questions)
{
    QVariantMap stats;
    stats["Easy"] = 0;
    stats["Medium"] = 0;
    stats["Hard"] = 0;
    stats["Unknown"] = 0;

    for (const Question &question : questions) {
        stats[question.difficulty] = stats.value(question.difficulty).toInt() + 1;
    }

    return stats;
}

// Judge case reason -> the failure kind the browser switches on. A reason this
// build does not know stays unclassified rather than being invented.
QString failureKindForCase(const QString &reason, const QString &status)
{
    if (reason == QLatin1String("mismatch")) return QStringLiteral("wrong-output");
    if (reason == QLatin1String("runtime")) return QStringLiteral("runtime");
    if (reason == QLatin1String("sanitizer")) return QStringLiteral("sanitizer");
    if (reason == QLatin1String("output-limit")) return QStringLiteral("output-limit");
    if (reason == QLatin1String("timeout")) return QStringLiteral("timeout");
    if (reason == QLatin1String("spawn")) return QStringLiteral("infra");
    if (status == QLatin1String("timeout")) return QStringLiteral("timeout");
    return QString();
}

} // namespace

WebBridge::WebBridge(QString repoRoot, QObject *parent)
    : QObject(parent)
    , m_repoRoot(std::move(repoRoot))
    , m_sessionStore(AppPaths::sessionsRoot(m_repoRoot))
    , m_assistantHost(m_repoRoot)
    , m_bankQueue(m_repoRoot)
    , m_exerciseBank(m_repoRoot)
    , m_attemptLog(m_repoRoot)
{
    QString exerciseError;
    if (!m_exerciseBank.load(&exerciseError)) {
        m_exercisesError = exerciseError;
    }
    connect(&m_assistantHost, &AssistantHost::finished, this, &WebBridge::assistantFinished);
    auto *checkpoint = new QTimer(this);
    checkpoint->setInterval(1000);
    connect(checkpoint, &QTimer::timeout, this, [this] {
        if (!runningAttempt()) return;
        settleClock();
        QString error;
        if (!persistAttempts(&error)) qWarning().noquote() << "Could not checkpoint practice time:" << error;
    });
    checkpoint->start();
    m_judgeTimeout.setSingleShot(true);
    connect(&m_judgeTimeout,&QTimer::timeout,this,[this]{
        if(!m_judgeProcess)return;
        stopJudgeProcess();
        if(m_job.value("state")=="running"){
            QVariantMap fb{{"kind","error"},{"summary","Judge timed out."},{"details","The judge exceeded its time limit."},
                {"verified",false},{"outcome","fail"},{"failureKind","infra"}};
            publishJudgeFailure(fb,"Judge timed out.");
        }
    });
    // Attempts that were still open when the app exited come back paused, so
    // GET /api/ring/status can report them after a restart.
    QString restoreError;
    if (m_attemptLog.loadAttempts(&m_attempts, &restoreError)) {
        m_attemptsLoaded = true;
        for (RingAttempt &attempt : m_attempts) {
            attempt.paused = true;
            if (!attempt.updatedAt.isValid()) attempt.updatedAt = attempt.startedAt;
        }
    } else {
        m_attemptsError = restoreError;
    }
}

WebBridge::~WebBridge()
{
    if (runningAttempt()) {
        settleClock();
    }
    bool anyOpen = false;
    for (RingAttempt &attempt : m_attempts) {
        if (attempt.closedOutcome.isEmpty()) {
            attempt.paused = true;
            anyOpen = true;
        }
    }
    if (anyOpen && m_attemptsLoaded && m_attemptsError.isEmpty()) {
        QString error;
        if (!persistAttempts(&error)) qWarning().noquote() << "Could not save practice on exit:" << error;
    }
    m_judgeTimeout.stop();
    if(m_judgeProcess && m_judgeProcess->state()!=QProcess::NotRunning){
        m_judgeProcess->terminate();
        // Shutdown only: let the judge's SIGTERM handler kill its separately
        // grouped compiler/solution children before Qt destroys the process.
        if (!m_judgeProcess->waitForFinished(2000)) {
            m_judgeProcess->kill();
            m_judgeProcess->waitForFinished(1000);
        }
    }
}

QVariantMap WebBridge::bootstrap()
{
    QString errorMessage;
    if (!ensureCatalog(&errorMessage)) {
        return {{"ok", false}, {"error", errorMessage}};
    }

    const QList<SessionRecord> sessions = m_sessionStore.loadSessions(&errorMessage);
    QVariantMap payload;
    payload["ok"] = errorMessage.isEmpty();
    payload["error"] = errorMessage;
    payload["questionCount"] = m_questions.size();
    payload["categories"] = categoryStats(m_questions);
    payload["difficultyCounts"] = difficultyStats(m_questions);
    payload["questionLibrary"] = questionLibraryToList(m_questions);
    payload["history"] = sessionsToList(sessions);
    payload["sessionsCount"] = sessions.size();
    payload["assistant"] = assistantPayload();
    payload["progress"] = progressPayload(sessions);
    payload["queue"] = queuePayload();
    const RoadmapInfo mapInfo = roadmap();
    QList<BankRow> bankRows = m_bankQueue.rows();
    QString reviewError;
    const auto reviewEntries = m_attemptLog.entries(&reviewError);
    QHash<QString, QString> reviewStatuses;
    for (const ReviewLogEntry &entry : reviewEntries) if (!entry.id.isEmpty()) reviewStatuses[entry.id] = entry.statusAfter();
    for (BankRow &row : bankRows) if (reviewStatuses.contains(row.id)) row.status = reviewStatuses.value(row.id);
    QVariantList roadmapItems;
    for (const RoadmapStage &stage : mapInfo.stages) {
        const QString title = stage.number == 0 ? QStringLiteral("Starting point") : stage.name;
        const QString state = stage.number == mapInfo.stageNumber ? QStringLiteral("Current step")
            : stage.number < mapInfo.stageNumber ? QStringLiteral("Earlier step")
            : stage.number >= 8 ? QStringLiteral("Optional") : QStringLiteral("Up next");
        roadmapItems.append(QVariantMap{
            {"id", QString::number(stage.number)},
            {"title", title},
            {"state", state},
            {"number", stage.number},
            {"anchors", stage.anchors},
            {"readyGate", stage.readyGate},
            {"defaultStatus", stage.defaultStatus},
            {"details", stage.details},
            {"calibrationPrerequisite", stage.number == 0 ? mapInfo.calibrationPrerequisite : QString()},
            {"anchorRows", anchorRowsFor(stage.anchors, bankRows)},
            {"gateEvaluated", false}});
    }
    payload["roadmap"] = roadmapItems;
    payload["library"] = libraryPayload();
    QVariantMap roadmapMeta;
    roadmapMeta["ok"] = mapInfo.ok;
    if (!mapInfo.ok) {
        roadmapMeta["error"] = mapInfo.error;
    }
    roadmapMeta["currentStage"] = mapInfo.currentStage;
    roadmapMeta["stageNumber"] = mapInfo.stageNumber;
    roadmapMeta["stageName"] = mapInfo.stageName;
    roadmapMeta["calibrationPrerequisite"] = mapInfo.calibrationPrerequisite;
    roadmapMeta["solidRuleSummary"] = mapInfo.solidRuleSummary;
    payload["roadmapMeta"] = roadmapMeta;
    const QPair<int,int> streak=Progress::streaks([&](){QList<QDate>d;for(const auto&s:sessions)d<<s.date;return d;}(),QDate::currentDate());
    bool anySession=!sessions.isEmpty();
    payload["achievements"]=QVariantList{QVariantMap{{"id","first-session"},{"title","First session"},{"earned",anySession}},QVariantMap{{"id","three-day-streak"},{"title","3-day streak"},{"earned",streak.second>=3}},QVariantMap{{"id","seven-day-streak"},{"title","7-day streak"},{"earned",streak.second>=7}}};
    return payload;
}

QVariantMap WebBridge::generateTest(const QVariantMap &configMap)
{
    QString errorMessage;
    if (!ensureCatalog(&errorMessage)) {
        return {{"ok", false}, {"error", errorMessage}};
    }

    const QVariantList requestedSlugs = configMap.value("slugs").toList();

    TestConfig config;
    QList<Question> selected;

    if (requestedSlugs.isEmpty()) {
        config = configFromMap(configMap, &errorMessage);
        if (!errorMessage.isEmpty()) {
            return {{"ok", false}, {"error", errorMessage}};
        }

        const TestGenerator::GenerationResult result = m_testGenerator.generate(m_questions, config);
        if (!result.ok) {
            return {{"ok", false}, {"error", result.errorMessage}, {"matchedCount", result.matchedCount}};
        }

        selected = result.questions;
    } else {
        QHash<QString, Question> bySlug;
        for (const Question &question : m_fullCatalog) {
            bySlug.insert(question.slug, question);
        }

        QStringList missing;
        for (const QVariant &value : requestedSlugs) {
            const QString slug = value.toString().trimmed();
            if (slug.isEmpty()) {
                continue;
            }

            const auto it = bySlug.constFind(slug);
            if (it == bySlug.constEnd()) {
                missing << slug;
                continue;
            }
            selected.append(it.value());
        }

        if (!missing.isEmpty()) {
            return {{"ok", false}, {"error", QStringLiteral("Unknown problem slug(s): %1").arg(missing.join(", "))}};
        }
        if (selected.isEmpty()) {
            return {{"ok", false}, {"error", QStringLiteral("No problems requested.")}};
        }

        config.modeName = QStringLiteral("Coached");
        config.presetName = QStringLiteral("Coached");
        config.timerMinutes = std::max(1, configMap.contains("timerMinutes") ? configMap.value("timerMinutes").toInt() : 30);
        config.questionCount = selected.size();
        config.difficultyFilter = QStringLiteral("Mixed");

        QStringList categories;
        for (const Question &question : selected) {
            if (!categories.contains(question.category)) {
                categories.append(question.category);
            }
        }
        config.selectedCategories = categories;
    }

    m_activeConfig = config;
    m_activeQuestions = selected;
    m_activeStartedAt = QDateTime::currentDateTime();

    QVariantList questions;
    for (const Question &question : selected) {
        questions.append(questionToMap(question));
    }

    return {{"ok", true},
            {"matchedCount", selected.size()},
            {"config", testConfigToMap(config)},
            {"questions", questions},
            {"startedAt", m_activeStartedAt.toString(Qt::ISODate)}};
}

QVariantMap WebBridge::saveSession(const QVariantMap &payload)
{
    if (m_activeQuestions.isEmpty()) {
        return {{"ok", false}, {"error", QStringLiteral("There is no active generated test to save.")}};
    }

    const QVariantList resultItems = payload.value("results").toList();
    const int elapsedSeconds = payload.value("elapsedSeconds").toInt();

    QHash<QString, QString> resultBySlug;
    for (const QVariant &item : resultItems) {
        const QVariantMap resultMap = item.toMap();
        const QString slug = resultMap.value("slug").toString();
        const QString result = resultMap.contains("result") ? resultMap.value("result").toString() : QStringLiteral("partial");
        resultBySlug.insert(slug, result);
    }

    SessionRecord record;
    record.date = m_activeStartedAt.date();
    record.startedAt = m_activeStartedAt;
    record.endedAt = QDateTime::currentDateTime();
    record.elapsedSeconds = elapsedSeconds > 0 ? elapsedSeconds : m_activeStartedAt.secsTo(record.endedAt);
    record.config = m_activeConfig;

    for (const Question &question : m_activeQuestions) {
        SessionQuestion sessionQuestion;
        sessionQuestion.question = question;
        sessionQuestion.result = resultBySlug.value(question.slug, QStringLiteral("partial"));
        record.questions.append(sessionQuestion);
    }

    QString errorMessage;
    if (!m_sessionStore.saveSession(&record, &errorMessage)) {
        return {{"ok", false}, {"error", errorMessage}};
    }

    m_activeQuestions.clear();
    m_activeConfig = {};
    m_activeStartedAt = {};

    const QList<SessionRecord> sessions = m_sessionStore.loadSessions(&errorMessage);
    return {{"ok", true},
            {"fileName", record.fileName},
            {"session", sessionToMap(record)},
            {"history", sessionsToList(sessions)},
            {"error", errorMessage}};
}

QVariantList WebBridge::loadHistory()
{
    QString errorMessage;
    const QList<SessionRecord> sessions = m_sessionStore.loadSessions(&errorMessage);
    if (!errorMessage.isEmpty()) {
        QVariantMap errorPayload;
        errorPayload["error"] = errorMessage;
        return {errorPayload};
    }
    return sessionsToList(sessions);
}

void WebBridge::openUrl(const QString &url)
{
    QDesktopServices::openUrl(QUrl(url));
}

QVariantMap WebBridge::ringStatus()
{
    if (!m_attemptsError.isEmpty()) return {{"ok", false}, {"error", m_attemptsError}};
    QString error;
    if (!settleClock()) return {{"ok", false}, {"error", "Could not snapshot the running timer."}};
    if (!m_attempts.isEmpty() && !persistAttempts(&error)) return {{"ok", false}, {"error", error}};

    QList<RingAttempt> ordered = m_attempts;
    std::sort(ordered.begin(), ordered.end(), [](const RingAttempt &left, const RingAttempt &right) {
        if (left.startedAt != right.startedAt) return left.startedAt > right.startedAt;
        return left.updatedAt > right.updatedAt;
    });

    QVariantList attempts;
    for (const RingAttempt &attempt : ordered) {
        if (!attempt.closedOutcome.isEmpty()) continue;
        attempts.append(attemptToMap(attempt));
    }

    RingAttempt *focused = focusedAttempt();
    QVariantMap response;
    response["ok"] = true;
    response["attempt"] = focused ? QVariant(attemptToMap(*focused)) : QVariant();
    response["attempts"] = attempts;
    return response;
}

QHash<QString, VariantUse> WebBridge::variantHistory(const QString &moduleId) const
{
    QHash<QString, VariantUse> history;
    const QList<ReviewLogEntry> entries = m_attemptLog.entries();
    for (const ReviewLogEntry &entry : entries) {
        if (entry.id.compare(moduleId, Qt::CaseInsensitive) != 0) {
            continue;
        }
        // Older entries predate variant ids. Their only exercise was the first
        // variant, which keeps the row id, so the fallback is exact.
        const QString variantId = entry.exercise.isEmpty() ? entry.id : entry.exercise;
        VariantUse &use = history[variantId];
        ++use.attempts;
        const QDate date = QDate::fromString(entry.date, Qt::ISODate);
        if (date.isValid()) {
            const QDateTime stamp(date, QTime(0, 0));
            if (!use.lastAt.isValid() || stamp > use.lastAt) {
                use.lastAt = stamp;
            }
        }
    }
    for (const RingAttempt &attempt : m_attempts) {
        if (attempt.logWritten || attempt.bankId.compare(moduleId, Qt::CaseInsensitive) != 0) {
            continue;
        }
        const QString variantId = attempt.exercise.value("id").toString();
        if (variantId.isEmpty()) {
            continue;
        }
        VariantUse &use = history[variantId];
        ++use.attempts;
        const QDateTime stamp = attempt.updatedAt.isValid() ? attempt.updatedAt : attempt.startedAt;
        if (stamp.isValid() && (!use.lastAt.isValid() || stamp > use.lastAt)) {
            use.lastAt = stamp;
        }
    }
    return history;
}

QVariantMap WebBridge::publicExercise(const QVariantMap &e, bool reveal) const
{
    QVariantMap out=e; if(!reveal){out.remove("expectedOutput");out.remove("explanation");} return out;
}

RingAttempt *WebBridge::findAttempt(const QString &id)
{
    for (RingAttempt &attempt : m_attempts) {
        if (attempt.id == id) return &attempt;
    }
    return nullptr;
}

RingAttempt *WebBridge::runningAttempt()
{
    if (m_runningAttemptId.isEmpty()) return nullptr;
    RingAttempt *attempt = findAttempt(m_runningAttemptId);
    if (!attempt || attempt->paused || !attempt->closedOutcome.isEmpty() || !attempt->closingOutcome.isEmpty()) {
        m_runningAttemptId.clear();
        m_attemptClock.invalidate();
        return nullptr;
    }
    return attempt;
}

RingAttempt *WebBridge::focusedAttempt()
{
    if (RingAttempt *running = runningAttempt()) return running;
    RingAttempt *best = nullptr;
    for (RingAttempt &attempt : m_attempts) {
        if (!attempt.closedOutcome.isEmpty()) continue;
        if (!best
            || attempt.updatedAt > best->updatedAt
            || (attempt.updatedAt == best->updatedAt && attempt.startedAt > best->startedAt)) {
            best = &attempt;
        }
    }
    return best;
}

void WebBridge::pauseRunningAttempts(QStringList *pausedIds)
{
    RingAttempt *running = runningAttempt();
    if (!running) {
        m_runningAttemptId.clear();
        m_attemptClock.invalidate();
        m_activeRemainderMs = 0;
        return;
    }
    if (!settleClock()) return;
    running->paused = true;
    running->updatedAt = QDateTime::currentDateTime();
    if (pausedIds) *pausedIds << running->id;
    m_runningAttemptId.clear();
    m_attemptClock.invalidate();
    m_activeRemainderMs = 0;
}

bool WebBridge::persistAttempts(QString *error)
{
    return m_attemptLog.saveAttempts(m_attempts, error);
}

bool WebBridge::jobRunning() const
{
    return m_job.value("state").toString()==QLatin1String("running")
        || (m_judgeProcess && m_judgeProcess->state()!=QProcess::NotRunning);
}

void WebBridge::stopJudgeProcess()
{
    if (!m_judgeProcess || m_judgeProcess->state() == QProcess::NotRunning) return;
    QProcess *process = m_judgeProcess;
    // The judge creates separate groups for each compilation and test. Its
    // SIGTERM handler forwards cancellation to that active child group.
    process->terminate();
    QTimer::singleShot(2000, process, [process] {
        if (process->state() != QProcess::NotRunning) process->kill();
    });
}

// A check that never produced a verdict: the job carries an infrastructure
// failure, and the same feedback becomes the attempt's current feedback so the
// close path can refuse an outcome that no check actually supports.
void WebBridge::publishJudgeFailure(const QVariantMap &feedback, const QString &error)
{
    m_judgeTimeout.stop();
    m_job["state"]="error";
    m_job["error"]=error;
    m_job["feedback"]=feedback;
    RingAttempt *attempt = findAttempt(m_jobAttemptId);
    if(!attempt || !attempt->closingOutcome.isEmpty())return;
    if(attempt->answer!=m_job.value("checkedAnswer").toString())return;
    attempt->feedback=feedback;
    attempt->updatedAt=QDateTime::currentDateTime();
    QString saveError;
    if(!persistAttempts(&saveError))m_job["error"]=saveError;
}
bool WebBridge::settleClock()
{
    RingAttempt *running = runningAttempt();
    if (!running || running->paused || !m_attemptClock.isValid()) return true;
    m_activeRemainderMs += m_attemptClock.elapsed();
    const int wholeSeconds=static_cast<int>(m_activeRemainderMs/1000);
    m_activeRemainderMs%=1000;
    running->elapsedMillisecondsRemainder=static_cast<int>(m_activeRemainderMs);
    if(wholeSeconds>0){running->elapsedSeconds+=wholeSeconds;running->remainingSeconds=qMax(0,running->remainingSeconds-wholeSeconds);}
    m_attemptClock.restart();
    return true;
}

bool WebBridge::startJudge(const QString &attemptId, const QString &answer, QString *error)
{
    if(jobRunning()){if(error)*error="assistant is busy";return false;}
    RingAttempt *attempt = findAttempt(attemptId);
    if(!attempt){if(error)*error="no open attempt with that id";return false;}
    QString executable=qEnvironmentVariable("DOJO_JUDGE_BIN");
    if(executable.isEmpty()){
        const QStringList candidates={"judge/build/judge","build/judge/judge"};
        for(const QString &candidate:candidates){const QString path=QDir(m_repoRoot).filePath(candidate);if(QFileInfo(path).isExecutable()){executable=path;break;}}
    }
    if(executable.isEmpty() || !QFileInfo(executable).isExecutable()){if(error)*error="Judge executable not found or not executable.";return false;}
    const QString fixture=attempt->exercise.value("judgeProblem").toString();
    const QString root=QFileInfo(m_repoRoot).canonicalFilePath();
    const QString problem=QFileInfo(QDir(m_repoRoot).filePath(fixture)).canonicalFilePath();
    if(root.isEmpty() || problem.isEmpty() || !problem.startsWith(root+QDir::separator())){if(error)*error="Trusted judge fixture must resolve inside the repository.";return false;}
    if(!m_judgeTemp.isValid()){if(error)*error="Could not create judge workspace.";return false;}
    const QString sourcePath=m_judgeTemp.filePath("answer.cpp");
    QFile source(sourcePath);
    if(!source.open(QIODevice::WriteOnly)){if(error)*error="Could not write judge source.";return false;}
    if(source.write(answer.toUtf8())!=answer.toUtf8().size()){if(error)*error="Could not write complete judge source.";return false;}
    source.close();

    const QString jobId=QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_job={{"jobId",jobId},{"purpose","check"},{"state","running"},{"checkedAnswer",answer}};
    m_jobAttemptId=attemptId;
    m_job["attemptId"] = attemptId;
    m_judgeStdout.clear();m_judgeStderr.clear();
    auto *process=new QProcess(this);m_judgeProcess=process;
    process->setWorkingDirectory(m_repoRoot);
    process->setChildProcessModifier([]{::setpgid(0,0);});
    connect(process,&QProcess::readyReadStandardOutput,this,[this,process,jobId]{
        if(m_job.value("jobId")!=jobId)return;
        m_judgeStdout+=process->readAllStandardOutput();
        if(m_judgeStdout.size()+m_judgeStderr.size()>2*1024*1024){
            publishJudgeFailure(QVariantMap{{"kind","error"},{"summary","Could not run this check. Try again."},
                {"details","The judge produced more output than this app accepts."},
                {"diagnostics","Judge output exceeded the 2 MiB limit."},
                {"verified",false},{"outcome","fail"},{"failureKind","infra"}},
                "Judge output exceeded the 2 MiB limit.");
            stopJudgeProcess();
        }
    });
    connect(process,&QProcess::readyReadStandardError,this,[this,process,jobId]{
        if(m_job.value("jobId")!=jobId)return;
        m_judgeStderr+=process->readAllStandardError();
        if(m_judgeStdout.size()+m_judgeStderr.size()>2*1024*1024){
            publishJudgeFailure(QVariantMap{{"kind","error"},{"summary","Could not run this check. Try again."},
                {"details","The judge produced more output than this app accepts."},
                {"diagnostics","Judge output exceeded the 2 MiB limit."},
                {"verified",false},{"outcome","fail"},{"failureKind","infra"}},
                "Judge output exceeded the 2 MiB limit.");
            stopJudgeProcess();
        }
    });
    connect(process,&QProcess::errorOccurred,this,[this,process,jobId](QProcess::ProcessError e){
        if(e!=QProcess::FailedToStart || m_job.value("jobId")!=jobId || !jobRunning())return;
        const QString error=QStringLiteral("Could not start judge: %1").arg(process->errorString());
        publishJudgeFailure(QVariantMap{{"kind","error"},{"summary","Could not run this check. Try again."},
            {"details","The judge could not start on this machine."},{"diagnostics",error},
            {"verified",false},{"outcome","fail"},{"failureKind","infra"}},error);
    });
    connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,process,jobId](int exitCode,QProcess::ExitStatus){
        if (m_job.value("jobId") != jobId) { process->deleteLater(); return; }
        m_judgeTimeout.stop();m_judgeStdout+=process->readAllStandardOutput();m_judgeStderr+=process->readAllStandardError();
        if(m_job.value("jobId")!=jobId || m_job.value("state")!="running"){process->deleteLater();return;}
        const QJsonObject report=QJsonDocument::fromJson(m_judgeStdout).object();
        const QJsonArray results=report.value("results").toArray();
        const QJsonObject summary=report.value("summary").toObject();
        int passCount=0;for(const QJsonValue &value:results)if(value.toObject().value("status")=="pass")++passCount;
        const int total=results.size();
        const bool compiled=report.value("compiled").toBool();
        const bool clean=exitCode==0 && compiled && total>0 && passCount==total && summary.value("failed").toInt(-1)==0 && summary.value("timedOut").toInt(-1)==0;
        const bool validReport = report.contains("compiled") && report.value("results").isArray()
            && report.value("summary").isObject();

        // The first non-passing case in report order names the failure. Every
        // case stays in the bounded list for the expandable per-case view.
        QString failureKind = validReport ? QString() : QStringLiteral("infra");
        QString failedTest;
        QVariantMap mismatch;
        bool hasMismatch=false;
        bool hasExitCode=false; int caseExitCode=0;
        bool hasSignal=false; int caseSignal=0;
        QVariantList caseList;
        if(validReport){
            if(!compiled)failureKind=QStringLiteral("compile");
            for(const QJsonValue &value:results){
                const QJsonObject row=value.toObject();
                const QString caseStatus=row.value("status").toString();
                caseList.append(QVariantMap{{"test",row.value("test").toString()},{"status",caseStatus},
                    {"reason",row.value("reason").toString()},{"ms",static_cast<qlonglong>(row.value("ms").toDouble())}});
                if(!failureKind.isEmpty()||caseStatus==QLatin1String("pass"))continue;
                failedTest=row.value("test").toString();
                failureKind=failureKindForCase(row.value("reason").toString(),caseStatus);
                if(row.contains("exitCode")){hasExitCode=true;caseExitCode=row.value("exitCode").toInt();}
                if(row.contains("signal")){hasSignal=true;caseSignal=row.value("signal").toInt();}
                if(failureKind==QLatin1String("wrong-output")&&row.value("mismatch").isObject()){
                    mismatch=row.value("mismatch").toObject().toVariantMap();
                    mismatch["expectedPresent"]=row.value("expectedPresent").toBool(true);
                    mismatch["actualPresent"]=row.value("actualPresent").toBool(true);
                    hasMismatch=true;
                }
            }
        }
        const bool infra = failureKind==QLatin1String("infra");
        const QString title = (!validReport || infra) ? QStringLiteral("Could not run this check. Try again.")
            : clean ? QStringLiteral("All %1 test cases passed.").arg(total)
            : !compiled ? QStringLiteral("Your code did not compile.") : QStringLiteral("Some test cases need another look.");
        const QString detail = clean ? QStringLiteral("The program passed the supplied cases with address and undefined-behavior sanitizers. These cases do not prove correctness for every input.")
            : infra ? QStringLiteral("The judge could not run your code. Retry the check, or edit your answer to recheck it.")
            : QStringLiteral("Open the compiler and test output to see what failed, then edit your code and check again.");
        QString diagnostics = report.value("compileError").toString();
        if (diagnostics.isEmpty()) diagnostics = report.value("sanitizerDiagnostic").toString();
        if (!m_judgeStderr.trimmed().isEmpty()) diagnostics += "\n" + QString::fromUtf8(m_judgeStderr).trimmed();
        QVariantMap feedback{{"kind", (!validReport || infra) ? "error" : clean ? "correct" : "incorrect"},
            {"summary", title}, {"details", detail}, {"diagnostics", diagnostics},
            {"verified", validReport && !infra}, {"outcome", clean ? "pass" : "fail"},
            {"failedTest", failedTest}, {"passedCount", passCount}, {"totalCount", total},
            {"results", caseList}};
        if(clean || !failureKind.isEmpty())feedback["failureKind"]=failureKind;
        if(failureKind=="timeout" && report.contains("timeoutMs"))feedback["timeoutMs"]=report.value("timeoutMs").toInt();
        if(hasMismatch)feedback["mismatch"]=mismatch;
        if(hasExitCode)feedback["exitCode"]=caseExitCode;
        if(hasSignal)feedback["signal"]=caseSignal;
        RingAttempt *checked = findAttempt(m_jobAttemptId);
        const bool current=checked && checked->closingOutcome.isEmpty() && checked->answer==m_job.value("checkedAnswer").toString();
        if(current){
            checked->feedback=feedback;
            checked->updatedAt=QDateTime::currentDateTime();
            m_job["feedback"]=feedback;
            QString saveError;if(!persistAttempts(&saveError)){m_job["state"]="error";m_job["error"]=saveError;process->deleteLater();return;}
            m_job["attempt"]=attemptToMap(*checked);
        }else{
            m_job["feedback"]=QVariantMap{{"kind","error"},{"summary","Answer changed while the check was running. Check again."},{"details","This result belongs to an earlier answer."},{"verified",false},{"outcome","partial"}};
        }
        m_job["state"]="done";process->deleteLater();
    });
    process->start(executable,{"run",problem,sourcePath});
    m_judgeTimeout.start(120000);
    return true;
}

QVariantMap WebBridge::ringSave(const QVariantMap &p)
{
    if (!m_attemptsError.isEmpty()) return {{"ok", false}, {"error", m_attemptsError}};
    settleClock();
    const QList<RingAttempt> before = m_attempts;
    const QString beforeRunning = m_runningAttemptId;
    const qint64 beforeRemainder = m_activeRemainderMs;
    RingAttempt *attempt = findAttempt(p.value("attemptId").toString());
    if (!attempt || !attempt->closedOutcome.isEmpty()) return {{"ok",false},{"error","no open attempt with that id"}};
    if (!attempt->closingOutcome.isEmpty()) return {{"ok", false}, {"error", "Finish saving this result before editing it."}};
    if(p.contains("answer") && p.value("answer").toString()!=attempt->answer){attempt->answer=p.value("answer").toString();attempt->feedback.clear();attempt->checklistShown=false;}
    if(p.contains("notes"))attempt->notes=p.value("notes").toString();
    if(p.contains("coachDraft"))attempt->coachDraft=p.value("coachDraft").toString();
    const bool wasPaused=attempt->paused;
    const bool wantsPaused=p.contains("paused")?p.value("paused").toBool():wasPaused;
    const bool cancelJob = wantsPaused && !wasPaused && jobRunning() && m_jobAttemptId==attempt->id;
    if(wantsPaused && !wasPaused){
        settleClock();
        attempt->paused=true;
        if(m_runningAttemptId==attempt->id){m_runningAttemptId.clear();m_attemptClock.invalidate();m_activeRemainderMs=0;}
    }else if(!wantsPaused && wasPaused){
        // Resuming this attempt pauses whichever attempt was running.
        pauseRunningAttempts();
        attempt->paused=false;
        m_runningAttemptId=attempt->id;
        m_activeRemainderMs=attempt->elapsedMillisecondsRemainder;
        m_attemptClock.start();
    }
    attempt->updatedAt=QDateTime::currentDateTime();
    QString err; if(!persistAttempts(&err)){
        m_attempts = before;
        m_runningAttemptId = beforeRunning;
        m_activeRemainderMs = beforeRemainder;
        if (!beforeRunning.isEmpty()) m_attemptClock.start(); else m_attemptClock.invalidate();
        return {{"ok",false},{"error",err}};
    }
    if (cancelJob) assistantCancel({{"jobId",m_job.value("jobId")}});
    return {{"ok",true},{"attempt",attemptToMap(*attempt)}};
}

QVariantMap WebBridge::ringCheck(const QVariantMap &p)
{
    if (!m_attemptsError.isEmpty()) return {{"ok", false}, {"error", m_attemptsError}};
    RingAttempt *attempt = findAttempt(p.value("attemptId").toString());
    if (!attempt || !attempt->closedOutcome.isEmpty()) return {{"ok",false},{"error","no open attempt with that id"}};
    if (!attempt->closingOutcome.isEmpty()) return {{"ok", false}, {"error", "Finish saving this result before checking again."}};
    const QString answer=p.value("answer").toString();
    if(answer.trimmed().isEmpty())return {{"ok",false},{"error","answer is required"}};
    if(answer.toUtf8().size()>256*1024)return {{"ok",false},{"error","answer exceeds the 256 KiB limit"}};
    if(jobRunning())return {{"ok",false},{"error","assistant is busy"}};
    settleClock();
    attempt->answer=answer;
    attempt->feedback.clear();
    attempt->checklistShown=false;
    attempt->updatedAt=QDateTime::currentDateTime();
    const QString kind=attempt->exercise.value("answerKind").toString();
    if(kind=="code"){
        QString error;
        if(!startJudge(attempt->id, answer, &error)){
            m_job.clear();m_jobAttemptId.clear();
            // The check never started, so nothing about the answer was measured.
            // It becomes an infrastructure failure: the browser can offer Retry
            // check, and ringClose refuses an outcome that no check supports.
            const QVariantMap feedback{{"kind","error"},{"summary","Could not run this check. Try again."},
                {"details","The judge could not start on this machine."},{"diagnostics",error},
                {"verified",false},{"outcome","fail"},{"failureKind","infra"}};
            attempt->feedback=feedback;
            QString saveError;
            if(!persistAttempts(&saveError))return {{"ok",false},{"error",saveError}};
            return {{"ok",true},{"attempt",attemptToMap(*attempt)},{"feedback",feedback}};
        }
        if(!persistAttempts(&error)){assistantCancel({{"jobId",m_job.value("jobId")}});return {{"ok",false},{"error",error}};}
        return {{"ok",true},{"jobId",m_job.value("jobId")},{"state","running"},{"attemptId",attempt->id},{"attempt",attemptToMap(*attempt)}};
    }
    QVariantMap feedback;
    feedback["verified"]=false;feedback["outcome"]="partial";
    if(kind=="explain"){
        feedback["kind"]="self-review";feedback["summary"]="Compare your answer with this checklist.";
        feedback["checklist"]=attempt->exercise.value("checklist");attempt->checklistShown=true;
    }else if(kind=="output"){
        const QStringList expected=attempt->exercise.value("expectedOutput").toString().simplified().split(' ',Qt::SkipEmptyParts);
        const QStringList actual=answer.simplified().split(' ',Qt::SkipEmptyParts);
        const bool correct=expected==actual;
        feedback["kind"]=correct?"correct":"incorrect";feedback["summary"]=correct?"Output matches.":"Output does not match.";
        feedback["verified"]=true;feedback["outcome"]=correct?"pass":"fail";
        feedback["expectedOutput"]=attempt->exercise.value("expectedOutput");
        feedback["details"]=attempt->exercise.value("explanation");
        if(!correct)attempt->answerRevealed=true;
    }else return {{"ok",false},{"error","unsupported exercise answer kind"}};
    attempt->feedback=feedback;
    QString error;if(!persistAttempts(&error))return {{"ok",false},{"error",error}};
    return {{"ok",true},{"attempt",attemptToMap(*attempt)},{"feedback",feedback}};
}

QVariantMap WebBridge::ringStart(const QVariantMap &payload)
{
    if (!m_attemptsError.isEmpty()) return {{"ok", false}, {"error", m_attemptsError}};
    const QString bankId = payload.value("bankId").toString().trimmed();
    const QString mode = payload.value("mode").toString().trimmed().toLower();
    const bool fresh = payload.value("fresh").toBool();
    const QString requestedExerciseId = payload.value("exerciseId").toString().trimmed();

    if (mode != QLatin1String("practice") && mode != QLatin1String("mock")) {
        return {{"ok", false}, {"error", QStringLiteral("mode must be practice or mock.")}};
    }
    if (fresh && !requestedExerciseId.isEmpty()) {
        return {{"ok", false}, {"error", QStringLiteral("Choose a fresh variant or a named exercise, not both.")}};
    }

    // A repeated click on the same exercise returns the attempt already open
    // for it instead of creating a duplicate. A fresh start bypasses this so a
    // paused draft can stay paused while another variant opens beside it.
    if (!fresh) {
        for (const RingAttempt &existing : m_attempts) {
            if (existing.closedOutcome.isEmpty() && existing.closingOutcome.isEmpty()
                && existing.bankId.compare(bankId, Qt::CaseInsensitive) == 0
                && existing.mode == mode) {
                if (!requestedExerciseId.isEmpty()
                    && existing.exercise.value("id").toString().compare(requestedExerciseId, Qt::CaseInsensitive) != 0) {
                    continue;
                }
                return {{"ok", true}, {"attempt", attemptToMap(existing)}, {"reused", true},
                        {"pausedAttemptIds", QVariantList{}}};
            }
        }
    }

    BankRow row;
    QString errorMessage;
    if (!m_bankQueue.findRow(bankId, &row, &errorMessage)) {
        return {{"ok", false}, {"error", QStringLiteral("Unknown bank row: %1").arg(bankId)}};
    }

    const bool hasModule = m_exerciseBank.hasModule(bankId);
    if (!m_exercisesError.isEmpty() && (fresh || !requestedExerciseId.isEmpty())) {
        return {{"ok", false}, {"error", m_exercisesError}};
    }
    if (!requestedExerciseId.isEmpty() && !hasModule) {
        return {{"ok", false}, {"error", QStringLiteral("This row has no curated exercise variants.")}};
    }
    if (fresh) {
        if (!hasModule) {
            return {{"ok", false}, {"error", QStringLiteral("This row has no exercise variants.")}};
        }
        if (m_exerciseBank.variantCount(bankId) < 2) {
            return {{"ok", false}, {"error", QStringLiteral("This row has only one exercise.")}};
        }
    }

    RingAttempt attempt = makeAttempt(row, mode);
    attempt.durationSeconds=qMax(1,payload.value("durationSeconds",720).toInt()); attempt.remainingSeconds=attempt.durationSeconds;
    QVariantMap exercise; QString exerciseError;
    if (!requestedExerciseId.isEmpty()) {
        if (!m_exerciseBank.variant(bankId, requestedExerciseId, &exercise, &exerciseError)) {
            return {{"ok", false}, {"error", exerciseError}};
        }
        attempt.exercise = exercise;
    } else if (hasModule) {
        exercise = m_exerciseBank.choose(bankId, variantHistory(bankId), &exerciseError);
        if (exercise.isEmpty()) {
            return {{"ok", false}, {"error", exerciseError}};
        }
        attempt.exercise = exercise;
    } else {
        attempt.exercise={{"id",bankId},{"title",attempt.title},{"summary","Explanation and self-review only; this row has no curated exercise."},{"prompt",attempt.prompt},{"code",""},{"answerKind","explain"},{"starter",""},{"placeholder","Write your reasoning."},{"checklist",QVariantList{attempt.passCondition}}};
    }
    if(!attempt.exercise.value("title").toString().isEmpty())attempt.title=attempt.exercise.value("title").toString();
    attempt.answer = attempt.exercise.value("starter").toString();
    attempt.updatedAt = QDateTime::currentDateTime();

    settleClock();
    const QList<RingAttempt> previousAttempts = m_attempts;
    const QString previousRunningId = m_runningAttemptId;
    const qint64 previousRemainder = m_activeRemainderMs;
    QStringList paused;
    pauseRunningAttempts(&paused);

    attempt.paused=false;
    m_attempts.append(attempt);
    m_runningAttemptId=attempt.id;
    m_activeRemainderMs=0;
    m_attemptClock.start();

    if (!persistAttempts(&errorMessage)) {
        m_attempts = previousAttempts;
        m_runningAttemptId = previousRunningId;
        m_activeRemainderMs = previousRemainder;
        if (!previousRunningId.isEmpty()) m_attemptClock.start();
        else m_attemptClock.invalidate();
        return {{"ok", false}, {"error", errorMessage}};
    }

    QVariantList pausedList;
    for (const QString &id : paused) pausedList << id;

    QVariantMap response;
    response["ok"] = true;
    response["attempt"] = attemptToMap(m_attempts.last());
    response["reused"] = false;
    response["pausedAttemptIds"] = pausedList;
    return response;
}

QVariantMap WebBridge::ringHelp(const QVariantMap &payload)
{
    if (!m_attemptsError.isEmpty()) return {{"ok", false}, {"error", m_attemptsError}};
    const QString attemptId = payload.value("attemptId").toString();
    const QString kind = payload.value("kind").toString().trimmed().toLower();
    RingAttempt *attempt = attemptId.isEmpty() ? focusedAttempt() : findAttempt(attemptId);

    if (!attempt || !attempt->closedOutcome.isEmpty()) {
        if (m_closedAttemptIds.contains(attemptId)) {
            return {{"ok", false}, {"error", QStringLiteral("attempt already closed")}};
        }
        return {{"ok", false}, {"error", QStringLiteral("there is no open attempt with that id")}};
    }
    if (!attempt->closingOutcome.isEmpty()) return {{"ok", false}, {"error", "Finish saving this result before asking for help."}};

    if (kind != QLatin1String("hint") && kind != QLatin1String("answer")) {
        return {{"ok", false}, {"error", QStringLiteral("kind must be hint or answer.")}};
    }
    const bool fixed=attempt->exercise.contains(kind=="hint"?"hint":"explanation");
    if(!fixed && jobRunning())return {{"ok",false},{"error","assistant is busy"}};

    AssistantHelpRequest request;
    request.bankId = attempt->bankId;
    request.prompt = attempt->prompt;
    request.passCondition = attempt->passCondition;
    request.fullAnswer = kind == QLatin1String("answer");

    QVariantMap question{{"kind",kind+"-request"},{"text",kind}};
    attempt->helpHistory.append(question);
    if(fixed){
        QString reply = attempt->exercise.value(kind == "hint" ? "hint" : "explanation").toString();
        if (kind == "answer" && attempt->exercise.value("answerKind") == "output") {
            reply = QStringLiteral("Expected output:\n```text\n%1\n```\n\n%2")
                        .arg(attempt->exercise.value("expectedOutput").toString(), reply);
        }
        const QString stamp=QDateTime::currentDateTime().toString(Qt::ISODate);
        if(kind=="hint"){++attempt->hintCount;attempt->hints<<QStringLiteral("hint at %1").arg(stamp);}else{attempt->answerRevealed=true;attempt->hints<<QStringLiteral("answer revealed at %1").arg(stamp);}
        attempt->assisted=true;
        attempt->updatedAt=QDateTime::currentDateTime();
        attempt->helpHistory.append(QVariantMap{{"kind",kind+"-reply"},{"text",reply}});
        QString error; if(!persistAttempts(&error))return {{"ok",false},{"error",error}};
        return {{"ok",true},{"reply",reply},{"attempt",attemptToMap(*attempt)}};
    }
    const QString jid=QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_job={{"jobId",jid},{"purpose","coach"},{"state","running"},{"helpKind",kind}};
    m_jobAttemptId=attempt->id;
    m_job["attemptId"] = attempt->id;
    m_assistantHost.setContextKey(attempt->id+":"+attempt->mode);
    if(!m_assistantHost.startHelp(request,jid)){m_job.clear();m_jobAttemptId.clear();return {{"ok",false},{"error","Could not start assistant"}};}
    const QString stamp=QDateTime::currentDateTime().toString(Qt::ISODate);
    if(kind=="hint"){++attempt->hintCount;attempt->hints<<QStringLiteral("hint at %1").arg(stamp);}
    else {attempt->answerRevealed=true;attempt->hints<<QStringLiteral("answer revealed at %1").arg(stamp);}
    attempt->assisted=true;
    attempt->updatedAt=QDateTime::currentDateTime();
    QString error; if(!persistAttempts(&error)){m_assistantHost.cancel();m_job.clear();return {{"ok",false},{"error",error}};}
    m_job["attempt"]=attemptToMap(*attempt);
    return {{"ok",true},{"jobId",jid},{"state","running"},{"attemptId",attempt->id},{"attempt",attemptToMap(*attempt)}};
}

QVariantMap WebBridge::startCoachJob(const QString &text, AssistantMode mode,const QString &purpose,const QString &attemptId)
{
    if(jobRunning())return {{"ok",false},{"error","assistant is busy"}};
    const QString id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    RingAttempt *attempt = attemptId.isEmpty() ? focusedAttempt() : findAttempt(attemptId);
    if (!attemptId.isEmpty() && (!attempt || !attempt->closedOutcome.isEmpty())) return {{"ok",false},{"error","no open attempt with that id"}};
    const bool associated = attempt && attempt->closingOutcome.isEmpty();
    m_job={{"jobId",id},{"purpose",purpose},{"state","running"}};
    m_jobAttemptId=associated?attempt->id:QString();
    m_job["attemptId"] = m_jobAttemptId;
    m_assistantHost.setContextKey(associated?attempt->id+":"+attempt->mode:QStringLiteral("free:%1").arg(static_cast<int>(mode)));
    if(!m_assistantHost.startAsk(text,mode,id)){m_job.clear();m_jobAttemptId.clear();return {{"ok",false},{"error","Could not start assistant"}};}
    return {{"ok",true},{"jobId",id},{"state","running"},{"attemptId",m_jobAttemptId}};
}

void WebBridge::assistantFinished(const QString &id,const AssistantResult &result)
{
    if(m_job.value("jobId").toString()!=id || !jobRunning())return;
    const QString state=result.error==QLatin1String("cancelled")?QStringLiteral("cancelled"):(result.ok?QStringLiteral("done"):QStringLiteral("error"));
    m_job["state"]=state;m_job["reply"]=result.reply;if(!result.ok)m_job["error"]=result.error;
    RingAttempt *attempt = findAttempt(m_jobAttemptId);
    m_job["attemptId"] = m_jobAttemptId;
    if(attempt && attempt->closingOutcome.isEmpty()){
        if(result.ok)attempt->helpHistory.append(QVariantMap{{"kind","coach-reply"},{"text",result.reply}});
        attempt->updatedAt=QDateTime::currentDateTime();
        m_job["attempt"]=attemptToMap(*attempt);
        QString error;if(!persistAttempts(&error)&&result.ok){m_job["state"]="error";m_job["error"]=error;}
    }
}
QVariantMap WebBridge::assistantJob(){if(m_job.isEmpty())return {{"ok",true},{"state","done"}};QVariantMap out=m_job;out["ok"]=true;return out;}
QVariantMap WebBridge::assistantCancel(const QVariantMap &payload)
{
    const QString id=payload.value("jobId").toString();
    if(m_job.value("jobId").toString()!=id || !jobRunning())return {{"ok",true},{"jobId",id},{"state","cancelled"},{"attemptId",m_jobAttemptId}};
    m_job["state"]="cancelled";
    m_judgeTimeout.stop();
    m_assistantHost.cancel();
    if(m_judgeProcess && m_judgeProcess->state()!=QProcess::NotRunning){
        stopJudgeProcess();
    }
    RingAttempt *attempt = findAttempt(m_jobAttemptId);
    const bool hasAttempt = attempt && attempt->closingOutcome.isEmpty();
    return {{"ok",true},{"jobId",id},{"state","cancelled"},{"attemptId",hasAttempt?attempt->id:QString()},{"attempt",hasAttempt?QVariant(attemptToMap(*attempt)):QVariant()}};
}

QVariantMap WebBridge::ringClose(const QVariantMap &payload)
{
    if (!m_attemptsError.isEmpty()) return {{"ok", false}, {"error", m_attemptsError}};
    const QString attemptId = payload.value("attemptId").toString();
    QString outcome = payload.value("outcome").toString().trimmed().toLower();
    QString notes = payload.value("notes").toString().trimmed(); notes.replace(QRegularExpression("[\\r\\n]+")," ");

    if (m_closedAttemptIds.contains(attemptId)) {
        return {{"ok", false}, {"error", QStringLiteral("attempt already closed")}};
    }
    RingAttempt *attempt = attemptId.isEmpty() ? focusedAttempt() : findAttempt(attemptId);
    if (!attempt || !attempt->closedOutcome.isEmpty()) {
        return {{"ok", false}, {"error", QStringLiteral("there is no open attempt with that id")}};
    }
    if(jobRunning() && m_jobAttemptId==attempt->id)return {{"ok",false},{"error","Wait for or cancel the running job before closing."}};
    if (outcome != QLatin1String("pass") && outcome != QLatin1String("partial") && outcome != QLatin1String("fail")) {
        return {{"ok", false}, {"error", QStringLiteral("outcome must be pass, partial, or fail.")}};
    }
    // A check that never ran says nothing about the answer, so no outcome can be
    // recorded from it. Editing the answer clears this feedback and re-enables
    // recording; so does a later check that returns a real verdict.
    if (attempt->feedback.value("failureKind").toString() == QLatin1String("infra")
        && !attempt->feedback.value("verified").toBool()) {
        return {{"ok", false}, {"error", QStringLiteral("That check did not run. Check again, or save and leave without recording a result.")}};
    }

    QString error;
    if (attempt->closingOutcome.isEmpty()) {
        const bool machineCheck = attempt->exercise.value("answerKind") != "explain";
        if (machineCheck && attempt->feedback.value("verified").toBool()) {
            outcome = attempt->feedback.value("outcome").toString();
        } else if (machineCheck && outcome == "pass") {
            return {{"ok", false}, {"error", "Check your saved answer before recording a pass."}};
        } else if (!machineCheck && !attempt->checklistShown) {
            return {{"ok", false}, {"error", "Review the checklist before recording an outcome."}};
        }
        settleClock();
        attempt->paused = true;
        if (m_runningAttemptId == attempt->id) { m_runningAttemptId.clear(); m_attemptClock.invalidate(); m_activeRemainderMs = 0; }
        if (payload.contains("notes")) attempt->notes = notes;
        attempt->notes = attempt->notes.simplified();
        const ReviewLogEntry entry = buildLogEntry(*attempt, outcome);
        SessionRecord record = buildSessionRecord(*attempt, outcome);
        int nextNumber = 1;
        const auto sessions = m_sessionStore.loadSessions(&error);
        if (!error.isEmpty()) return {{"ok", false}, {"error", error}};
        for (const SessionRecord &previous : sessions) {
            if (previous.date == record.date) nextNumber = qMax(nextNumber, previous.sessionNumber + 1);
        }
        QSet<QString> reserved;
        const QString dateSuffix = record.date.toString("dd-MM-yyyy") + QStringLiteral(".json");
        const QDir sessionDir(QDir(m_repoRoot).filePath("Review sessions"));
        for (const QString &name : sessionDir.entryList({QStringLiteral("session*-%1").arg(dateSuffix)}, QDir::Files)) reserved.insert(name);
        for (const RingAttempt &other : m_attempts) {
            if (other.id != attempt->id && !other.closingOutcome.isEmpty() && other.sessionFile.endsWith(dateSuffix)) reserved.insert(other.sessionFile);
        }
        while (reserved.contains(QStringLiteral("session%1-%2").arg(nextNumber).arg(dateSuffix))) ++nextNumber;
        record.sessionNumber = nextNumber;
        attempt->sessionFile = QStringLiteral("session%1-%2.json").arg(nextNumber).arg(record.date.toString("dd-MM-yyyy"));
        attempt->closingOutcome = outcome;
        attempt->closingSession = sessionRecordToJson(record);
        attempt->closingLog = AttemptLog::renderEntry(entry);
        attempt->closingSummary = {{"outcome", outcome}, {"verified", attempt->feedback.value("verified")},
            {"nextReview", entry.nextReview}, {"status", entry.status}};
        attempt->updatedAt = QDateTime::currentDateTime();
    }
    // Freeze both outputs before writing either. A retry reuses the same date,
    // session and log block, including after an interrupted app restart.
    if (!persistAttempts(&error)) return {{"ok", false}, {"error", error}};
    const QString sessionPath = QDir(m_repoRoot).filePath("Review sessions/" + attempt->sessionFile);
    if (!attempt->sessionWritten) {
        QFile existing(sessionPath);
        if (existing.exists()) {
            if (!existing.open(QIODevice::ReadOnly) || QJsonDocument::fromJson(existing.readAll()).object() != attempt->closingSession) {
                return {{"ok", false}, {"error", "The saved session conflicts with this result. Your draft has been kept."}};
            }
        } else {
            // Use this attempt's frozen reservation. The legacy SessionStore
            // allocator would choose a new number and collide with a different
            // close that has reserved a name but not written it yet.
            QSaveFile sessionFile(sessionPath);
            const QByteArray bytes = QJsonDocument(attempt->closingSession).toJson(QJsonDocument::Indented);
            if (!sessionFile.open(QIODevice::WriteOnly)
                || sessionFile.write(bytes) != bytes.size() || !sessionFile.commit()) {
                return {{"ok", false}, {"error", "Could not save this session. Your result is kept for retry."}};
            }
        }
        attempt->sessionWritten = true;
        if (!persistAttempts(&error)) return {{"ok", false}, {"error", error}};
    }
    if (!attempt->logWritten) {
        if (!m_attemptLog.appendBlock(attempt->closingLog, attempt->id, &error)) return {{"ok", false}, {"error", error}};
        attempt->logWritten = true;
        if (!persistAttempts(&error)) return {{"ok", false}, {"error", error}};
    }
    attempt->closedOutcome = attempt->closingOutcome;
    attempt->updatedAt = QDateTime::currentDateTime();
    if (!persistAttempts(&error)) {
        attempt->closedOutcome.clear();
        return {{"ok", false}, {"error", error}};
    }
    m_closedAttemptIds << attempt->id;
    const QString sessionFile = attempt->sessionFile;
    const QString closingLog = attempt->closingLog;
    const QVariantMap closingSummary = attempt->closingSummary;
    for (int index = 0; index < m_attempts.size(); ++index) {
        if (m_attempts.at(index).id == attempt->id) { m_attempts.removeAt(index); break; }
    }
    QString cleanupError;
    if (!persistAttempts(&cleanupError)) qWarning().noquote() << "Could not drop the closed attempt:" << cleanupError;
    return {{"ok", true}, {"sessionFile", sessionFile},
        {"reviewLogEntry", closingLog}, {"summary", closingSummary}};
}

// Removing an unfinished attempt writes no session record and no review-log
// entry: it only ends a draft the learner no longer wants. A result that is
// mid-save must finish first, so a discard can never erase evidence.
QVariantMap WebBridge::ringDiscard(const QVariantMap &payload)
{
    if (!m_attemptsError.isEmpty()) return {{"ok", false}, {"error", m_attemptsError}};
    const QString attemptId = payload.value("attemptId").toString();
    RingAttempt *attempt = findAttempt(attemptId);
    if (!attempt) {
        return {{"ok", false}, {"error", QStringLiteral("there is no open attempt with that id")}};
    }
    if (!attempt->closingOutcome.isEmpty()) {
        return {{"ok", false}, {"error", QStringLiteral("Finish saving this result before discarding it.")}};
    }
    if (!attempt->closedOutcome.isEmpty()) {
        return {{"ok", false}, {"error", QStringLiteral("attempt already closed")}};
    }
    settleClock();
    const QList<RingAttempt> previousAttempts = m_attempts;
    const QString previousRunningId = m_runningAttemptId;
    const bool previousClockValid = m_attemptClock.isValid();
    const qint64 previousRemainder = m_activeRemainderMs;
    if (m_runningAttemptId == attemptId) {
        m_runningAttemptId.clear();
        m_attemptClock.invalidate();
        m_activeRemainderMs = 0;
    }
    for (int index = 0; index < m_attempts.size(); ++index) {
        if (m_attempts.at(index).id == attemptId) { m_attempts.removeAt(index); break; }
    }
    QString error;
    if (!persistAttempts(&error)) {
        m_attempts = previousAttempts;
        m_runningAttemptId = previousRunningId;
        m_activeRemainderMs = previousRemainder;
        if (previousClockValid && !previousRunningId.isEmpty()) m_attemptClock.start();
        else m_attemptClock.invalidate();
        return {{"ok", false}, {"error", error}};
    }
    // A discarded attempt cannot own a running job: its reply would have no
    // attempt left to land in, and the single job slot would stay busy.
    if (jobRunning() && m_jobAttemptId == attemptId) {
        assistantCancel({{"jobId", m_job.value("jobId")}});
    }
    return {{"ok", true}, {"discardedId", attemptId}};
}

QVariantMap WebBridge::assistantAsk(const QVariantMap &payload)
{
    const QString text = payload.value("text").toString().trimmed();

    AssistantMode mode = AssistantMode::Learn;
    if (!AssistantHost::modeFromString(payload.value("mode").toString(), &mode)) {
        return {{"ok", false}, {"reply", QString()}, {"error", QStringLiteral("mode must be learn, practice, or mock.")}};
    }
    if (text.isEmpty()) {
        return {{"ok", false}, {"reply", QString()}, {"error", QStringLiteral("text is required.")}};
    }

    const bool explicitAttempt = payload.contains("attemptId");
    const QString requestedId = payload.value("attemptId").toString();
    RingAttempt *attempt = explicitAttempt ? findAttempt(requestedId) : focusedAttempt();
    if (explicitAttempt && (!attempt || !attempt->closedOutcome.isEmpty()))
        return {{"ok",false},{"reply",QString()},{"error","no open attempt with that id"}};
    const bool attemptOpen = attempt != nullptr;
    if (attemptOpen && !attempt->closingOutcome.isEmpty()) return {{"ok", false}, {"error", "Finish saving this result before asking for help."}};

    // The gate keys on the attempt's own mode, not on the mode the rail
    // declares. A mock interview holds help behind the Request help button,
    // so any ask arriving through the rail while one is open is refused,
    // whatever mode the request claims: leaving the ring view or a stale
    // second tab must not open an unrecorded help door.
    if (attemptOpen && attempt->mode == QStringLiteral("mock")) {
        return {{"ok", false},
                {"reply", QString()},
                {"error", QStringLiteral("Help during a mock interview goes through the Request help button, which records it.")}};
    }

    // Practice keeps the rail open, and asking there is assistance, whatever
    // mode the request claims: record it exactly as ring/help kind=hint does
    // before the assistant answers.
    if (attemptOpen) {
        if(jobRunning())return {{"ok",false},{"error","assistant is busy"}};

        const QString context=QStringLiteral("Current exercise: %1\nCode: %2\nAnswer: %3\nLearner question: %4").arg(attempt->prompt,attempt->exercise.value("code").toString(),attempt->answer,text);
        QVariantMap started=startCoachJob(context,AssistantMode::Practice,"coach",attempt->id);
        if(!started.value("ok").toBool())return started;
        ++attempt->hintCount;
        attempt->hints<<QStringLiteral("hint at %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
        attempt->assisted=true;
        attempt->updatedAt=QDateTime::currentDateTime();
        attempt->helpHistory.append(QVariantMap{{"kind","coach-request"},{"text",text}});
        QString error;if(!persistAttempts(&error)){m_assistantHost.cancel();m_job["state"]="error";m_job["error"]=error;return {{"ok",false},{"error",error}};}
        m_jobAttemptId=attempt->id;m_job["attempt"]=attemptToMap(*attempt);started["attempt"]=attemptToMap(*attempt);started["attemptId"]=attempt->id;return started;
    }

    return startCoachJob(text,mode,"coach");
}

QVariantMap WebBridge::assistantPayload()
{
    QVariantMap payload;
    QString errorMessage;
    payload["status"] = m_assistantHost.available(&errorMessage) ? QStringLiteral("ready") : QStringLiteral("error");
    payload["transport"] = QStringLiteral("opencode-run");
    payload["directory"] = m_assistantHost.directory();
    if (!errorMessage.isEmpty()) {
        payload["error"] = errorMessage;
    }
    return payload;
}

QVariantMap WebBridge::progressPayload(const QList<SessionRecord> &sessions)
{
    const QDate today = QDate::currentDate();

    QList<QDate> practiceDays;
    QDate lastSessionDate;
    for (const SessionRecord &session : sessions) {
        if (!session.date.isValid()) {
            continue;
        }
        practiceDays.append(session.date);
        if (!lastSessionDate.isValid() || session.date > lastSessionDate) {
            lastSessionDate = session.date;
        }
    }

    const QPair<int, int> streaks = Progress::streaks(practiceDays, today);

    QString logError;
    const QList<ReviewLogEntry> entries = m_attemptLog.entries(&logError);
    const DueReviews due = Progress::dueReviews(entries, today);

    const RoadmapInfo info = roadmap();

    QVariantMap payload;
    payload["currentStreak"] = streaks.first;
    payload["longestStreak"] = streaks.second;
    payload["lastSessionDate"] = lastSessionDate.isValid() ? lastSessionDate.toString(Qt::ISODate) : QString();
    payload["dueCount"] = due.count;
    payload["currentStage"] = info.currentStage;
    payload["stageName"] = info.stageNumber == 0 ? QStringLiteral("Starting point") : info.stageName;
    return payload;
}

QVariantMap WebBridge::queuePayload()
{
    QString logError;
    const QList<ReviewLogEntry> entries = m_attemptLog.entries(&logError);

    QueueInputs inputs;
    inputs.dueKeys = Progress::dueReviews(entries, QDate::currentDate()).keys;
    for (const ReviewLogEntry &entry : entries) {
        if (!entry.rung.isEmpty() && inputs.dueKeys.contains(entry.rung)) {
            inputs.dueKeys.insert(entry.id);
        }
    }

    QHash<QString, ReviewLogEntry> latestById;
    for (const ReviewLogEntry &entry : entries) {
        if (!entry.id.isEmpty()) {
            latestById[entry.id] = entry;
        }
    }
    for (auto it = latestById.constBegin(); it != latestById.constEnd(); ++it) {
        inputs.lastResult[it.key()] = it.value().result;
        inputs.lastEntryDate[it.key()] = QDate::fromString(it.value().date, Qt::ISODate);
    }

    const RoadmapInfo info = roadmap();
    inputs.stageNumber = info.stageNumber;
    inputs.stageName = info.stageName;
    inputs.anchorText = info.anchorText;
    inputs.anchors = info.anchors;

    QString errorMessage;
    const QList<QueueItem> items = m_bankQueue.rank(inputs, 4, &errorMessage);

    QVariantList next;
    for (int index = 1; index < items.size(); ++index) {
        next.append(queueItemToMap(items.at(index)));
    }

    QVariantMap payload;
    payload["top"] = items.isEmpty() ? QVariant() : queueItemToMap(items.first());
    payload["next"] = next;
    if (!errorMessage.isEmpty()) {
        payload["error"] = errorMessage;
    }
    return payload;
}

QVariantMap WebBridge::attemptToMap(const RingAttempt &attempt) const
{
    QVariantMap map;
    map["id"] = attempt.id;
    map["bankId"] = attempt.bankId;
    map["bank"] = attempt.bank;
    map["title"] = attempt.title;
    map["prompt"] = attempt.prompt;
    map["passCondition"] = attempt.passCondition;
    map["mode"] = attempt.mode;
    map["startedAt"] = attempt.startedAt.toString(Qt::ISODate);
    map["hintCount"] = attempt.hintCount;
    map["answerRevealed"] = attempt.answerRevealed;
    map["assisted"] = attempt.assisted;
    map["savingResult"] = !attempt.closingOutcome.isEmpty() && attempt.closedOutcome.isEmpty();
    map["running"] = !attempt.paused && !m_runningAttemptId.isEmpty() && attempt.id == m_runningAttemptId;
    map["closing"] = !attempt.closingOutcome.isEmpty();
    map["exercise"]=publicExercise(attempt.exercise, !attempt.feedback.isEmpty() || attempt.answerRevealed);
    map["answer"]=attempt.answer;map["notes"]=attempt.notes;map["coachDraft"]=attempt.coachDraft;map["helpHistory"]=attempt.helpHistory;map["paused"]=attempt.paused;map["durationSeconds"]=attempt.durationSeconds;map["remainingSeconds"]=attempt.remainingSeconds;map["elapsedSeconds"]=attempt.elapsedSeconds;map["feedback"]=attempt.feedback.isEmpty()?QVariant():QVariant(attempt.feedback);
    return map;
}

QVariantMap WebBridge::queueItemToMap(const QueueItem &item) const
{
    const bool hasModule = m_exerciseBank.hasModule(item.id);
    QVariantMap map;
    map["id"] = item.id;
    map["bank"] = item.bank;
    map["title"] = hasModule ? m_exerciseBank.moduleTitle(item.id) : item.title;
    map["prompt"] = item.prompt;
    map["passCondition"] = item.passCondition;
    map["status"] = item.status;
    map["reason"] = item.reason;
    map["reasonCategory"] = item.reasonCategory;
    map["reasonLabel"] = item.reasonLabel;
    map["answerKind"] = hasModule ? m_exerciseBank.answerKind(item.id) : QStringLiteral("explain");
    map["variantCount"] = hasModule ? m_exerciseBank.variantCount(item.id) : 0;
    if (hasModule) {
        map["summary"] = m_exerciseBank.moduleSummary(item.id);
    }
    return map;
}

RoadmapInfo WebBridge::roadmap()
{
    if (m_roadmapLoaded) {
        return m_roadmap;
    }

    QString errorMessage;
    if (Progress::loadRoadmap(m_repoRoot, &m_roadmap, &errorMessage)) {
        m_roadmapLoaded = true;
        return m_roadmap;
    }

    m_roadmap = RoadmapInfo();
    m_roadmap.error = errorMessage;
    return m_roadmap;
}

RingAttempt WebBridge::makeAttempt(const BankRow &row, const QString &mode)
{
    RingAttempt attempt;
    attempt.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    attempt.bankId = row.id;
    attempt.bank = row.bank;
    attempt.title = BankQueue::truncateTitle(row.prompt);
    attempt.prompt = row.prompt;
    attempt.passCondition = row.passCondition;
    attempt.difficulty = row.difficulty;
    attempt.mode = mode;
    attempt.rowMode = row.mode;
    attempt.rung = BankQueue::rungForRow(row.prompt, row.passCondition);
    attempt.startedAt = QDateTime::currentDateTime();
    attempt.paused = false;
    return attempt;
}

SessionRecord WebBridge::buildSessionRecord(const RingAttempt &attempt, const QString &outcome) const
{
    SessionRecord record;
    record.date = QDate::currentDate();
    record.startedAt = attempt.startedAt.isValid() ? attempt.startedAt : QDateTime::currentDateTime();
    record.endedAt = QDateTime::currentDateTime();
    record.elapsedSeconds = std::max(0, attempt.elapsedSeconds);

    record.config.modeName = attempt.mode == QLatin1String("mock") ? QStringLiteral("Mock Interview")
                                                                  : QStringLiteral("Bank Practice");
    record.config.presetName = attempt.bankId;
    record.config.questionCount = 1;
    record.config.timerMinutes = std::max(1, (record.elapsedSeconds + 59) / 60);
    record.config.difficultyFilter = attempt.difficulty.isEmpty() ? QStringLiteral("Any") : attempt.difficulty;
    record.config.selectedCategories = QStringList{attempt.bank};

    SessionQuestion question;
    question.question.title = attempt.title;
    question.question.slug = attempt.bankId;
    question.question.category = attempt.bank;
    question.question.difficulty = attempt.difficulty;
    question.question.solved = outcome == QLatin1String("pass");
    if (outcome == QLatin1String("pass")) {
        question.result = attempt.isIndependent() ? QStringLiteral("solved clean") : QStringLiteral("solved messy");
    } else if (outcome == QLatin1String("partial")) {
        question.result = QStringLiteral("partial");
    } else {
        question.result = QStringLiteral("failed");
    }
    record.questions.append(question);

    return record;
}

ReviewLogEntry WebBridge::buildLogEntry(const RingAttempt &attempt, const QString &outcome)
{
    const QDate today = QDate::currentDate();
    const ReviewPlan plan = m_attemptLog.planClose(attempt, outcome, today);
    const RoadmapInfo info = roadmap();

    ReviewLogEntry entry;
    entry.attemptId = attempt.id;
    entry.date = today.toString(Qt::ISODate);
    entry.id = attempt.bankId;
    entry.stage = info.ok ? info.label() : QStringLiteral("unmapped");
    entry.rung = attempt.rung;
    if (attempt.exercise.contains("moduleId") || m_exerciseBank.hasModule(attempt.bankId)) {
        entry.exercise = attempt.exercise.value("id").toString();
    }
    entry.mode = attempt.rowMode.isEmpty() ? QStringLiteral("code") : attempt.rowMode;
    entry.attempt = attempt.isIndependent() ? QStringLiteral("independent") : QStringLiteral("guided");
    entry.result = outcome;
    entry.hints = AttemptLog::hintsDescription(attempt);

    QString evidence = QStringLiteral("outcome %1; %2").arg(outcome,
        attempt.feedback.value("verified").toBool() ? attempt.feedback.value("summary").toString() : QStringLiteral("explicit self-review"));
    if (!attempt.notes.isEmpty()) {
        evidence += QStringLiteral("; notes: %1").arg(attempt.notes);
    } else {
        evidence += QStringLiteral("; no notes recorded");
    }
    QString answerEvidence=attempt.answer;
    answerEvidence.replace(QRegularExpression("[\\r\\n]+")," ");
    if(!answerEvidence.isEmpty())evidence+=QStringLiteral("; answer: %1").arg(answerEvidence.left(2000));
    entry.evidence = evidence + QStringLiteral("; attempt-id=%1").arg(attempt.id);

    entry.status = QStringLiteral("%1 -> %2").arg(plan.statusBefore, plan.statusAfter);
    entry.nextReview = plan.nextReview;
    return entry;
}

bool WebBridge::ensureCatalog(QString *errorMessage)
{
    if (m_catalogLoaded) {
        return true;
    }

    QString localError;
    if (!m_metadataCatalog.load(AppPaths::neetcodeListPath(m_repoRoot), AppPaths::leetcodeQuestionsPath(m_repoRoot), &localError)) {
        if (errorMessage) {
            *errorMessage = localError;
        }
        return false;
    }

    const QList<Question> scanned = m_repoScanner.scanSolvedQuestions(m_repoRoot, &localError);
    if (!localError.isEmpty()) {
        if (errorMessage) {
            *errorMessage = localError;
        }
        return false;
    }

    m_questions.clear();
    for (const Question &question : scanned) {
        m_questions.append(m_metadataCatalog.enrich(question));
    }

    std::sort(m_questions.begin(), m_questions.end(), [](const Question &left, const Question &right) {
        return left.title.toLower() < right.title.toLower();
    });

    QHash<QString, Question> solvedBySlug;
    for (const Question &question : scanned) {
        solvedBySlug.insert(question.slug, question);
    }

    m_fullCatalog.clear();
    for (const Question &metadata : m_metadataCatalog.allQuestions()) {
        Question question = metadata;
        const auto solvedIt = solvedBySlug.constFind(question.slug);
        if (solvedIt != solvedBySlug.constEnd()) {
            question.solved = true;
            question.repoPath = solvedIt->repoPath;
            question.submissionCount = solvedIt->submissionCount;
        } else {
            question.solved = false;
        }
        m_fullCatalog.append(question);
    }

    std::sort(m_fullCatalog.begin(), m_fullCatalog.end(), [](const Question &left, const Question &right) {
        return left.title.toLower() < right.title.toLower();
    });

    m_catalogLoaded = true;
    return true;
}

QVariantMap WebBridge::questionToMap(const Question &question) const
{
    return {{"title", question.title},
            {"slug", question.slug},
            {"category", question.category},
            {"difficulty", question.difficulty},
            {"neetcodeUrl", question.neetcodeUrl},
            {"leetcodeUrl", question.leetcodeUrl},
            {"repoPath", question.repoPath},
            {"submissionCount", question.submissionCount},
            {"solved", question.solved}};
}

QVariantList WebBridge::questionLibraryToList(const QList<Question> &questions) const
{
    QHash<QString, QList<Question>> grouped;
    for (const Question &question : questions) {
        grouped[question.category].append(question);
    }

    QStringList categories = grouped.keys();
    std::sort(categories.begin(), categories.end());

    QVariantList library;
    for (const QString &category : categories) {
        QList<Question> items = grouped.value(category);
        std::sort(items.begin(), items.end(), [](const Question &left, const Question &right) {
            return left.title.toLower() < right.title.toLower();
        });

        QVariantList questionItems;
        for (const Question &question : items) {
            questionItems.append(questionToMap(question));
        }

        QVariantMap categoryItem;
        categoryItem["category"] = category;
        categoryItem["count"] = items.size();
        categoryItem["questions"] = questionItems;
        library.append(categoryItem);
    }

    return library;
}

QVariantMap WebBridge::testConfigToMap(const TestConfig &config) const
{
    QVariantMap map;
    map["modeName"] = config.modeName;
    map["presetName"] = config.presetName;
    map["timerMinutes"] = config.timerMinutes;
    map["questionCount"] = config.questionCount;
    map["difficultyFilter"] = config.difficultyFilter;
    map["selectedCategories"] = config.selectedCategories;
    return map;
}

QVariantMap WebBridge::sessionToMap(const SessionRecord &record) const
{
    QVariantList questions;
    for (const SessionQuestion &question : record.questions) {
        QVariantMap map = questionToMap(question.question);
        map["result"] = question.result;
        questions.append(map);
    }

    QVariantMap map;
    map["fileName"] = record.fileName;
    map["sessionNumber"] = record.sessionNumber;
    map["date"] = record.date.toString("dd-MM-yyyy");
    map["startedAt"] = record.startedAt.toString(Qt::ISODate);
    map["endedAt"] = record.endedAt.toString(Qt::ISODate);
    map["elapsedSeconds"] = record.elapsedSeconds;
    map["modeName"] = record.config.modeName;
    map["timerMinutes"] = record.config.timerMinutes;
    map["questionCount"] = record.questions.size();
    map["summary"] = summarizeResults(record.questions);
    map["categories"] = record.config.selectedCategories;
    map["questions"] = questions;
    return map;
}

QVariantList WebBridge::sessionsToList(const QList<SessionRecord> &sessions) const
{
    const QList<ReviewLogEntry> entries = m_attemptLog.entries();
    QVariantList list;
    for (const SessionRecord &session : sessions) {
        QVariantMap map = sessionToMap(session);

        const QString modeName = session.config.modeName;
        const bool bankAttempt = modeName == QLatin1String("Bank Practice") || modeName == QLatin1String("Mock Interview");
        const int questionCount = session.questions.size();
        const QString countLabel = QStringLiteral("%1 · %2 question%3")
            .arg(modeName).arg(questionCount).arg(questionCount == 1 ? QString() : QStringLiteral("s"));

        // The stored title leads when a single-question session carries one
        // that is not just the identifier; otherwise the curated title for a
        // bank row, otherwise the mode and question count.
        QString title;
        if (questionCount == 1) {
            const SessionQuestion &sessionQuestion = session.questions.first();
            const QString stored = sessionQuestion.question.title.trimmed();
            const QString slug = sessionQuestion.question.slug.trimmed();
            if (!stored.isEmpty() && stored.compare(slug, Qt::CaseInsensitive) != 0) {
                title = stored;
            }
            if (title.isEmpty() && bankAttempt) {
                QVariantMap curated;
                if (m_exerciseBank.firstVariant(slug, &curated)) {
                    title = curated.value("title").toString();
                }
            }
        }
        if (title.isEmpty()) {
            title = countLabel;
        }
        map["displayTitle"] = title;
        map["isBankAttempt"] = bankAttempt;

        // Review-log evidence is linked only when one entry and one session
        // point at each other unambiguously: same row id, same date, and a
        // single-question bank attempt.
        QString evidenceExcerpt;
        QString assistanceSummary;
        if (bankAttempt && questionCount == 1) {
            const QString id = session.questions.first().question.slug;
            const QString date = session.date.toString(Qt::ISODate);
            ReviewLogEntry match;
            int matches = 0;
            for (const ReviewLogEntry &entry : entries) {
                if (entry.id.compare(id, Qt::CaseInsensitive) == 0 && entry.date == date) {
                    match = entry;
                    ++matches;
                }
            }
            if (matches == 1) {
                evidenceExcerpt = match.evidence;
                assistanceSummary = match.hints;
            }
        }
        map["evidenceExcerpt"] = evidenceExcerpt;
        map["assistanceSummary"] = assistanceSummary;

        list.append(map);
    }
    return list;
}

QVariantMap WebBridge::libraryPayload()
{
    QVariantList problems;
    int solvedCount = 0;
    for (const Question &question : m_fullCatalog) {
        if (problems.size() >= 200) break;
        if (question.solved) ++solvedCount;
        problems.append(QVariantMap{
            {"slug", question.slug}, {"title", question.title}, {"category", question.category},
            {"difficulty", question.difficulty}, {"solved", question.solved},
            {"submissionCount", question.submissionCount},
            {"neetcodeUrl", question.neetcodeUrl}, {"leetcodeUrl", question.leetcodeUrl}});
    }

    QString rowError;
    QList<BankRow> rows = m_bankQueue.rows(&rowError);
    QString reviewError;
    const auto reviewEntries = m_attemptLog.entries(&reviewError);
    QHash<QString, QString> reviewStatuses;
    for (const ReviewLogEntry &entry : reviewEntries) if (!entry.id.isEmpty()) reviewStatuses[entry.id] = entry.statusAfter();
    for (BankRow &row : rows) if (reviewStatuses.contains(row.id)) row.status = reviewStatuses.value(row.id);
    QVariantList banks;
    for (const BankRow &row : rows) {
        if (banks.size() >= 400) break;
        const bool hasModule = m_exerciseBank.hasModule(row.id);
        banks.append(QVariantMap{
            {"id", row.id}, {"bank", row.bank}, {"bankFile", row.bankFile},
            {"mode", row.mode}, {"difficulty", row.difficulty},
            {"title", hasModule ? m_exerciseBank.moduleTitle(row.id) : QString()},
            {"prompt", row.prompt}, {"passCondition", row.passCondition},
            {"status", row.status}, {"deferred", row.deferred},
            {"variantCount", hasModule ? m_exerciseBank.variantCount(row.id) : 0},
            {"exerciseKind", hasModule ? m_exerciseBank.answerKind(row.id) : QString()}});
    }

    QVariantList lessons;
    QString lessonsError;
    QFile lessonIndex(QDir(m_repoRoot).filePath(QStringLiteral("practice/lessons/cpp/index.md")));
    if (!lessonIndex.open(QIODevice::ReadOnly)) {
        lessonsError = QStringLiteral("Could not read practice/lessons/cpp/index.md");
    } else {
        const QStringList lines = QString::fromUtf8(lessonIndex.readAll()).split(QLatin1Char('\n'));
        lessonIndex.close();
        const QRegularExpression entry(QStringLiteral("^\\s*\\d+\\.\\s+(C\\d{2})\\s+(.+?)\\s*$"));
        const QRegularExpression rungIds(QStringLiteral("`([A-Z]\\d+\\.\\d+)`"));
        const QRegularExpression rungHeading(QStringLiteral("^##\\s+Rung\\s+([A-Z]\\d+\\.\\d+)\\s*:\\s*(.+?)\\s*$"));
        for (const QString &line : lines) {
            const QRegularExpressionMatch match = entry.match(line);
            if (!match.hasMatch() || lessons.size() >= 40) continue;
            const QString id = match.captured(1);
            QString text = match.captured(2).trimmed();
            QStringList rungs;
            const QRegularExpressionMatch parentheses = QRegularExpression(QStringLiteral("\\(([^)]*)\\)\\s*$")).match(text);
            if (parentheses.hasMatch()) {
                auto idsIt = rungIds.globalMatch(parentheses.captured(1));
                while (idsIt.hasNext()) rungs << idsIt.next().captured(1);
                text = text.left(parentheses.capturedStart()).trimmed();
            }
            QHash<QString, QString> rungTitles;
            QFile lessonFile(QDir(m_repoRoot).filePath(QStringLiteral("practice/lessons/cpp/%1.md").arg(id)));
            if (lessonFile.open(QIODevice::ReadOnly)) {
                const QStringList lessonLines = QString::fromUtf8(lessonFile.readAll()).split(QLatin1Char('\n'));
                for (const QString &lessonLine : lessonLines) {
                    const QRegularExpressionMatch heading = rungHeading.match(lessonLine);
                    if (heading.hasMatch()) rungTitles.insert(heading.captured(1), heading.captured(2));
                }
                lessonFile.close();
            }
            QVariantList rungList;
            for (const QString &rung : rungs) rungList.append(QVariantMap{{"id", rung}, {"title", rungTitles.value(rung)}});
            lessons.append(QVariantMap{{"id", id}, {"title", text}, {"order", lessons.size() + 1},
                                       {"bankId", id}, {"rungs", rungList}});
        }
        if (lessons.isEmpty()) lessonsError = QStringLiteral("Could not parse any lessons from practice/lessons/cpp/index.md");
    }

    QVariantMap payload;
    payload["ok"] = rowError.isEmpty();
    if (!rowError.isEmpty()) payload["error"] = rowError;
    if (!lessonsError.isEmpty()) payload["lessonsError"] = lessonsError;
    payload["problems"] = problems;
    payload["banks"] = banks;
    payload["lessons"] = lessons;
    payload["counts"] = QVariantMap{{"problems", m_fullCatalog.size()}, {"solved", solvedCount},
                                    {"banks", rows.size()}, {"lessons", lessons.size()}};
    return payload;
}

QVariantList WebBridge::anchorRowsFor(const QString &anchors, const QList<BankRow> &rows) const
{
    QHash<QString, const BankRow *> byNormalizedId;
    for (const BankRow &row : rows) {
        QString normalized = row.id;
        normalized.remove(QLatin1Char('-'));
        byNormalizedId.insert(normalized.toUpper(), &row);
    }

    QStringList wanted;
    const QRegularExpression through(QStringLiteral("^([A-Z]+)-?(\\d+)\\s+through\\s+([A-Z]+)-?(\\d+)$"),
                                     QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression range(QStringLiteral("^([A-Z]+)-?(\\d+)\\s*-\\s*([A-Z]+)-?(\\d+)$"),
                                   QRegularExpression::CaseInsensitiveOption);
    for (QString token : anchors.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        token = token.trimmed();
        QRegularExpressionMatch match = through.match(token);
        if (!match.hasMatch()) match = range.match(token);
        if (!match.hasMatch()) continue;  // "NeetCode 150", "Mixed active banks"
        const QString startPrefix = match.captured(1);
        const QString endPrefix = match.captured(3);
        if (startPrefix.compare(endPrefix, Qt::CaseInsensitive) != 0) continue;
        const int start = match.captured(2).toInt();
        const int end = match.captured(4).toInt();
        const int width = match.captured(2).size();
        if (end < start || end - start > 200) continue;
        for (int number = start; number <= end; ++number) {
            const QString candidate = startPrefix + QString::number(number).rightJustified(width, QLatin1Char('0'));
            if (!wanted.contains(candidate.toUpper())) wanted << candidate.toUpper();
        }
    }

    QVariantList result;
    for (const QString &candidate : wanted) {
        if (result.size() >= 60) break;
        const BankRow *row = byNormalizedId.value(candidate, nullptr);
        if (!row) continue;
        const bool hasModule = m_exerciseBank.hasModule(row->id);
        result.append(QVariantMap{
            {"id", row->id},
            {"title", hasModule ? m_exerciseBank.moduleTitle(row->id) : BankQueue::truncateTitle(row->prompt)},
            {"status", row->status}, {"mode", row->mode},
            {"variantCount", hasModule ? m_exerciseBank.variantCount(row->id) : 0},
            {"difficulty", row->difficulty}, {"deferred", row->deferred}});
    }
    return result;
}

TestConfig WebBridge::configFromMap(const QVariantMap &configMap, QString *errorMessage) const
{
    TestConfig config;
    const QString modeType = configMap.contains("modeType") ? configMap.value("modeType").toString() : QStringLiteral("custom");
    config.selectedCategories = toStringList(configMap.value("selectedCategories").toList());

    if (config.selectedCategories.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Choose at least one category before starting a test.");
        }
        return config;
    }

    if (modeType == "preset") {
        config.modeName = configMap.contains("presetName") ? configMap.value("presetName").toString() : QStringLiteral("Light Review");
        config.presetName = config.modeName;

        if (config.modeName == "Light Review") {
            config.timerMinutes = 15;
            config.questionCount = 1;
            config.difficultyFilter = "Mixed";
        } else if (config.modeName == "Standard Interview") {
            config.timerMinutes = 30;
            config.questionCount = 2;
            config.difficultyFilter = "Mixed";
        } else {
            config.modeName = "Brutal";
            config.presetName = "Brutal";
            config.timerMinutes = 45;
            config.questionCount = 3;
            config.difficultyFilter = "Mixed";
        }
        return config;
    }

    config.modeName = QStringLiteral("Custom");
    config.timerMinutes = std::max(1, configMap.contains("timerMinutes") ? configMap.value("timerMinutes").toInt() : 30);
    config.questionCount = std::max(1, configMap.contains("questionCount") ? configMap.value("questionCount").toInt() : 2);
    config.difficultyFilter = configMap.contains("difficultyFilter") ? configMap.value("difficultyFilter").toString() : QStringLiteral("Any");
    return config;
}

} // namespace Reviewer
