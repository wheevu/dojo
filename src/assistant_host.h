#pragma once

#include <QString>
#include <QObject>
#include <QTimer>
#include <QHash>
#include <QProcess>

namespace Reviewer {

enum class AssistantMode {
    Learn,
    Practice,
    Mock,
};

struct AssistantHelpRequest {
    QString bankId;
    QString prompt;
    QString passCondition;
    bool fullAnswer = false;
};

struct AssistantResult {
    bool ok = false;
    QString reply;
    QString error;
};

// Stateless per-prompt runner around `opencode run --format json`.
// One ask is one child process; no daemon, no token handling.
class AssistantHost : public QObject {
    Q_OBJECT
public:
    explicit AssistantHost(QString workingDirectory, QObject *parent = nullptr);
    ~AssistantHost() override;

    bool startAsk(const QString &text, AssistantMode mode, const QString &jobId);
    bool startHelp(const AssistantHelpRequest &request, const QString &jobId);
    void cancel();
    void setContextKey(const QString &key);
    bool available(QString *errorMessage = nullptr) const;

    QString directory() const { return m_directory; }

    static bool modeFromString(const QString &value, AssistantMode *mode);

signals:
    void finished(const QString &jobId, const Reviewer::AssistantResult &result);

private:
    bool start(const QString &prompt, const QString &jobId);
    QString modeTemplate(AssistantMode mode, const QString &text) const;
    QString helpTemplate(const AssistantHelpRequest &request) const;

    QString m_directory;
    QString m_executable;
    QString m_model;
    QHash<QString, QString> m_sessions;
    QString m_contextKey;
    QProcess *m_process = nullptr;
    bool m_finishing = false;
    void finish(const AssistantResult &result);
    QTimer m_timeout;
    QString m_jobId;
    QByteArray m_stdout;
    QByteArray m_stderr;
};

} // namespace Reviewer
