#pragma once

#include <QDate>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace Reviewer {

// One row of practice/cs-bank.md or practice/banks/*.md.
struct BankRow {
    QString id;
    QString bank;           // section heading (cs-bank) or file title (banks/*)
    QString bankFile;       // file name without extension
    QString mode;           // explain | code | debug | design | measure | defend
    QString difficulty;     // foundation | intermediate | advanced (may be empty)
    QString prompt;
    QString passCondition;
    QString status;         // new | drilling | solid | deferred
    bool deferred = false;  // out of automatic selection (e.g. the AI/platform bank)
};

struct QueueInputs {
    QSet<QString> dueKeys;
    QHash<QString, QString> lastResult;   // row id -> last logged result
    QHash<QString, QDate> lastEntryDate;  // row id -> date of the last logged entry
    int stageNumber = -1;
    QString stageName;
    QString anchorText;
    QStringList anchors;
};

struct QueueItem {
    QString id;
    QString bank;
    QString title;         // truncated prompt
    QString prompt;
    QString passCondition;
    QString status;
    QString reason;        // names the roadmap rule that picked the row
    QString reasonCategory;  // due-review | drilling | stage-anchor | variety | new
    QString reasonLabel;     // human-readable selection reason
};

class BankQueue {
public:
    explicit BankQueue(QString repoRoot);

    QList<BankRow> rows(QString *errorMessage = nullptr) const;
    bool findRow(const QString &id, BankRow *row, QString *errorMessage = nullptr) const;

    // Selection priority from practice/roadmap.md, "Selection priority".
    QList<QueueItem> rank(const QueueInputs &inputs, int limit, QString *errorMessage = nullptr) const;

    static QString truncateTitle(const QString &prompt);
    static QString modeForRow(const QString &bank, const QString &prompt, const QString &passCondition);
    static QString rungForRow(const QString &prompt, const QString &passCondition);

private:
    QString m_repoRoot;
};

} // namespace Reviewer
