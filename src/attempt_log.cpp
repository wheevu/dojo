#include "attempt_log.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QtMath>

namespace Reviewer {

namespace {

const QRegularExpression &entryHeading()
{
    static const QRegularExpression expression(QStringLiteral("^##\\s+(\\d{4}-\\d{2}-\\d{2})\\s+-\\s+(.+?)\\s*$"));
    return expression;
}

const QRegularExpression &entryField()
{
    static const QRegularExpression expression(QStringLiteral("^-\\s+([A-Za-z ]+):\\s*(.*)$"));
    return expression;
}

const QRegularExpression &attemptMarker()
{
    static const QRegularExpression expression(QStringLiteral("^<!--\\s*dojo-attempt:([^>]*?)\\s*-->$"));
    return expression;
}

// Legacy entries written before the marker carry the same id inside the
// evidence line as `attempt-id=<id>`.
QString attemptIdFromEvidence(const QString &evidence)
{
    const QString needle = QStringLiteral("attempt-id=");
    const int at = evidence.indexOf(needle);
    if (at < 0) {
        return QString();
    }
    QString value = evidence.mid(at + needle.size());
    const int end = value.indexOf(QLatin1Char(';'));
    if (end >= 0) {
        value = value.left(end);
    }
    return value.trimmed();
}

QString fieldKey(const QString &rawKey)
{
    return rawKey.trimmed().toLower();
}

QDate parseIsoDate(const QString &value)
{
    return QDate::fromString(value.trimmed(), Qt::ISODate);
}

// The close path only ever records one of these, so an unknown value is a
// corrupted record, not a record to reinterpret.
bool outcomeIsKnown(const QString &value)
{
    return value.isEmpty() || value == QLatin1String("pass")
        || value == QLatin1String("partial") || value == QLatin1String("fail");
}

bool storedTimestampIsValid(const QJsonValue &value)
{
    if (!value.isString()) return false;
    const QString text = value.toString();
    return QDateTime::fromString(text, Qt::ISODateWithMs).isValid()
        || QDateTime::fromString(text, Qt::ISODate).isValid();
}

// Strict shape check for one stored attempt, run before RingAttempt::fromJson
// converts anything. QJsonValue::toString() turns a number or an object into an
// empty string, so a wrongly typed field would quietly erase part of a draft
// instead of being refused. Every key the app writes must still carry the type
// it was written with. Returns false and fills `reason` when the record cannot
// be trusted; the caller then refuses the whole store without rewriting it.
bool attemptObjectIsValid(const QJsonObject &object, QString *reason)
{
    const auto reject = [reason](const QString &message) {
        if (reason) *reason = message;
        return false;
    };

    for (const char *key : {"id", "bankId", "bank", "title", "prompt", "passCondition",
                            "difficulty", "mode", "rowMode", "rung", "notes", "answer",
                            "coachDraft", "sessionFile", "closingLog",
                            "closedOutcome", "closingOutcome"}) {
        const QJsonValue value = object.value(QLatin1String(key));
        if (!value.isUndefined() && !value.isString()) {
            return reject(QStringLiteral("%1 must be a string").arg(QString::fromLatin1(key)));
        }
    }

    for (const char *key : {"answerRevealed", "assisted", "sessionWritten", "logWritten",
                            "checklistShown", "paused"}) {
        const QJsonValue value = object.value(QLatin1String(key));
        if (!value.isUndefined() && !value.isBool()) {
            return reject(QStringLiteral("%1 must be true or false").arg(QString::fromLatin1(key)));
        }
    }

    for (const char *key : {"exercise", "feedback", "closingSummary", "closingSession"}) {
        const QJsonValue value = object.value(QLatin1String(key));
        if (!value.isUndefined() && !value.isObject()) {
            return reject(QStringLiteral("%1 must be an object").arg(QString::fromLatin1(key)));
        }
    }

    const QJsonValue hints = object.value("hints");
    if (!hints.isUndefined()) {
        if (!hints.isArray()) return reject(QStringLiteral("hints must be an array"));
        for (const QJsonValue &hint : hints.toArray()) {
            if (!hint.isString()) return reject(QStringLiteral("hints must hold strings"));
        }
    }

    const QJsonValue helpHistory = object.value("helpHistory");
    if (!helpHistory.isUndefined()) {
        if (!helpHistory.isArray()) return reject(QStringLiteral("helpHistory must be an array"));
        for (const QJsonValue &entry : helpHistory.toArray()) {
            if (!entry.isObject()) return reject(QStringLiteral("helpHistory must hold objects"));
        }
    }

    for (const char *key : {"closedOutcome", "closingOutcome"}) {
        if (!outcomeIsKnown(object.value(QLatin1String(key)).toString())) {
            return reject(QStringLiteral("%1 must be pass, partial, or fail").arg(QString::fromLatin1(key)));
        }
    }

    if (object.value("id").toString().trimmed().isEmpty()) {
        return reject(QStringLiteral("id is missing"));
    }
    if (object.value("bankId").toString().trimmed().isEmpty()) {
        return reject(QStringLiteral("bankId is missing"));
    }
    const QString mode = object.value("mode").toString();
    if (mode != QLatin1String("practice") && mode != QLatin1String("mock")) {
        return reject(QStringLiteral("mode must be practice or mock"));
    }
    if (!storedTimestampIsValid(object.value("startedAt"))) {
        return reject(QStringLiteral("startedAt must be an ISO timestamp"));
    }
    const QJsonValue updatedAt = object.value("updatedAt");
    if (!updatedAt.isUndefined() && !storedTimestampIsValid(updatedAt)) {
        return reject(QStringLiteral("updatedAt must be an ISO timestamp"));
    }

    for (const char *key : {"hintCount", "durationSeconds", "remainingSeconds", "elapsedSeconds",
                            "elapsedMillisecondsRemainder"}) {
        const QJsonValue counter = object.value(QLatin1String(key));
        if (!counter.isUndefined() && (!counter.isDouble() || counter.toDouble() != qFloor(counter.toDouble()))) {
            return reject(QStringLiteral("%1 must be a whole number").arg(QString::fromLatin1(key)));
        }
    }

    const int durationSeconds = object.value("durationSeconds").toInt(720);
    const int remainingSeconds = object.value("remainingSeconds").toInt(durationSeconds);
    if (durationSeconds <= 0 || remainingSeconds < 0 || remainingSeconds > durationSeconds
        || object.value("hintCount").toInt() < 0 || object.value("elapsedSeconds").toInt() < 0) {
        return reject(QStringLiteral("the recorded clock is out of range"));
    }
    const int remainder = object.value("elapsedMillisecondsRemainder").toInt();
    if (remainder < 0 || remainder >= 1000) {
        return reject(QStringLiteral("elapsedMillisecondsRemainder is out of range"));
    }

    return true;
}

} // namespace

QJsonObject RingAttempt::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["bankId"] = bankId;
    object["bank"] = bank;
    object["title"] = title;
    object["prompt"] = prompt;
    object["passCondition"] = passCondition;
    object["difficulty"] = difficulty;
    object["mode"] = mode;
    object["rowMode"] = rowMode;
    object["rung"] = rung;
    object["startedAt"] = startedAt.toString(Qt::ISODateWithMs);
    object["updatedAt"] = updatedAt.toString(Qt::ISODateWithMs);
    object["hintCount"] = hintCount;
    object["answerRevealed"] = answerRevealed;
    object["assisted"] = assisted;
    object["hints"] = QJsonArray::fromStringList(hints);
    object["notes"] = notes;
    object["sessionWritten"] = sessionWritten;
    object["logWritten"] = logWritten;
    object["sessionFile"] = sessionFile;
    object["exercise"] = QJsonObject::fromVariantMap(exercise);
    object["answer"] = answer;
    object["coachDraft"] = coachDraft;
    object["helpHistory"] = QJsonArray::fromVariantList(helpHistory);
    object["paused"] = true;
    object["durationSeconds"] = durationSeconds;
    object["remainingSeconds"] = remainingSeconds;
    object["elapsedSeconds"] = elapsedSeconds;
    object["elapsedMillisecondsRemainder"] = elapsedMillisecondsRemainder;
    object["feedback"] = QJsonObject::fromVariantMap(feedback);
    object["checklistShown"] = checklistShown;
    object["closedOutcome"] = closedOutcome;
    object["closingOutcome"] = closingOutcome;
    object["closingLog"] = closingLog;
    object["closingSummary"] = QJsonObject::fromVariantMap(closingSummary);
    object["closingSession"] = closingSession;
    return object;
}

