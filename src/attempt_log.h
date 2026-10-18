#pragma once

#include <QDate>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Reviewer {

// One open ring attempt. The app owns this record; the assistant never writes it.
struct RingAttempt {
    QString id;
    QString bankId;
    QString bank;
    QString title;
    QString prompt;
    QString passCondition;
    QString difficulty;
    QString mode;     // "practice" | "mock"
    QString rowMode;  // explain | code | debug | design | measure | defend
    QString rung;     // e.g. "C01.1"; empty when the row declares no rung
    QDateTime startedAt;
    int hintCount = 0;
    bool answerRevealed = false;
    bool assisted = false;
    QStringList hints;
    QString notes;
    bool sessionWritten = false;
    bool logWritten = false;
    QString sessionFile;
    QVariantMap exercise;
    QString answer;
    QString coachDraft;
    QVariantList helpHistory;
    bool paused = true;
    int durationSeconds = 720;
    int remainingSeconds = 720;
    int elapsedSeconds = 0;
    int elapsedMillisecondsRemainder = 0;
    QVariantMap feedback;
    bool checklistShown = false;
    QString closedOutcome;
    QString closingOutcome;
    QString closingLog;
    QVariantMap closingSummary;
    QJsonObject closingSession;

    bool isIndependent() const { return hintCount == 0 && !answerRevealed; }

    QJsonObject toJson() const;
    static RingAttempt fromJson(const QJsonObject &object);
};

// One `## YYYY-MM-DD - <id>` block from practice/review-log.md.
struct ReviewLogEntry {
    QString attemptId;
    QString date;
    QString id;
    QString stage;
    QString rung;
    QString mode;
    QString attempt;
    QString result;
    QString hints;
    QString evidence;
    QString status;
    QString nextReview;

    QString statusAfter() const;
};

// Status before and after the close, plus the next review date from the
// roadmap windows (practice/roadmap.md, "Review windows").
struct ReviewPlan {
    QString statusBefore;
    QString statusAfter;
    QString nextReview;
};

class AttemptLog {
public:
    explicit AttemptLog(QString repoRoot);

    QString reviewLogPath() const;
    QString activeAttemptPath() const;

    QList<ReviewLogEntry> entries(QString *errorMessage = nullptr) const;
    bool appendEntry(const ReviewLogEntry &entry, QString *errorMessage = nullptr) const;
    bool appendBlock(const QString &block, const QString &attemptId, QString *errorMessage = nullptr) const;

    ReviewPlan planClose(const RingAttempt &attempt, const QString &outcome, const QDate &today) const;

    bool saveActiveAttempt(const RingAttempt &attempt, QString *errorMessage = nullptr) const;
    bool loadActiveAttempt(RingAttempt *attempt, QString *errorMessage = nullptr) const;
    bool clearActiveAttempt(QString *errorMessage = nullptr) const;

    static QString renderEntry(const ReviewLogEntry &entry);
    static QString hintsDescription(const RingAttempt &attempt);

private:
    QString m_repoRoot;
};

} // namespace Reviewer
