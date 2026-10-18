#include "progress.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

#include <algorithm>

namespace Reviewer {

namespace {

QDate parseIsoDate(const QString &value)
{
    return QDate::fromString(value.trimmed(), Qt::ISODate);
}

const QRegularExpression &stageNumberExpression()
{
    static const QRegularExpression expression(QStringLiteral("^(\\d+)"));
    return expression;
}

const QRegularExpression &stageDetailHeadingExpression()
{
    static const QRegularExpression expression(QStringLiteral("^###\\s+Stage\\s+(\\d+)\\s*:"));
    return expression;
}

const QRegularExpression &rangeExpression()
{
    static const QRegularExpression expression(QStringLiteral("^([A-Z]+)(\\d+)\\s*-\\s*([A-Z]+)(\\d+)$"));
    return expression;
}

const QRegularExpression &plainIdExpression()
{
    static const QRegularExpression expression(QStringLiteral("^[A-Z]+-?\\d+[a-z]?$"));
    return expression;
}

QStringList expandAnchors(const QString &cell)
{
    QStringList anchors;
    const QStringList tokens = cell.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &rawToken : tokens) {
        const QString token = rawToken.trimmed();
        if (token.isEmpty()) {
            continue;
        }

        const QRegularExpressionMatch range = rangeExpression().match(token);
        if (range.hasMatch() && range.captured(1) == range.captured(3)) {
            const int start = range.captured(2).toInt();
            const int end = range.captured(4).toInt();
            const int width = range.captured(2).size();
            if (end >= start && end - start <= 200) {
                for (int number = start; number <= end; ++number) {
                    anchors << QStringLiteral("%1%2").arg(range.captured(1), QString::number(number).rightJustified(width, QLatin1Char('0')));
                }
            }
            continue;
        }

        if (plainIdExpression().match(token).hasMatch()) {
            anchors << token;
        }
    }
    return anchors;
}

} // namespace

QString Progress::stageLabel(const QString &currentStage, const QString &stageName)
{
    if (currentStage.isEmpty()) {
        return stageName;
    }

    const QRegularExpressionMatch match = stageNumberExpression().match(currentStage);
    if (!match.hasMatch()) {
        return stageName.isEmpty() ? currentStage : QStringLiteral("%1. %2").arg(currentStage, stageName);
    }

    if (stageName.isEmpty()) {
        return currentStage;
    }
    return QStringLiteral("%1. %2").arg(match.captured(1), stageName);
}

QString RoadmapInfo::label() const
{
    if (!ok) {
        return currentStage;
    }
    return Progress::stageLabel(currentStage, stageName);
}