RingAttempt RingAttempt::fromJson(const QJsonObject &object)
{
    RingAttempt attempt;
    attempt.id = object.value("id").toString();
    attempt.bankId = object.value("bankId").toString();
    attempt.bank = object.value("bank").toString();
    attempt.title = object.value("title").toString();
    attempt.prompt = object.value("prompt").toString();
    attempt.passCondition = object.value("passCondition").toString();
    attempt.difficulty = object.value("difficulty").toString();
    attempt.mode = object.value("mode").toString();
    attempt.rowMode = object.value("rowMode").toString();
    attempt.rung = object.value("rung").toString();
    attempt.startedAt = QDateTime::fromString(object.value("startedAt").toString(), Qt::ISODateWithMs);
    if (!attempt.startedAt.isValid()) attempt.startedAt = QDateTime::fromString(object.value("startedAt").toString(), Qt::ISODate);
    attempt.updatedAt = QDateTime::fromString(object.value("updatedAt").toString(), Qt::ISODateWithMs);
    if (!attempt.updatedAt.isValid()) attempt.updatedAt = QDateTime::fromString(object.value("updatedAt").toString(), Qt::ISODate);
    attempt.hintCount = object.value("hintCount").toInt();
    attempt.answerRevealed = object.value("answerRevealed").toBool();
    attempt.assisted = object.value("assisted").toBool();
    attempt.notes = object.value("notes").toString();
    attempt.sessionWritten = object.value("sessionWritten").toBool();
    attempt.logWritten = object.value("logWritten").toBool();
    attempt.sessionFile = object.value("sessionFile").toString();
    attempt.exercise = object.value("exercise").toObject().toVariantMap();
    attempt.answer = object.value("answer").toString();
    attempt.coachDraft = object.value("coachDraft").toString();
    attempt.helpHistory = object.value("helpHistory").toArray().toVariantList();
    attempt.paused = true;
    attempt.durationSeconds = object.value("durationSeconds").toInt(720);
    attempt.remainingSeconds = object.value("remainingSeconds").toInt(attempt.durationSeconds);
    attempt.elapsedSeconds = object.value("elapsedSeconds").toInt();
    attempt.elapsedMillisecondsRemainder = object.value("elapsedMillisecondsRemainder").toInt();
    attempt.feedback = object.value("feedback").toObject().toVariantMap();
    attempt.checklistShown = object.value("checklistShown").toBool();
    attempt.closedOutcome = object.value("closedOutcome").toString();
    attempt.closingOutcome = object.value("closingOutcome").toString();
    attempt.closingLog = object.value("closingLog").toString();
    attempt.closingSummary = object.value("closingSummary").toObject().toVariantMap();
    attempt.closingSession = object.value("closingSession").toObject();

    const QJsonArray hints = object.value("hints").toArray();
    for (const QJsonValue &value : hints) {
        attempt.hints << value.toString();
    }

    return attempt;
}

