#include "assistant_host.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>
#include <QStandardPaths>
#include <QStringList>
#include <signal.h>
#include <unistd.h>

namespace Reviewer {

namespace {

constexpr int kDefaultTimeoutMs = 300000;

// The coach agent reads dojo state before it answers, which on the free model
// measured 80-121 s per prompt on this machine. A 120 s cap killed borderline
// asks, so the default bound is looser; DOJO_ASSISTANT_TIMEOUT_MS overrides it.
int timeoutMs()
{
    bool ok = false;
    const int fromEnvironment = qEnvironmentVariableIntValue("DOJO_ASSISTANT_TIMEOUT_MS", &ok);
    if (ok && fromEnvironment >= 1000) {
        return fromEnvironment;
    }
    return kDefaultTimeoutMs;
}

// The coach agent's own model. Passing it explicitly keeps the transport on
// `opencode run` while bypassing the agent-level option bundle that the
// provider currently rejects (a 256k max_tokens request against a small
// credit balance). Override with DOJO_ASSISTANT_MODEL when needed.
const char *kDefaultModel = "opencode/deepseek-v4.1-flash-free";

QString resolveExecutable()
{
    const QString fromEnvironment = qEnvironmentVariable("DOJO_OPENCODE_BIN");
    if (!fromEnvironment.isEmpty() && QFileInfo(fromEnvironment).isExecutable()) {
        return fromEnvironment;
    }

    const QString fromPath = QStandardPaths::findExecutable(QStringLiteral("opencode"));
    if (!fromPath.isEmpty()) {
        return fromPath;
    }

    const QString home = QDir::homePath() + QStringLiteral("/.opencode/bin/opencode");
    if (QFileInfo(home).isExecutable()) {
        return home;
    }

    return {};
}

struct ParsedRun {
    QString reply;
    QString error;
    QString sessionId;
};

// `opencode run --format json` writes one JSON event per line. The reply text
// lives in `part.text` of `type: "text"` events; `sessionID` is meaningful on
// every event line.
ParsedRun parseEvents(const QByteArray &stdout)
{
    ParsedRun parsed;
    QStringList replyParts;
    QString lastMessageId;

    const QList<QByteArray> lines = stdout.split('\n');
    for (const QByteArray &rawLine : lines) {
        const QByteArray line = rawLine.trimmed();
        if (line.isEmpty() || !line.startsWith('{')) {
            continue;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            continue;
        }

        const QJsonObject event = document.object();
        const QJsonObject part = event.value("part").toObject();

        const QString sessionId = event.value("sessionID").toString(part.value("sessionID").toString());
        if (!sessionId.isEmpty()) {
            parsed.sessionId = sessionId;
        }

        const QString type = event.value("type").toString();
        if (type == QLatin1String("error")) {
            const QJsonValue errorValue = event.value("error");
            QString message;
            if (errorValue.isObject()) {
                const QJsonObject errorObject = errorValue.toObject();
                message = errorObject.value("message").toString();
                if (message.isEmpty()) {
                    message = errorObject.value("type").toString();
                }
            } else {
                message = errorValue.toString();
            }
            if (!message.isEmpty()) {
                parsed.error = message;
            }
            continue;
        }

        if (type != QLatin1String("text") || part.value("type").toString() != QLatin1String("text")) {
            continue;
        }

        const QString text = part.value("text").toString();
        if (text.isEmpty()) {
            continue;
        }

        const QString messageId = part.value("messageID").toString();
        if (!replyParts.isEmpty() && !messageId.isEmpty() && messageId != lastMessageId) {
            replyParts << QStringLiteral("\n\n");
        }
        replyParts << text;
        lastMessageId = messageId;
    }

    parsed.reply = replyParts.join(QString()).trimmed();
    return parsed;
}

} // namespace

AssistantHost::AssistantHost(QString workingDirectory, QObject *parent)
    : m_directory(std::move(workingDirectory))
    , m_executable(resolveExecutable())
    , QObject(parent)
{
    const QString override = qEnvironmentVariable("DOJO_ASSISTANT_MODEL");
    m_model = override.isEmpty() ? QString::fromLatin1(kDefaultModel) : override;
    m_process = new QProcess(this);
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        AssistantResult result;
        result.error = QStringLiteral("The assistant timed out.");
        finish(result);
        if (m_process->state() != QProcess::NotRunning) {
            const qint64 pid = m_process->processId();
            if (pid > 0) ::kill(-static_cast<pid_t>(pid), SIGKILL);
            m_process->kill();
        }
    });
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this] { m_stdout += m_process->readAllStandardOutput(); });
    connect(m_process, &QProcess::readyReadStandardError, this, [this] { m_stderr += m_process->readAllStandardError(); });
    const auto outputOverflow = [this] {
        if (m_stdout.size() + m_stderr.size() <= 2 * 1024 * 1024 || m_jobId.isEmpty()) return;
        AssistantResult result; result.error=QStringLiteral("Assistant output exceeded the 2 MiB limit."); finish(result);
        const qint64 pid=m_process->processId(); if(pid>0)::kill(-static_cast<pid_t>(pid),SIGKILL); m_process->kill();
    };
    connect(m_process, &QProcess::readyReadStandardOutput, this, outputOverflow);
    connect(m_process, &QProcess::readyReadStandardError, this, outputOverflow);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || m_jobId.isEmpty()) return;
        AssistantResult result; result.error=QStringLiteral("Could not start assistant: %1").arg(m_process->errorString()); finish(result);
    });
    connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus) {
        if (m_jobId.isEmpty()) return;
        m_timeout.stop();
        m_stdout += m_process->readAllStandardOutput();
        m_stderr += m_process->readAllStandardError();
        const ParsedRun parsed = parseEvents(m_stdout);
        if (!parsed.sessionId.isEmpty()) m_sessions[m_contextKey] = parsed.sessionId;
        AssistantResult result;
        result.reply = parsed.reply;
        result.ok = !parsed.reply.isEmpty() && code == 0;
        if (!result.ok) result.error = !parsed.error.isEmpty() ? parsed.error : QString::fromUtf8(m_stderr).trimmed();
        finish(result);
    });
}