bool Progress::loadRoadmap(const QString &repoRoot, RoadmapInfo *info, QString *errorMessage)
{
    if (!info) {
        return false;
    }

    const QString path = QDir(repoRoot).filePath(QStringLiteral("practice/roadmap.md"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not read %1").arg(path);
        }
        return false;
    }

    const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    file.close();

    RoadmapInfo parsed;
    bool inFrontmatter = false;
    bool frontmatterClosed = false;
    bool inStageMap = false;
    bool inStageDetails = false;
    int detailStage = -1;
    QStringList detailParagraphs;
    QStringList detailBuffer;

    const auto flushDetail = [&]() {
        if (detailStage >= 0) {
            if (!detailBuffer.isEmpty()) {
                detailParagraphs << detailBuffer.join(QLatin1Char('\n'));
                detailBuffer.clear();
            }
            for (RoadmapStage &stage : parsed.stages) {
                if (stage.number == detailStage) {
                    stage.details = detailParagraphs.join(QStringLiteral("\n\n"));
                    break;
                }
            }
        }
        detailStage = -1;
        detailParagraphs.clear();
        detailBuffer.clear();
    };

    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();

        if (!frontmatterClosed) {
            if (trimmed == QLatin1String("---")) {
                if (!inFrontmatter) {
                    inFrontmatter = true;
                } else {
                    inFrontmatter = false;
                    frontmatterClosed = true;
                }
                continue;
            }
            if (inFrontmatter && trimmed.startsWith(QLatin1String("current_stage:"))) {
                parsed.currentStage = trimmed.section(QLatin1Char(':'), 1).trimmed();
            }
            continue;
        }

        // Level calibration qualifies the stage 0 gate; the sentence is the
        // field value, so it is normalized to plain prose here.
        if (parsed.calibrationPrerequisite.isEmpty()) {
            const int marker = trimmed.indexOf(QLatin1String("Level calibration"));
            if (marker >= 0) {
                QString text = trimmed.mid(marker);
                const int boldEnd = text.indexOf(QLatin1String(":**"));
                if (boldEnd >= 0) {
                    text = text.mid(boldEnd + 3);
                } else {
                    const int colon = text.indexOf(QLatin1Char(':'));
                    if (colon >= 0) {
                        text = text.mid(colon + 1);
                    }
                }
                text = text.trimmed();
                text.remove(QLatin1Char('`'));
                const int sentenceEnd = text.indexOf(QLatin1String(". "));
                if (sentenceEnd >= 0) {
                    text = text.left(sentenceEnd + 1);
                }
                if (!text.isEmpty() && text.at(0).isLower()) {
                    text[0] = text.at(0).toUpper();
                }
                parsed.calibrationPrerequisite = text;
            }
        }

        // The `solid` row-status bullet is the roadmap's own wording of the rule.
        if (parsed.solidRuleSummary.isEmpty()) {
            const int marker = trimmed.indexOf(QLatin1String("`solid`:"));
            if (marker >= 0) {
                parsed.solidRuleSummary = trimmed.mid(marker + 8).trimmed();
            }
        }

        if (trimmed == QLatin1String("## Stage map")) {
            flushDetail();
            inStageMap = true;
            inStageDetails = false;
            continue;
        }
        if (trimmed == QLatin1String("## Stage details")) {
            inStageMap = false;
            inStageDetails = true;
            continue;
        }
        if (trimmed.startsWith(QLatin1String("## "))) {
            flushDetail();
            inStageMap = false;
            inStageDetails = false;
            continue;
        }

        if (inStageDetails) {
            const QRegularExpressionMatch heading = stageDetailHeadingExpression().match(trimmed);
            if (heading.hasMatch()) {
                flushDetail();
                detailStage = heading.captured(1).toInt();
                continue;
            }
            if (trimmed.startsWith(QLatin1String("### "))) {
                flushDetail();
                continue;
            }
            if (detailStage >= 0) {
                if (trimmed.isEmpty()) {
                    if (!detailBuffer.isEmpty()) {
                        detailParagraphs << detailBuffer.join(QLatin1Char('\n'));
                        detailBuffer.clear();
                    }
                } else {
                    detailBuffer << trimmed;
                }
            }
            continue;
        }

        if (!inStageMap || !trimmed.startsWith(QLatin1Char('|'))) {
            continue;
        }

        // `| Stage | Name | Anchor material | Ready gate | Default status |`
        const QStringList cells = trimmed.split(QLatin1Char('|'), Qt::SkipEmptyParts);
        if (cells.size() < 3) {
            continue;
        }

        const QString numberCell = cells.at(0).trimmed();
        if (numberCell.isEmpty() || !numberCell.at(0).isDigit()) {
            continue;
        }

        RoadmapStage stage;
        stage.number = numberCell.toInt();
        stage.name = cells.at(1).trimmed();
        stage.anchors = cells.at(2).trimmed();
        if (cells.size() > 3) {
            stage.readyGate = cells.at(3).trimmed();
        }
        if (cells.size() > 4) {
            stage.defaultStatus = cells.at(4).trimmed();
        }
        parsed.stages.append(stage);
    }
    flushDetail();

    if (parsed.currentStage.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("%1 has no current_stage in its frontmatter").arg(path);
        }
        return false;
    }

    // Match the stage-map row to the frontmatter's stage number. Falling back to
    // the first row keeps a hand-edited current_stage usable when it carries no
    // leading number.
    int wantedStage = -1;
    const QRegularExpressionMatch stageMatch = stageNumberExpression().match(parsed.currentStage);
    if (stageMatch.hasMatch()) {
        wantedStage = stageMatch.captured(1).toInt();
    } else if (!parsed.stages.isEmpty()) {
        wantedStage = parsed.stages.first().number;
    }
    parsed.stageNumber = wantedStage;
    for (const RoadmapStage &stage : parsed.stages) {
        if (stage.number == wantedStage) {
            parsed.stageName = stage.name;
            parsed.anchorText = stage.anchors;
            parsed.anchors = expandAnchors(stage.anchors);
            break;
        }
    }

    parsed.ok = true;
    *info = parsed;
    return true;
}