QString ReviewLogEntry::statusAfter() const
{
    const int arrow = status.indexOf(QStringLiteral("->"));
    if (arrow < 0) {
        return status.trimmed();
    }
    return status.mid(arrow + 2).trimmed();
}

AttemptLog::AttemptLog(QString repoRoot)
    : m_repoRoot(std::move(repoRoot))
{
}

QString AttemptLog::reviewLogPath() const
{
    return QDir(m_repoRoot).filePath(QStringLiteral("practice/review-log.md"));
}

QString AttemptLog::activeAttemptPath() const
{
    return QDir(m_repoRoot).filePath(QStringLiteral("Review sessions/.active-attempt.json"));
}

QString AttemptLog::attemptsPath() const
{
    return QDir(m_repoRoot).filePath(QStringLiteral("Review sessions/.attempts.json"));
}

QList<ReviewLogEntry> AttemptLog::entries(QString *errorMessage) const
{
    QList<ReviewLogEntry> parsed;

    QFile file(reviewLogPath());
    if (!file.exists()) {
        return parsed;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not read %1").arg(reviewLogPath());
        }
        return parsed;
    }

    const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    file.close();

    ReviewLogEntry current;
    bool inEntry = false;

    for (const QString &line : lines) {
        const QRegularExpressionMatch heading = entryHeading().match(line);
        if (heading.hasMatch()) {
            if (inEntry) {
                if (current.attemptId.isEmpty()) {
                    current.attemptId = attemptIdFromEvidence(current.evidence);
                }
                parsed.append(current);
            }
            current = ReviewLogEntry();
            current.date = heading.captured(1);
            current.id = heading.captured(2).trimmed();
            inEntry = true;
            continue;
        }

        if (!inEntry) {
            continue;
        }

        const QRegularExpressionMatch marker = attemptMarker().match(line.trimmed());
        if (marker.hasMatch()) {
            current.attemptId = marker.captured(1).trimmed();
            continue;
        }

        const QRegularExpressionMatch field = entryField().match(line);
        if (!field.hasMatch()) {
            continue;
        }

        const QString key = fieldKey(field.captured(1));
        const QString value = field.captured(2).trimmed();
        if (key == QLatin1String("stage")) {
            current.stage = value;
        } else if (key == QLatin1String("rung")) {
            current.rung = value;
        } else if (key == QLatin1String("exercise")) {
            current.exercise = value;
        } else if (key == QLatin1String("mode")) {
            current.mode = value;
        } else if (key == QLatin1String("attempt")) {
            current.attempt = value;
        } else if (key == QLatin1String("result")) {
            current.result = value;
        } else if (key == QLatin1String("hints")) {
            current.hints = value;
        } else if (key == QLatin1String("evidence")) {
            current.evidence = value;
        } else if (key == QLatin1String("status")) {
            current.status = value;
        } else if (key == QLatin1String("next review")) {
            current.nextReview = value;
        }
    }

    if (inEntry) {
        if (current.attemptId.isEmpty()) {
            current.attemptId = attemptIdFromEvidence(current.evidence);
        }
        parsed.append(current);
    }

    return parsed;
}

