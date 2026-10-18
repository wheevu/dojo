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
    , m_attemptLog(m_repoRoot)
{
    connect(&m_assistantHost, &AssistantHost::finished, this, &WebBridge::assistantFinished);
    auto *checkpoint = new QTimer(this);
    checkpoint->setInterval(1000);
    connect(checkpoint, &QTimer::timeout, this, [this] {
        if (!attemptIsOpen() || m_activeAttempt.paused || !m_activeAttempt.closingOutcome.isEmpty()) return;
        settleClock();
        QString error;
        if (!persistAttempt(&error)) qWarning().noquote() << "Could not checkpoint practice time:" << error;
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
    // An attempt that was still open when the app exited comes back so
    // GET /api/ring/status can report it after a restart.
    RingAttempt restored;
    QString restoreError;
    if (m_attemptLog.loadActiveAttempt(&restored, &restoreError)) {
        restored.paused = true;
        m_activeAttempt = restored;
        m_activeRemainderMs=restored.elapsedMillisecondsRemainder;
    }
}

WebBridge::~WebBridge()
{
    if (attemptIsOpen() && m_activeAttempt.closingOutcome.isEmpty()) {
        settleClock();
        m_activeAttempt.paused = true;
        QString error;
        if (!persistAttempt(&error)) qWarning().noquote() << "Could not save practice on exit:" << error;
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
            {"gateEvaluated", false}});
    }
    payload["roadmap"] = roadmapItems;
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
    QString error;
    if(attemptIsOpen() && !settleClock()) return {{"ok",false},{"error","Could not snapshot active timer."}};
    if(attemptIsOpen() && !persistAttempt(&error)) return {{"ok",false},{"error",error}};
    QVariantMap response;
    response["ok"] = true;
    response["attempt"] = (m_activeAttempt.id.isEmpty() || !m_activeAttempt.closedOutcome.isEmpty()) ? QVariant() : attemptToMap(m_activeAttempt);
    return response;
}

bool WebBridge::loadExercise(const QString &id, QVariantMap *exercise, QString *error) const
{
    QFile file(QDir(m_repoRoot).filePath("practice/exercises.json"));
    if (!file.open(QIODevice::ReadOnly)) { if(error)*error="Could not read practice/exercises.json"; return false; }
    const auto doc=QJsonDocument::fromJson(file.readAll());
    for (const auto &v: doc.object().value("exercises").toArray()) {
        auto e=v.toObject().toVariantMap(); if(e.value("id").toString()==id){*exercise=e;return true;}
    }
    if(error)*error="No curated exercise for this row"; return false;
}

QVariantMap WebBridge::publicExercise(const QVariantMap &e, bool reveal) const
{
    QVariantMap out=e; if(!reveal){out.remove("expectedOutput");out.remove("explanation");} return out;
}

bool WebBridge::attemptIsOpen() const { return !m_activeAttempt.id.isEmpty() && m_activeAttempt.closedOutcome.isEmpty(); }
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
    if(!attemptIsOpen() || m_activeAttempt.id!=m_jobAttemptId)return;
    if(m_activeAttempt.answer!=m_job.value("checkedAnswer").toString())return;
    m_activeAttempt.feedback=feedback;
    QString saveError;
    if(!persistAttempt(&saveError))m_job["error"]=saveError;
}
bool WebBridge::persistAttempt(QString *error) { return m_attemptLog.saveActiveAttempt(m_activeAttempt,error); }
bool WebBridge::settleClock()
{
    if(m_activeAttempt.paused || !m_attemptClock.isValid()) return true;
    m_activeRemainderMs += m_attemptClock.elapsed();
    const int wholeSeconds=static_cast<int>(m_activeRemainderMs/1000);
    m_activeRemainderMs%=1000;
    m_activeAttempt.elapsedMillisecondsRemainder=static_cast<int>(m_activeRemainderMs);
    if(wholeSeconds>0){m_activeAttempt.elapsedSeconds+=wholeSeconds;m_activeAttempt.remainingSeconds=qMax(0,m_activeAttempt.remainingSeconds-wholeSeconds);}
    m_attemptClock.restart();
    return true;
}

