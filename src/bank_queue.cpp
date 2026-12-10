#include "bank_queue.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

namespace Reviewer {

namespace {

const QRegularExpression &rowIdExpression()
{
    static const QRegularExpression expression(QStringLiteral("^[A-Z]{1,4}-?\\d{2,3}[a-z]?$"));
    return expression;
}

const QRegularExpression &rungExpression()
{
    static const QRegularExpression expression(QStringLiteral("`([A-Z]+\\d+\\.\\d+)`"));
    return expression;
}

QStringList splitCells(const QString &line)
{
    QStringList cells;
    const QStringList raw = line.split(QLatin1Char('|'));
    for (int index = 1; index < raw.size() - 1; ++index) {
        cells << raw.at(index).trimmed();
    }
    if (raw.size() < 3) {
        cells.clear();
    }
    return cells;
}

bool isStatus(const QString &value)
{
    const QString normalized = value.trimmed().toLower();
    return normalized == QLatin1String("new") || normalized == QLatin1String("drilling")
           || normalized == QLatin1String("solid") || normalized == QLatin1String("deferred");
}

QString normalizeStatus(const QString &value)
{
    const QString normalized = value.trimmed().toLower();
    return isStatus(normalized) ? normalized : QStringLiteral("new");
}

QString normalizeMode(const QString &value)
{
    const QString normalized = value.trimmed().toLower();
    static const QStringList known = {QStringLiteral("explain"), QStringLiteral("code"), QStringLiteral("debug"),
                                      QStringLiteral("design"),  QStringLiteral("measure"), QStringLiteral("defend")};
    return known.contains(normalized) ? normalized : QString();
}

bool containsAny(const QString &text, const QStringList &needles)
{
    for (const QString &needle : needles) {
        if (text.contains(needle)) {
            return true;
        }
    }
    return false;
}

struct IdParts {
    QString prefix;
    int number = 0;
    QString suffix;
};

IdParts splitId(const QString &id)
{
    static const QRegularExpression expression(QStringLiteral("^([A-Za-z]+)-?(\\d+)([a-z]?)$"));
    IdParts parts;
    const QRegularExpressionMatch match = expression.match(id);
    if (!match.hasMatch()) {
        parts.prefix = id;
        return parts;
    }
    parts.prefix = match.captured(1).toUpper();
    parts.number = match.captured(2).toInt();
    parts.suffix = match.captured(3).toLower();
    return parts;
}

QString normalizeId(const QString &id)
{
    QString value = id;
    value.remove(QLatin1Char('-'));
    return value.toUpper();
}

bool matchesAnchor(const QString &id, const QStringList &anchors)
{
    const QString normalized = normalizeId(id);
    for (const QString &anchor : anchors) {
        const QString normalizedAnchor = normalizeId(anchor);
        if (normalized == normalizedAnchor) {
            return true;
        }
        if (normalized.size() == normalizedAnchor.size() + 1 && normalized.startsWith(normalizedAnchor)
            && normalized.at(normalizedAnchor.size()).isLetter()) {
            return true;
        }
    }
    return false;
}

} // namespace

BankQueue::BankQueue(QString repoRoot)
    : m_repoRoot(std::move(repoRoot))
{
}

QString BankQueue::truncateTitle(const QString &prompt)
{
    QString text = prompt;
    text.remove(QLatin1Char('`'));
    text = text.simplified();

    constexpr int kLimit = 90;
    if (text.size() <= kLimit) {
        return text;
    }

    QString cut = text.left(kLimit);
    const int lastSpace = cut.lastIndexOf(QLatin1Char(' '));
    if (lastSpace > 40) {
        cut = cut.left(lastSpace);
    }
    return cut.trimmed() + QStringLiteral("...");
}

QString BankQueue::modeForRow(const QString &bank, const QString &prompt, const QString &passCondition)
{
    // practice/cs-bank.md rows carry no mode column, so derive one from the row
    // text; practice/banks/*.md rows keep the mode they declare.
    const QString text = (prompt + QLatin1Char(' ') + passCondition).toLower();
    if (bank.toLower().contains(QLatin1String("project defense"))) {
        return QStringLiteral("defend");
    }
    if (containsAny(text, {QStringLiteral("diagnose"), QStringLiteral("debug"), QStringLiteral("bisect"),
                           QStringLiteral("stack trace"), QStringLiteral("undefined behavior"),
                           QStringLiteral("undefined-behaviour"), QStringLiteral("gdb"), QStringLiteral("sanitizer"),
                           QStringLiteral("valgrind"), QStringLiteral("data race"), QStringLiteral("deadlock")})) {
        return QStringLiteral("debug");
    }
    if (containsAny(text, {QStringLiteral("implement"), QStringLiteral("solve one"), QStringLiteral("blank file"),
                           QStringLiteral("write a"), QStringLiteral("parse "), QStringLiteral("produce working code")})) {
        return QStringLiteral("code");
    }
    if (containsAny(text, {QStringLiteral("benchmark"), QStringLiteral("measure")})) {
        return QStringLiteral("measure");
    }
    if (containsAny(text, {QStringLiteral("choose"), QStringLiteral("compare"), QStringLiteral("state the"),
                           QStringLiteral("explain"), QStringLiteral("trace"), QStringLiteral("predict"),
                           QStringLiteral("draw")})) {
        return QStringLiteral("explain");
    }
    return QStringLiteral("code");
}

QString BankQueue::rungForRow(const QString &prompt, const QString &passCondition)
{
    const QRegularExpressionMatch match = rungExpression().match(prompt + QLatin1Char(' ') + passCondition);
    return match.hasMatch() ? match.captured(1) : QString();
}

QList<BankRow> BankQueue::rows(QString *errorMessage) const
{
    QList<BankRow> rows;

    // Compact raw-coding bank: section headings carry the bank name, rows are
    // `| ID | Prompt | Pass condition | Status |`. The D01/D01b/D01c rows sit in
    // the older shape with no Status cell, so a missing cell stays "new".
    const QString compactPath = QDir(m_repoRoot).filePath(QStringLiteral("practice/cs-bank.md"));
    QFile compactFile(compactPath);
    if (!compactFile.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not read %1").arg(compactPath);
        }
        return rows;
    }