QString AttemptLog::hintsDescription(const RingAttempt &attempt)
{
    QStringList parts;
    if (attempt.hintCount > 0) {
        parts << (attempt.hintCount == 1 ? QStringLiteral("1 hint (assistant)")
                                        : QStringLiteral("%1 hints (assistant)").arg(attempt.hintCount));
    }
    if (attempt.answerRevealed) {
        parts << QStringLiteral("full answer revealed");
    }
    return parts.isEmpty() ? QStringLiteral("none") : parts.join(QStringLiteral(", "));
}

QString AttemptLog::renderEntry(const ReviewLogEntry &entry)
{
    QString block;
    block += QStringLiteral("## %1 - %2\n\n").arg(entry.date, entry.id);
    block += QStringLiteral("- Stage: %1\n").arg(entry.stage);
    block += QStringLiteral("- Rung: %1\n").arg(entry.rung.isEmpty() ? QStringLiteral("n/a") : entry.rung);
    if (!entry.exercise.isEmpty()) {
        block += QStringLiteral("- Exercise: %1\n").arg(entry.exercise);
    }
    block += QStringLiteral("- Mode: %1\n").arg(entry.mode);
    block += QStringLiteral("- Attempt: %1\n").arg(entry.attempt);
    block += QStringLiteral("- Result: %1\n").arg(entry.result);
    block += QStringLiteral("- Hints: %1\n").arg(entry.hints);
    block += QStringLiteral("- Evidence: %1\n").arg(entry.evidence);
    block += QStringLiteral("- Status: %1\n").arg(entry.status);
    block += QStringLiteral("- Next review: %1\n").arg(entry.nextReview);
    if (!entry.attemptId.isEmpty()) block += QStringLiteral("<!-- dojo-attempt:%1 -->\n").arg(entry.attemptId);
    return block;
}

bool AttemptLog::appendEntry(const ReviewLogEntry &entry, QString *errorMessage) const
{
    return appendBlock(renderEntry(entry), entry.attemptId, errorMessage);
}

bool AttemptLog::appendBlock(const QString &block, const QString &attemptId, QString *errorMessage) const
{
    const QString path = reviewLogPath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QByteArray prefix;
    QByteArray content;
    QFile existing(path);
    if (existing.exists()) {
        if (!existing.open(QIODevice::ReadOnly)) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("Could not read %1").arg(path);
            }
            return false;
        }
        content = existing.readAll();
        existing.close();
        const QByteArray marker = QStringLiteral("\n<!-- dojo-attempt:%1 -->\n").arg(attemptId).toUtf8();
        if (!attemptId.isEmpty() && content.contains(marker)) {
            return true;
        }

        if (!content.isEmpty()) {
            if (content.endsWith("\n\n")) {
                prefix.clear();
            } else if (content.endsWith('\n')) {
                prefix = "\n";
            } else {
                prefix = "\n\n";
            }
        }
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not open %1 for appending").arg(path);
        }
        return false;
    }

    const QByteArray updated = content + prefix + block.toUtf8();
    if (file.write(updated) != updated.size() || !file.commit()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not append to %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    return true;
}