bool WebBridge::startJudge(const QString &answer, QString *error)
{
    if(jobRunning()){if(error)*error="assistant is busy";return false;}
    QString executable=qEnvironmentVariable("DOJO_JUDGE_BIN");
    if(executable.isEmpty()){
        const QStringList candidates={"judge/build/judge","build/judge/judge"};
        for(const QString &candidate:candidates){const QString path=QDir(m_repoRoot).filePath(candidate);if(QFileInfo(path).isExecutable()){executable=path;break;}}
    }
    if(executable.isEmpty() || !QFileInfo(executable).isExecutable()){if(error)*error="Judge executable not found or not executable.";return false;}
    const QString fixture=m_activeAttempt.exercise.value("judgeProblem").toString();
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
    m_jobAttemptId=m_activeAttempt.id;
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
        const bool current=attemptIsOpen() && m_activeAttempt.id==m_jobAttemptId && m_activeAttempt.answer==m_job.value("checkedAnswer").toString();
        if(current){
            m_activeAttempt.feedback=feedback;
            m_job["feedback"]=feedback;
            QString saveError;if(!persistAttempt(&saveError)){m_job["state"]="error";m_job["error"]=saveError;process->deleteLater();return;}
            m_job["attempt"]=attemptToMap(m_activeAttempt);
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
    if(!attemptIsOpen() || p.value("attemptId").toString()!=m_activeAttempt.id)return {{"ok",false},{"error","no open attempt with that id"}};
    if (!m_activeAttempt.closingOutcome.isEmpty()) return {{"ok", false}, {"error", "Finish saving this result before editing it."}};
    if(p.contains("answer") && p.value("answer").toString()!=m_activeAttempt.answer){m_activeAttempt.answer=p.value("answer").toString();m_activeAttempt.feedback.clear();m_activeAttempt.checklistShown=false;}
    if(p.contains("notes"))m_activeAttempt.notes=p.value("notes").toString();
    if(p.contains("coachDraft"))m_activeAttempt.coachDraft=p.value("coachDraft").toString();
    const bool wasPaused=m_activeAttempt.paused;
    const bool wantsPaused=p.contains("paused")?p.value("paused").toBool():wasPaused;
    if(wantsPaused && !wasPaused && jobRunning() && m_jobAttemptId==m_activeAttempt.id)assistantCancel({{"jobId",m_job.value("jobId")}});
    if(!wasPaused)settleClock();
    m_activeAttempt.paused=wantsPaused;
    if(wantsPaused)m_attemptClock.invalidate();
    else if(wasPaused)m_attemptClock.start();
    QString err; if(!persistAttempt(&err))return {{"ok",false},{"error",err}};
    return {{"ok",true},{"attempt",attemptToMap(m_activeAttempt)}};
}

QVariantMap WebBridge::ringCheck(const QVariantMap &p)
{
    if(!attemptIsOpen() || p.value("attemptId").toString()!=m_activeAttempt.id)return {{"ok",false},{"error","no open attempt with that id"}};
    if (!m_activeAttempt.closingOutcome.isEmpty()) return {{"ok", false}, {"error", "Finish saving this result before checking again."}};
    const QString answer=p.value("answer").toString();
    if(answer.trimmed().isEmpty())return {{"ok",false},{"error","answer is required"}};
    if(answer.toUtf8().size()>256*1024)return {{"ok",false},{"error","answer exceeds the 256 KiB limit"}};
    if(jobRunning())return {{"ok",false},{"error","assistant is busy"}};
    settleClock();
    m_activeAttempt.answer=answer;
    m_activeAttempt.feedback.clear();
    m_activeAttempt.checklistShown=false;
    const QString kind=m_activeAttempt.exercise.value("answerKind").toString();
    if(kind=="code"){
        QString error;
        if(!startJudge(answer,&error)){
            m_job.clear();m_jobAttemptId.clear();
            // The check never started, so nothing about the answer was measured.
            // It becomes an infrastructure failure: the browser can offer Retry
            // check, and ringClose refuses an outcome that no check supports.
            const QVariantMap feedback{{"kind","error"},{"summary","Could not run this check. Try again."},
                {"details","The judge could not start on this machine."},{"diagnostics",error},
                {"verified",false},{"outcome","fail"},{"failureKind","infra"}};
            m_activeAttempt.feedback=feedback;
            QString saveError;
            if(!persistAttempt(&saveError))return {{"ok",false},{"error",saveError}};
            return {{"ok",true},{"attempt",attemptToMap(m_activeAttempt)},{"feedback",feedback}};
        }
        if(!persistAttempt(&error)){assistantCancel({{"jobId",m_job.value("jobId")}});return {{"ok",false},{"error",error}};}
        return {{"ok",true},{"jobId",m_job.value("jobId")},{"state","running"},{"attempt",attemptToMap(m_activeAttempt)}};
    }
    QVariantMap feedback;
    feedback["verified"]=false;feedback["outcome"]="partial";
    if(kind=="explain"){
        feedback["kind"]="self-review";feedback["summary"]="Compare your answer with this checklist.";
        feedback["checklist"]=m_activeAttempt.exercise.value("checklist");m_activeAttempt.checklistShown=true;
    }else if(kind=="output"){
        const QStringList expected=m_activeAttempt.exercise.value("expectedOutput").toString().simplified().split(' ',Qt::SkipEmptyParts);
        const QStringList actual=answer.simplified().split(' ',Qt::SkipEmptyParts);
        const bool correct=expected==actual;
        feedback["kind"]=correct?"correct":"incorrect";feedback["summary"]=correct?"Output matches.":"Output does not match.";
        feedback["verified"]=true;feedback["outcome"]=correct?"pass":"fail";
        feedback["expectedOutput"]=m_activeAttempt.exercise.value("expectedOutput");
        feedback["details"]=m_activeAttempt.exercise.value("explanation");
        if(!correct)m_activeAttempt.answerRevealed=true;
    }else return {{"ok",false},{"error","unsupported exercise answer kind"}};
    m_activeAttempt.feedback=feedback;
    QString error;if(!persistAttempt(&error))return {{"ok",false},{"error",error}};
    return {{"ok",true},{"attempt",attemptToMap(m_activeAttempt)},{"feedback",feedback}};
}

QVariantMap WebBridge::ringStart(const QVariantMap &payload)
{
    if (!m_activeAttempt.id.isEmpty() && m_activeAttempt.closedOutcome.isEmpty()) {
        return {{"ok", false}, {"error", QStringLiteral("An attempt is already open. Save and leave or close it first.")}};
    }
    const QString bankId = payload.value("bankId").toString().trimmed();
    const QString mode = payload.value("mode").toString().trimmed().toLower();

    if (mode != QLatin1String("practice") && mode != QLatin1String("mock")) {
        return {{"ok", false}, {"error", QStringLiteral("mode must be practice or mock.")}};
    }

    BankRow row;
    QString errorMessage;
    if (!m_bankQueue.findRow(bankId, &row, &errorMessage)) {
        return {{"ok", false}, {"error", QStringLiteral("Unknown bank row: %1").arg(bankId)}};
    }

    RingAttempt attempt = makeAttempt(row, mode);
    attempt.durationSeconds=qMax(1,payload.value("durationSeconds",720).toInt()); attempt.remainingSeconds=attempt.durationSeconds;
    QVariantMap exercise; QString exerciseError;
    if(loadExercise(bankId,&exercise,&exerciseError)) attempt.exercise=exercise;
    else {attempt.exercise={{"id",bankId},{"title",attempt.title},{"summary","Explanation and self-review only; this row has no curated exercise."},{"prompt",attempt.prompt},{"code",""},{"answerKind","explain"},{"starter",""},{"placeholder","Write your reasoning."},{"checklist",QVariantList{attempt.passCondition}}};}
    if(!attempt.exercise.value("title").toString().isEmpty())attempt.title=attempt.exercise.value("title").toString();
    attempt.answer = attempt.exercise.value("starter").toString();
    if (!m_attemptLog.saveActiveAttempt(attempt, &errorMessage)) {
        return {{"ok", false}, {"error", errorMessage}};
    }

    m_activeAttempt = attempt;
    m_activeAttempt.paused=false;
    m_activeRemainderMs=0;
    m_attemptClock.start();

    QVariantMap response;
    response["ok"] = true;
    response["attempt"] = attemptToMap(attempt);
    return response;
}

QVariantMap WebBridge::ringHelp(const QVariantMap &payload)
{
    const QString attemptId = payload.value("attemptId").toString();
    const QString kind = payload.value("kind").toString().trimmed().toLower();
    if (!m_activeAttempt.closingOutcome.isEmpty()) return {{"ok", false}, {"error", "Finish saving this result before asking for help."}};

    if (!attemptIsOpen() || (!attemptId.isEmpty() && attemptId != m_activeAttempt.id)) {
        if (m_closedAttemptIds.contains(attemptId)) {
            return {{"ok", false}, {"error", QStringLiteral("attempt already closed")}};
        }
        return {{"ok", false}, {"error", QStringLiteral("there is no open attempt with that id")}};
    }

    if (kind != QLatin1String("hint") && kind != QLatin1String("answer")) {
        return {{"ok", false}, {"error", QStringLiteral("kind must be hint or answer.")}};
    }
    const bool fixed=m_activeAttempt.exercise.contains(kind=="hint"?"hint":"explanation");
    if(!fixed && jobRunning())return {{"ok",false},{"error","assistant is busy"}};

    AssistantHelpRequest request;
    request.bankId = m_activeAttempt.bankId;
    request.prompt = m_activeAttempt.prompt;
    request.passCondition = m_activeAttempt.passCondition;
    request.fullAnswer = kind == QLatin1String("answer");

    QVariantMap question{{"kind",kind+"-request"},{"text",kind}};
    m_activeAttempt.helpHistory.append(question);
    if(fixed){
        QString reply = m_activeAttempt.exercise.value(kind == "hint" ? "hint" : "explanation").toString();
        if (kind == "answer" && m_activeAttempt.exercise.value("answerKind") == "output") {
            reply = QStringLiteral("Expected output:\n```text\n%1\n```\n\n%2")
                        .arg(m_activeAttempt.exercise.value("expectedOutput").toString(), reply);
        }
        const QString stamp=QDateTime::currentDateTime().toString(Qt::ISODate);
        if(kind=="hint"){++m_activeAttempt.hintCount;m_activeAttempt.hints<<QStringLiteral("hint at %1").arg(stamp);}else{m_activeAttempt.answerRevealed=true;m_activeAttempt.hints<<QStringLiteral("answer revealed at %1").arg(stamp);}
        m_activeAttempt.assisted=true;
        m_activeAttempt.helpHistory.append(QVariantMap{{"kind",kind+"-reply"},{"text",reply}});
        QString error; if(!persistAttempt(&error))return {{"ok",false},{"error",error}};
        return {{"ok",true},{"reply",reply},{"attempt",attemptToMap(m_activeAttempt)}};
    }
    const QString jid=QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_job={{"jobId",jid},{"purpose","coach"},{"state","running"},{"helpKind",kind}};
    m_jobAttemptId=m_activeAttempt.id;
    m_assistantHost.setContextKey(m_activeAttempt.id+":"+m_activeAttempt.mode);
    if(!m_assistantHost.startHelp(request,jid)){m_job.clear();m_jobAttemptId.clear();return {{"ok",false},{"error","Could not start assistant"}};}
    const QString stamp=QDateTime::currentDateTime().toString(Qt::ISODate);
    if(kind=="hint"){++m_activeAttempt.hintCount;m_activeAttempt.hints<<QStringLiteral("hint at %1").arg(stamp);}
    else {m_activeAttempt.answerRevealed=true;m_activeAttempt.hints<<QStringLiteral("answer revealed at %1").arg(stamp);}
    m_activeAttempt.assisted=true;
    QString error; if(!persistAttempt(&error)){m_assistantHost.cancel();m_job.clear();return {{"ok",false},{"error",error}};}
    m_job["attempt"]=attemptToMap(m_activeAttempt);
    return {{"ok",true},{"jobId",jid},{"state","running"},{"attempt",attemptToMap(m_activeAttempt)}};
}

QVariantMap WebBridge::startCoachJob(const QString &text, AssistantMode mode,const QString &purpose)
{
    if(jobRunning())return {{"ok",false},{"error","assistant is busy"}};
    const QString id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const bool associated=attemptIsOpen();
    m_job={{"jobId",id},{"purpose",purpose},{"state","running"}};
    m_jobAttemptId=associated?m_activeAttempt.id:QString();
    m_assistantHost.setContextKey(associated?m_activeAttempt.id+":"+m_activeAttempt.mode:QStringLiteral("free:%1").arg(static_cast<int>(mode)));
    if(!m_assistantHost.startAsk(text,mode,id)){m_job.clear();m_jobAttemptId.clear();return {{"ok",false},{"error","Could not start assistant"}};}
    return {{"ok",true},{"jobId",id},{"state","running"}};
}

void WebBridge::assistantFinished(const QString &id,const AssistantResult &result)
{
    if(m_job.value("jobId").toString()!=id || !jobRunning())return;
    const QString state=result.error==QLatin1String("cancelled")?QStringLiteral("cancelled"):(result.ok?QStringLiteral("done"):QStringLiteral("error"));
    m_job["state"]=state;m_job["reply"]=result.reply;if(!result.ok)m_job["error"]=result.error;
    if(!m_jobAttemptId.isEmpty() && attemptIsOpen() && m_activeAttempt.id==m_jobAttemptId){
        if(result.ok)m_activeAttempt.helpHistory.append(QVariantMap{{"kind","coach-reply"},{"text",result.reply}});
        m_job["attempt"]=attemptToMap(m_activeAttempt);
        QString error;if(!persistAttempt(&error)&&result.ok){m_job["state"]="error";m_job["error"]=error;}
    }
}
QVariantMap WebBridge::assistantJob(){if(m_job.isEmpty())return {{"ok",true},{"state","done"}};QVariantMap out=m_job;out["ok"]=true;return out;}
QVariantMap WebBridge::assistantCancel(const QVariantMap &payload)
{
    const QString id=payload.value("jobId").toString();
    if(m_job.value("jobId").toString()!=id || !jobRunning())return {{"ok",true},{"jobId",id},{"state","cancelled"}};
    m_job["state"]="cancelled";
    m_judgeTimeout.stop();
    m_assistantHost.cancel();
    if(m_judgeProcess && m_judgeProcess->state()!=QProcess::NotRunning){
        stopJudgeProcess();
    }
    const bool hasAttempt=attemptIsOpen() && m_activeAttempt.id==m_jobAttemptId;
    return {{"ok",true},{"jobId",id},{"state","cancelled"},{"attempt",hasAttempt?QVariant(attemptToMap(m_activeAttempt)):QVariant()}};
}

QVariantMap WebBridge::ringClose(const QVariantMap &payload)
{
    const QString attemptId = payload.value("attemptId").toString();
    QString outcome = payload.value("outcome").toString().trimmed().toLower();
    QString notes = payload.value("notes").toString().trimmed(); notes.replace(QRegularExpression("[\\r\\n]+")," ");

    if (m_closedAttemptIds.contains(attemptId)) {
        return {{"ok", false}, {"error", QStringLiteral("attempt already closed")}};
    }
    if(!m_activeAttempt.closedOutcome.isEmpty() && attemptId==m_activeAttempt.id)return {{"ok",false},{"error","attempt already closed"}};
    if (m_activeAttempt.id.isEmpty() || (!attemptId.isEmpty() && attemptId != m_activeAttempt.id)) {
        return {{"ok", false}, {"error", QStringLiteral("there is no open attempt with that id")}};
    }
    if(jobRunning() && m_jobAttemptId==m_activeAttempt.id)return {{"ok",false},{"error","Wait for or cancel the running job before closing."}};
    if (outcome != QLatin1String("pass") && outcome != QLatin1String("partial") && outcome != QLatin1String("fail")) {
        return {{"ok", false}, {"error", QStringLiteral("outcome must be pass, partial, or fail.")}};
    }
    // A check that never ran says nothing about the answer, so no outcome can be
    // recorded from it. Editing the answer clears this feedback and re-enables
    // recording; so does a later check that returns a real verdict.
    if (m_activeAttempt.feedback.value("failureKind").toString() == QLatin1String("infra")
        && !m_activeAttempt.feedback.value("verified").toBool()) {
        return {{"ok", false}, {"error", QStringLiteral("That check did not run. Check again, or save and leave without recording a result.")}};
    }

    QString error;
    if (m_activeAttempt.closingOutcome.isEmpty()) {
        const bool machineCheck = m_activeAttempt.exercise.value("answerKind") != "explain";
        if (machineCheck && m_activeAttempt.feedback.value("verified").toBool()) {
            outcome = m_activeAttempt.feedback.value("outcome").toString();
        } else if (machineCheck && outcome == "pass") {
            return {{"ok", false}, {"error", "Check your saved answer before recording a pass."}};
        } else if (!machineCheck && !m_activeAttempt.checklistShown) {
            return {{"ok", false}, {"error", "Review the checklist before recording an outcome."}};
        }
        settleClock();
        m_activeAttempt.paused = true;
        m_attemptClock.invalidate();
        if (payload.contains("notes")) m_activeAttempt.notes = notes;
        m_activeAttempt.notes = m_activeAttempt.notes.simplified();
        const ReviewLogEntry entry = buildLogEntry(m_activeAttempt, outcome);
        SessionRecord record = buildSessionRecord(m_activeAttempt, outcome);
        int nextNumber = 1;
        const auto sessions = m_sessionStore.loadSessions(&error);
        if (!error.isEmpty()) return {{"ok", false}, {"error", error}};
        for (const SessionRecord &previous : sessions) {
            if (previous.date == record.date) nextNumber = qMax(nextNumber, previous.sessionNumber + 1);
        }
        record.sessionNumber = nextNumber;
        m_activeAttempt.sessionFile = QStringLiteral("session%1-%2.json").arg(nextNumber).arg(record.date.toString("dd-MM-yyyy"));
        m_activeAttempt.closingOutcome = outcome;
        m_activeAttempt.closingSession = sessionRecordToJson(record);
        m_activeAttempt.closingLog = AttemptLog::renderEntry(entry);
        m_activeAttempt.closingSummary = {{"outcome", outcome}, {"verified", m_activeAttempt.feedback.value("verified")},
            {"nextReview", entry.nextReview}, {"status", entry.status}};
    }
    // Freeze both outputs before writing either. A retry reuses the same date,
    // session and log block, including after an interrupted app restart.
    if (!persistAttempt(&error)) return {{"ok", false}, {"error", error}};
    const QString sessionPath = QDir(m_repoRoot).filePath("Review sessions/" + m_activeAttempt.sessionFile);
    if (!m_activeAttempt.sessionWritten) {
        QFile existing(sessionPath);
        if (existing.exists()) {
            if (!existing.open(QIODevice::ReadOnly) || QJsonDocument::fromJson(existing.readAll()).object() != m_activeAttempt.closingSession) {
                return {{"ok", false}, {"error", "The saved session conflicts with this result. Your draft has been kept."}};
            }
        } else {
            SessionRecord record = sessionRecordFromJson(m_activeAttempt.closingSession);
            if (!m_sessionStore.saveSession(&record, &error)) return {{"ok", false}, {"error", error}};
            if (record.fileName != m_activeAttempt.sessionFile) {
                return {{"ok", false}, {"error", "Another session was saved at the same time. Your result has been kept for recovery."}};
            }
        }
        m_activeAttempt.sessionWritten = true;
        if (!persistAttempt(&error)) return {{"ok", false}, {"error", error}};
    }
    if (!m_activeAttempt.logWritten) {
        if (!m_attemptLog.appendBlock(m_activeAttempt.closingLog, attemptId, &error)) return {{"ok", false}, {"error", error}};
        m_activeAttempt.logWritten = true;
        if (!persistAttempt(&error)) return {{"ok", false}, {"error", error}};
    }
    m_activeAttempt.closedOutcome = m_activeAttempt.closingOutcome;
    if (!persistAttempt(&error)) {
        m_activeAttempt.closedOutcome.clear();
        return {{"ok", false}, {"error", error}};
    }
    m_closedAttemptIds << attemptId;
    return {{"ok", true}, {"sessionFile", m_activeAttempt.sessionFile},
        {"reviewLogEntry", m_activeAttempt.closingLog}, {"summary", m_activeAttempt.closingSummary}};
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

    const bool attemptOpen = attemptIsOpen();
    if (attemptOpen && !m_activeAttempt.closingOutcome.isEmpty()) return {{"ok", false}, {"error", "Finish saving this result before asking for help."}};

    // The gate keys on the attempt's own mode, not on the mode the rail
    // declares. A mock interview holds help behind the Request help button,
    // so any ask arriving through the rail while one is open is refused,
    // whatever mode the request claims: leaving the ring view or a stale
    // second tab must not open an unrecorded help door.
    if (attemptOpen && m_activeAttempt.mode == QStringLiteral("mock")) {
        return {{"ok", false},
                {"reply", QString()},
                {"error", QStringLiteral("Help during a mock interview goes through the Request help button, which records it.")}};
    }

    // Practice keeps the rail open, and asking there is assistance, whatever
    // mode the request claims: record it exactly as ring/help kind=hint does
    // before the assistant answers.
    if (attemptOpen) {
        if(jobRunning())return {{"ok",false},{"error","assistant is busy"}};

        const QString context=QStringLiteral("Current exercise: %1\nCode: %2\nAnswer: %3\nLearner question: %4").arg(m_activeAttempt.prompt,m_activeAttempt.exercise.value("code").toString(),m_activeAttempt.answer,text);
        QVariantMap started=startCoachJob(context,AssistantMode::Practice,"coach");
        if(!started.value("ok").toBool())return started;
        ++m_activeAttempt.hintCount;
        m_activeAttempt.hints<<QStringLiteral("hint at %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
        m_activeAttempt.assisted=true;
        m_activeAttempt.helpHistory.append(QVariantMap{{"kind","coach-request"},{"text",text}});
        QString error;if(!persistAttempt(&error)){m_assistantHost.cancel();m_job["state"]="error";m_job["error"]=error;return {{"ok",false},{"error",error}};}
        m_jobAttemptId=m_activeAttempt.id;m_job["attempt"]=attemptToMap(m_activeAttempt);started["attempt"]=attemptToMap(m_activeAttempt);return started;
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
    map["exercise"]=publicExercise(attempt.exercise, !attempt.feedback.isEmpty() || attempt.answerRevealed);
    map["answer"]=attempt.answer;map["notes"]=attempt.notes;map["coachDraft"]=attempt.coachDraft;map["helpHistory"]=attempt.helpHistory;map["paused"]=attempt.paused;map["durationSeconds"]=attempt.durationSeconds;map["remainingSeconds"]=attempt.remainingSeconds;map["elapsedSeconds"]=attempt.elapsedSeconds;map["feedback"]=attempt.feedback.isEmpty()?QVariant():QVariant(attempt.feedback);
    return map;
}

QVariantMap WebBridge::queueItemToMap(const QueueItem &item) const
{
    QVariantMap curated; QString ignored;
    const bool hasCurated=loadExercise(item.id,&curated,&ignored);
    QVariantMap map;
    map["id"] = item.id;
    map["bank"] = item.bank;
    map["title"] = hasCurated ? curated.value("title",item.title) : item.title;
    map["prompt"] = item.prompt;
    map["passCondition"] = item.passCondition;
    map["status"] = item.status;
    map["reason"] = item.reason;
    map["reasonCategory"] = item.reasonCategory;
    map["reasonLabel"] = item.reasonLabel;
    map["answerKind"] = hasCurated ? curated.value("answerKind").toString() : QStringLiteral("explain");
    if(hasCurated)map["summary"]=curated.value("summary");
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
                QVariantMap curated; QString ignored;
                if (loadExercise(slug, &curated, &ignored)) {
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