    QString section;
    const QStringList compactLines = QString::fromUtf8(compactFile.readAll()).split(QLatin1Char('\n'));
    compactFile.close();

    for (const QString &line : compactLines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("### "))) {
            section = trimmed.mid(4).trimmed();
            continue;
        }
        if (!trimmed.startsWith(QLatin1Char('|'))) {
            continue;
        }

        const QStringList cells = splitCells(trimmed);
        if (cells.size() < 3) {
            continue;
        }

        const QString id = cells.at(0);
        if (!rowIdExpression().match(id).hasMatch()) {
            continue;
        }

        BankRow row;
        row.id = id;
        row.bank = section.isEmpty() ? QStringLiteral("Raw C++ and Linux") : section;
        row.bankFile = QStringLiteral("cs-bank");
        row.prompt = cells.at(1);
        row.passCondition = cells.at(2);
        row.status = (cells.size() >= 4 && isStatus(cells.at(3))) ? normalizeStatus(cells.at(3)) : QStringLiteral("new");
        row.mode = modeForRow(row.bank, row.prompt, row.passCondition);
        row.deferred = row.status == QLatin1String("deferred");
        rows.append(row);
    }

    // Full rows in practice/banks/*.md:
    // `| ID | Mode | Difficulty | Prompt | Pass condition | Source | Status |`
    const QDir banksDir(QDir(m_repoRoot).filePath(QStringLiteral("practice/banks")));
    const QFileInfoList bankFiles = banksDir.entryInfoList({QStringLiteral("*.md")}, QDir::Files, QDir::Name);
    for (const QFileInfo &bankInfo : bankFiles) {
        const QString fileName = bankInfo.completeBaseName();
        if (fileName == QLatin1String("index")) {
            continue;
        }

        QFile file(bankInfo.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("Could not read %1").arg(bankInfo.absoluteFilePath());
            }
            continue;
        }

        QString bankName;
        const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
        file.close();

        for (const QString &line : lines) {
            const QString trimmed = line.trimmed();
            if (bankName.isEmpty() && trimmed.startsWith(QLatin1String("# "))) {
                bankName = trimmed.mid(2).trimmed();
                continue;
            }
            if (!trimmed.startsWith(QLatin1Char('|'))) {
                continue;
            }

            const QStringList cells = splitCells(trimmed);
            if (cells.size() < 5) {
                continue;
            }

            const QString id = cells.at(0);
            if (!rowIdExpression().match(id).hasMatch()) {
                continue;
            }

            BankRow row;
            row.id = id;
            row.bankFile = fileName;
            row.bank = bankName.isEmpty() ? fileName : bankName;
            row.mode = normalizeMode(cells.at(1));
            row.difficulty = cells.at(2).toLower();
            row.prompt = cells.at(3);
            row.passCondition = cells.at(4);
            if (cells.size() >= 7) {
                row.status = normalizeStatus(cells.at(6));
            } else if (cells.size() == 6 && isStatus(cells.at(5))) {
                row.status = normalizeStatus(cells.at(5));
            } else {
                row.status = QStringLiteral("new");
            }
            if (row.mode.isEmpty()) {
                row.mode = modeForRow(row.bank, row.prompt, row.passCondition);
            }
            row.deferred = fileName == QLatin1String("ai-platform")
                || row.status == QLatin1String("deferred");
            rows.append(row);
        }
    }

    return rows;
}

bool BankQueue::findRow(const QString &id, BankRow *row, QString *errorMessage) const
{
    const QList<BankRow> all = rows(errorMessage);
    for (const BankRow &candidate : all) {
        if (candidate.id.compare(id, Qt::CaseInsensitive) == 0) {
            if (row) {
                *row = candidate;
            }
            return true;
        }
    }
    return false;
}