ReviewPlan AttemptLog::planClose(const RingAttempt &attempt, const QString &outcome, const QDate &today) const
{
    QList<ReviewLogEntry> prior;
    const QList<ReviewLogEntry> all = entries();
    for (const ReviewLogEntry &entry : all) {
        if (entry.id.compare(attempt.bankId, Qt::CaseInsensitive) == 0) {
            prior.append(entry);
        }
    }

    ReviewPlan plan;
    plan.statusBefore = prior.isEmpty() ? QStringLiteral("new") : prior.last().statusAfter();
    if (plan.statusBefore.isEmpty()) {
        plan.statusBefore = QStringLiteral("new");
    }

    const bool independent = attempt.isIndependent();

    int independentPasses = 0;
    bool delayed = false;
    QDate previousPassDate;
    for (const ReviewLogEntry &entry : prior) {
        if (entry.attempt != QLatin1String("independent") || entry.result != QLatin1String("pass")) {
            continue;
        }
        ++independentPasses;
        const QDate entryDate = parseIsoDate(entry.date);
        if (entryDate.isValid()) {
            if (previousPassDate.isValid() && previousPassDate.daysTo(entryDate) >= 7) {
                delayed = true;
            }
            previousPassDate = entryDate;
        }
    }

    if (independent && outcome == QLatin1String("pass")) {
        ++independentPasses;
        if (previousPassDate.isValid() && previousPassDate.daysTo(today) >= 7) {
            delayed = true;
        }
    }

    // Roadmap `solid` rule: three independent passes, one of them delayed by at
    // least seven days. A row's prompt fixes its mode, so mode diversity is
    // checked across the stage gate instead of inside one row.
    const bool solid = independentPasses >= 3 && delayed;

    if (independent && outcome == QLatin1String("pass")) {
        plan.statusAfter = solid ? QStringLiteral("solid") : QStringLiteral("drilling");
    } else if (!independent) {
        // A guided attempt never counts as an independent review, so it cannot
        // advance a row and it does not demote a solid one.
        plan.statusAfter = plan.statusBefore == QLatin1String("solid") ? QStringLiteral("solid")
                                                                       : QStringLiteral("drilling");
    } else {
        // An independent fail or partial returns the row to drilling.
        plan.statusAfter = QStringLiteral("drilling");
    }

    // Windows from practice/roadmap.md ("Review windows"):
    //   failed or partial      -> next practical session (today is the latest such day)
    //   first independent pass -> 2-3 days later
    //   second independent pass-> about 7 days later
    //   third independent pass -> 14-21 days later
    //   solid maintenance      -> about every 30 days
    if (independent && outcome == QLatin1String("pass")) {
        if (solid) {
            plan.nextReview = QStringLiteral("30-day maintenance");
        } else if (independentPasses <= 1) {
            plan.nextReview = today.addDays(3).toString(Qt::ISODate);
        } else if (independentPasses == 2) {
            plan.nextReview = today.addDays(7).toString(Qt::ISODate);
        } else {
            plan.nextReview = today.addDays(14).toString(Qt::ISODate);
        }
    } else {
        plan.nextReview = today.toString(Qt::ISODate);
    }

    return plan;
}

bool AttemptLog::saveAttempts(const QList<RingAttempt> &attempts, QString *errorMessage) const
{
    const QString path = attemptsPath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QJsonArray array;
    for (const RingAttempt &attempt : attempts) {
        QJsonObject object = attempt.toJson();
        if (!attempt.updatedAt.isValid()) {
            object["updatedAt"] = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
        }
        array.append(object);
    }

    QJsonObject root;
    root["version"] = 1;
    root["attempts"] = array;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not write %1").arg(path);
        }
        return false;
    }

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not save %1").arg(path);
        }
        return false;
    }
    return true;
}