QPair<int, int> Progress::streaks(const QList<QDate> &practiceDays, const QDate &today)
{
    QList<QDate> days;
    for (const QDate &day : practiceDays) {
        if (day.isValid()) {
            days.append(day);
        }
    }
    if (days.isEmpty()) {
        return {0, 0};
    }

    std::sort(days.begin(), days.end());
    days.erase(std::unique(days.begin(), days.end()), days.end());

    int longest = 1;
    int current = 1;
    for (int index = 1; index < days.size(); ++index) {
        if (days.at(index - 1).daysTo(days.at(index)) == 1) {
            ++current;
            longest = std::max(longest, current);
        } else {
            current = 1;
        }
    }

    if (days.last().daysTo(today) > 1) {
        return {0, longest};
    }
    return {current, longest};
}

DueReviews Progress::dueReviews(const QList<ReviewLogEntry> &entries, const QDate &today)
{
    DueReviews reviews;

    // The log is append-only, so the last block for an id (or rung id) is the
    // latest one. Track both keys so a due rung shows up on its parent row.
    QHash<QString, ReviewLogEntry> latestById;
    QHash<QString, ReviewLogEntry> latestByRung;
    QStringList idOrder;
    QStringList rungOrder;

    for (const ReviewLogEntry &entry : entries) {
        if (!entry.id.isEmpty()) {
            if (!latestById.contains(entry.id)) {
                idOrder << entry.id;
            }
            latestById[entry.id] = entry;
        }

        if (!entry.rung.isEmpty() && entry.rung != QLatin1String("n/a")) {
            if (!latestByRung.contains(entry.rung)) {
                rungOrder << entry.rung;
            }
            latestByRung[entry.rung] = entry;
        }
    }

    const auto isDue = [&today](const ReviewLogEntry &entry) {
        const QString value = entry.nextReview.trimmed();
        if (value.isEmpty()) {
            return false;
        }

        QDate dueDate;
        if (value.compare(QLatin1String("30-day maintenance"), Qt::CaseInsensitive) == 0) {
            const QDate entryDate = parseIsoDate(entry.date);
            if (!entryDate.isValid()) {
                return false;
            }
            dueDate = entryDate.addDays(30);
        } else {
            dueDate = parseIsoDate(value);
        }

        return dueDate.isValid() && dueDate <= today;
    };

    for (const QString &id : idOrder) {
        const ReviewLogEntry &entry = latestById.value(id);
        if (!isDue(entry)) {
            continue;
        }
        reviews.keys.insert(id);
        if (!entry.rung.isEmpty() && entry.rung != QLatin1String("n/a")) {
            reviews.keys.insert(entry.rung);
            latestByRung.remove(entry.rung);
        }
        ++reviews.count;
    }

    for (const QString &rung : rungOrder) {
        const auto it = latestByRung.constFind(rung);
        if (it == latestByRung.constEnd()) {
            continue;
        }
        if (!isDue(it.value())) {
            continue;
        }
        reviews.keys.insert(rung);
        ++reviews.count;
    }

    return reviews;
}

} // namespace Reviewer