QList<QueueItem> BankQueue::rank(const QueueInputs &inputs, int limit, QString *errorMessage) const
{
    struct Ranked {
        int tier = 5;
        IdParts parts;
        QString id;
        QueueItem item;
    };

    QList<Ranked> ranked;

    const auto describeLast = [&inputs](const QString &id) {
        const QString result = inputs.lastResult.value(id);
        const QDate date = inputs.lastEntryDate.value(id);
        if (result.isEmpty() || !date.isValid()) {
            return QString();
        }
        return QStringLiteral("last result %1 on %2").arg(result, date.toString(Qt::ISODate));
    };

    const QList<BankRow> all = rows(errorMessage);
    for (const BankRow &row : all) {
        if (row.deferred || row.status == QLatin1String("deferred")) {
            continue;
        }

        Ranked entry;
        entry.id = row.id;
        entry.parts = splitId(row.id);
        entry.item.id = row.id;
        entry.item.bank = row.bank;
        entry.item.title = truncateTitle(row.prompt);
        entry.item.prompt = row.prompt;
        entry.item.passCondition = row.passCondition;
        entry.item.status = row.status;

        const bool due = inputs.dueKeys.contains(row.id);
        const bool anchor = matchesAnchor(row.id, inputs.anchors);
        const QString last = describeLast(row.id);

        // A passed exercise waits for its review date. Recommending it again
        // immediately would keep the learner on the first diagnostic forever.
        if (!due && inputs.lastResult.value(row.id) == QLatin1String("pass")) {
            continue;
        }

        if (due) {
            entry.tier = 1;
            const QString detail = last.isEmpty()
                                       ? QStringLiteral("the latest entry for this row is due")
                                       : QStringLiteral("%1 and the next review date has passed").arg(last);
            entry.item.reason = QStringLiteral("Selection priority 1: due review - %1. Re-run it before anything new (practice/roadmap.md).")
                                    .arg(detail);
        } else if (row.status == QLatin1String("drilling")) {
            entry.tier = 2;
            const QString detail = last.isEmpty() ? QStringLiteral("no independent pass on record yet")
                                                  : QStringLiteral("%1, awaiting another independent pass").arg(last);
            entry.item.reason = QStringLiteral("Selection priority 2: drilling row approaching its spaced-review window - %1 (practice/roadmap.md).")
                                    .arg(detail);
        } else if (anchor) {
            entry.tier = 3;
            const QString stage = inputs.stageNumber >= 0 ? QString::number(inputs.stageNumber) : QStringLiteral("current");
            entry.item.reason = QStringLiteral("Selection priority 3: current stage %1 %2 anchor prompt (%3, practice/roadmap.md).")
                                    .arg(stage, inputs.stageName.isEmpty() ? QStringLiteral("stage") : inputs.stageName,
                                         inputs.anchorText.isEmpty() ? QStringLiteral("anchor set") : inputs.anchorText);
        } else if (row.bankFile != QLatin1String("cs-bank")) {
            entry.tier = 4;
            entry.item.reason = QStringLiteral("Selection priority 4: variety prompt from a neighboring bank (practice/banks/index.md).");
        } else {
            entry.tier = 5;
            entry.item.reason = QStringLiteral("Selection priority 5: new prompt; the redo queue is clear (practice/roadmap.md).");
        }

        // Additive category and label for the queue response. The prose reason
        // above stays the only place the roadmap rule is spelled out.
        switch (entry.tier) {
            case 1:
                entry.item.reasonCategory = QStringLiteral("due-review");
                entry.item.reasonLabel = QStringLiteral("Due for another review");
                break;
            case 2:
                entry.item.reasonCategory = QStringLiteral("drilling");
                entry.item.reasonLabel = QStringLiteral("Drilling - needs an independent pass");
                break;
            case 3:
                entry.item.reasonCategory = QStringLiteral("stage-anchor");
                entry.item.reasonLabel = QStringLiteral("Next in your current stage");
                break;
            case 4:
                entry.item.reasonCategory = QStringLiteral("variety");
                entry.item.reasonLabel = QStringLiteral("Variety exercise from a neighboring bank");
                break;
            default:
                entry.item.reasonCategory = QStringLiteral("new");
                entry.item.reasonLabel = QStringLiteral("New exercise");
                break;
        }

        ranked.append(entry);
    }

    std::sort(ranked.begin(), ranked.end(), [](const Ranked &left, const Ranked &right) {
        if (left.tier != right.tier) {
            return left.tier < right.tier;
        }
        if (left.parts.prefix != right.parts.prefix) {
            return left.parts.prefix < right.parts.prefix;
        }
        if (left.parts.number != right.parts.number) {
            return left.parts.number < right.parts.number;
        }
        if (left.parts.suffix != right.parts.suffix) {
            return left.parts.suffix < right.parts.suffix;
        }
        return left.id < right.id;
    });

    QList<QueueItem> queue;
    const int wanted = limit > 0 ? limit : ranked.size();
    for (int index = 0; index < ranked.size() && queue.size() < wanted; ++index) {
        queue.append(ranked.at(index).item);
    }
    return queue;
}

} // namespace Reviewer