bool AttemptLog::loadAttempts(QList<RingAttempt> *attempts, QString *errorMessage) const
{
    if (!attempts) {
        return false;
    }
    attempts->clear();

    const QString path = attemptsPath();
    QFile file(path);
    if (!file.exists()) {
        // One-time migration from the pre-multi-attempt workspace. The legacy
        // file stays untouched and is ignored from the moment the new file
        // exists.
        QFile legacy(activeAttemptPath());
        if (!legacy.exists()) {
            return true;
        }
        if (!legacy.open(QIODevice::ReadOnly)) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("Could not read %1").arg(activeAttemptPath());
            }
            return false;
        }
        QJsonParseError legacyError;
        const QJsonDocument legacyDocument = QJsonDocument::fromJson(legacy.readAll(), &legacyError);
        legacy.close();
        if (legacyError.error != QJsonParseError::NoError || !legacyDocument.isObject()) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("%1 is not valid attempt JSON").arg(activeAttemptPath());
            }
            return false;
        }
        QString legacyShapeError;
        if (!attemptObjectIsValid(legacyDocument.object(), &legacyShapeError)) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("%1 contains invalid legacy attempt data: %2")
                                    .arg(activeAttemptPath(), legacyShapeError);
            }
            return false;
        }
        RingAttempt attempt = RingAttempt::fromJson(legacyDocument.object());
        if (attempt.id.trimmed().isEmpty() || attempt.bankId.trimmed().isEmpty()
            || (attempt.mode != QLatin1String("practice") && attempt.mode != QLatin1String("mock"))
            || !attempt.startedAt.isValid() || attempt.durationSeconds <= 0
            || attempt.remainingSeconds < 0 || attempt.remainingSeconds > attempt.durationSeconds
            || attempt.elapsedSeconds < 0 || attempt.hintCount < 0
            || attempt.elapsedMillisecondsRemainder < 0 || attempt.elapsedMillisecondsRemainder >= 1000) {
            if (errorMessage) *errorMessage = QStringLiteral("%1 contains invalid legacy attempt data").arg(activeAttemptPath());
            return false;
        }
        if (!attempt.closedOutcome.isEmpty()) {
            QString saveError;
            if (!saveAttempts({}, &saveError)) {
                if (errorMessage) *errorMessage = saveError;
                return false;
            }
            return true;
        }
        if (!attempt.updatedAt.isValid()) attempt.updatedAt = attempt.startedAt;
        attempt.paused = true;
        *attempts = QList<RingAttempt>{attempt};
        QString saveError;
        if (!saveAttempts(*attempts, &saveError)) {
            if (errorMessage) {
                *errorMessage = saveError;
            }
            return false;
        }
        return true;
    }

    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not read %1").arg(path);
        }
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();

    if (parseError.error != QJsonParseError::NoError || !document.isObject()
        || document.object().value("version").toInt(-1) != 1
        || !document.object().value("attempts").isArray()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("%1 is not valid attempt storage").arg(path);
        }
        return false;
    }

    QSet<QString> ids;
    QList<RingAttempt> loaded;
    QString invalidReason;
    for (const QJsonValue &value : document.object().value("attempts").toArray()) {
        if (!value.isObject()) {
            invalidReason = QStringLiteral("an attempt record is not an object");
            goto invalid_storage;
        }
        const QJsonObject object = value.toObject();
        QString shapeError;
        if (!attemptObjectIsValid(object, &shapeError)) {
            invalidReason = shapeError;
            goto invalid_storage;
        }
        RingAttempt attempt = RingAttempt::fromJson(object);
        if (ids.contains(attempt.id) || !attempt.startedAt.isValid() || attempt.hintCount < 0
            || attempt.durationSeconds <= 0 || attempt.remainingSeconds < 0
            || attempt.remainingSeconds > attempt.durationSeconds || attempt.elapsedSeconds < 0
            || attempt.elapsedMillisecondsRemainder < 0 || attempt.elapsedMillisecondsRemainder >= 1000) goto invalid_storage;
        ids.insert(attempt.id);
        if (!attempt.updatedAt.isValid()) attempt.updatedAt = attempt.startedAt;
        if (!attempt.closedOutcome.isEmpty()) continue;
        attempt.paused = true;
        loaded.append(attempt);
    }
    *attempts = loaded;
    return true;

invalid_storage:
    if (errorMessage) {
        *errorMessage = invalidReason.isEmpty()
            ? QStringLiteral("%1 contains invalid attempt data").arg(path)
            : QStringLiteral("%1 contains invalid attempt data: %2").arg(path, invalidReason);
    }
    attempts->clear();
    return false;
}

} // namespace Reviewer