AssistantHost::~AssistantHost()
{
    m_timeout.stop();
    if (m_process && m_process->state()!=QProcess::NotRunning) {
        const qint64 pid=m_process->processId(); if(pid>0)::kill(-static_cast<pid_t>(pid),SIGKILL);
        m_process->kill();
    }
}

bool AssistantHost::startAsk(const QString &text, AssistantMode mode, const QString &jobId)
{ return start(modeTemplate(mode, text.trimmed()), jobId); }

bool AssistantHost::startHelp(const AssistantHelpRequest &request, const QString &jobId)
{ return start(helpTemplate(request), jobId); }

bool AssistantHost::start(const QString &prompt, const QString &jobId)
{
    if (m_process->state() != QProcess::NotRunning || jobId.isEmpty() || !available()) return false;
    QStringList args{"run", "--format", "json"};
    const QString session=m_sessions.value(m_contextKey);
    if (!session.isEmpty()) args << "--session" << session;
    args << "--agent" << "coach" << "--model" << m_model << prompt;
    m_jobId = jobId; m_stdout.clear(); m_stderr.clear();
    m_finishing=false;
    m_process->setWorkingDirectory(m_directory);
    m_process->setStandardInputFile(QProcess::nullDevice());
    m_process->setChildProcessModifier([] { ::setpgid(0,0); });
    m_process->start(m_executable, args);
    m_timeout.start(timeoutMs());
    return true;
}

void AssistantHost::cancel()
{
    m_timeout.stop();
    const QString id = m_jobId;
    if (id.isEmpty()) return;
    AssistantResult result; result.error = QStringLiteral("cancelled");
    finish(result);
    if (m_process->state() != QProcess::NotRunning) {
        const qint64 pid=m_process->processId(); if(pid>0)::kill(-static_cast<pid_t>(pid),SIGKILL);
        m_process->kill();
    }
}

void AssistantHost::setContextKey(const QString &key) { m_contextKey=key; }

void AssistantHost::finish(const AssistantResult &result)
{
    if (m_jobId.isEmpty() || m_finishing) return;
    m_finishing=true; m_timeout.stop(); const QString id=m_jobId; m_jobId.clear(); emit finished(id,result);
}

bool AssistantHost::available(QString *errorMessage) const
{
    if (!m_executable.isEmpty()) {
        return true;
    }

    if (errorMessage) {
        *errorMessage = QStringLiteral("The opencode CLI was not found on PATH.");
    }
    return false;
}

bool AssistantHost::modeFromString(const QString &value, AssistantMode *mode)
{
    const QString normalized = value.trimmed().toLower();
    if (normalized == QLatin1String("learn")) {
        *mode = AssistantMode::Learn;
        return true;
    }
    if (normalized == QLatin1String("practice")) {
        *mode = AssistantMode::Practice;
        return true;
    }
    if (normalized == QLatin1String("mock")) {
        *mode = AssistantMode::Mock;
        return true;
    }
    return false;
}

QString AssistantHost::modeTemplate(AssistantMode mode, const QString &text) const
{
    const QString style = QStringLiteral("Answer the actual question first, briefly. No readiness preamble, no unsolicited code execution. Expand only when asked.");
    switch (mode) {
    case AssistantMode::Learn:
        return QStringLiteral("Study mode question (never logged as practice). %1 %2").arg(style, text);
    case AssistantMode::Practice:
        return QStringLiteral("Practice-mode help for the current attempt. %1 Hints without the full solution: %2").arg(style, text);
    case AssistantMode::Mock:
        return QStringLiteral("Mock interview follow-up. The candidate asked for help; %1 %2").arg(style, text);
    }
    return text;
}

QString AssistantHost::helpTemplate(const AssistantHelpRequest &request) const
{
    if (request.fullAnswer) {
        return QStringLiteral("Ring attempt help for bank row %1. Prompt: %2 Pass condition: %3 "
                              "The learner asked to see the answer: give the full solution with complete code and explain it.")
            .arg(request.bankId, request.prompt, request.passCondition);
    }

    return QStringLiteral("Ring attempt help for bank row %1. Prompt: %2 Pass condition: %3 "
                          "The learner asked for a hint: point at the idea, the invariant, or the shape of the solution. "
                          "Do not hand over the full solution or complete code.")
        .arg(request.bankId, request.prompt, request.passCondition);
}

} // namespace Reviewer
