#pragma once

#include "attempt_log.h"

#include <QDate>
#include <QHash>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

namespace Reviewer {

// One row of the stage map in practice/roadmap.md.
struct RoadmapStage {
    int number = -1;
    QString name;
    QString anchors;        // anchor cell, e.g. "D01-D05"
    QString readyGate;      // Ready gate column
    QString defaultStatus;  // Current | Next | Locked | Optional | Deferred
    QString details;        // prose paragraphs under "## Stage details", joined with a blank line
};

struct RoadmapInfo {
    bool ok = false;
    QString error;
    QString currentStage;  // frontmatter value, e.g. "0-diagnostic"
    int stageNumber = -1;
    QString stageName;     // stage map name, e.g. "Diagnostic"
    QString anchorText;    // stage map anchor cell, e.g. "D01-D05"
    QStringList anchors;   // expanded anchor ids, e.g. {"D01", ..., "D05"}
    QList<RoadmapStage> stages;         // every row of the stage map, in file order
    QString calibrationPrerequisite;    // level-calibration sentence, empty when the file lacks it
    QString solidRuleSummary;           // text of the `solid:` row-status bullet, empty when absent

    QString label() const;
};

struct ProgressSnapshot {
    int currentStreak = 0;
    int longestStreak = 0;
    QString lastSessionDate;  // ISO yyyy-MM-dd, empty when nothing is recorded
    int dueCount = 0;
    QString currentStage;
    QString stageName;
};

// Careful, set-based progress: due keys and the streak math ported from
// scripts/progress.py.
struct DueReviews {
    QSet<QString> keys;  // row ids and rung ids whose latest entry is due
    int count = 0;       // number of due latest-entries
};

class Progress {
public:
    static bool loadRoadmap(const QString &repoRoot, RoadmapInfo *info, QString *errorMessage = nullptr);
    static QPair<int, int> streaks(const QList<QDate> &practiceDays, const QDate &today);
    static DueReviews dueReviews(const QList<ReviewLogEntry> &entries, const QDate &today);
    static QString stageLabel(const QString &currentStage, const QString &stageName);
};

} // namespace Reviewer
