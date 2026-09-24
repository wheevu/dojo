#include "models.h"

#include <QHash>
#include <QUrl>

namespace Reviewer {

QString humanizeSlug(const QString &slug)
{
    QString value = slug;
    value.replace('-', ' ');
    const QStringList words = value.split(' ', Qt::SkipEmptyParts);

    QStringList titled;
    titled.reserve(words.size());
    for (const QString &word : words) {
        if (word.isEmpty()) {
            continue;
        }

        QString updated = word.toLower();
        updated[0] = updated.at(0).toUpper();
        titled << updated;
    }

    return titled.join(' ');
}

QString normalizeDifficulty(const QString &difficulty)
{
    const QString normalized = difficulty.trimmed().toLower();
    if (normalized == "easy") {
        return "Easy";
    }
    if (normalized == "medium") {
        return "Medium";
    }
    if (normalized == "hard") {
        return "Hard";
    }
    return "Unknown";
}

QString extractSlugFromUrl(const QString &url)
{
    const QUrl parsed(url);
    const QStringList parts = parsed.path().split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return {};
    }

    for (int index = 0; index < parts.size() - 1; ++index) {
        if (parts.at(index) == "problems") {
            return parts.at(index + 1);
        }
    }

    return parts.last();
}

QString canonicalizeUrl(const QString &url)
{
    QUrl parsed(url);
    parsed.setQuery({});
    return parsed.toString(QUrl::RemoveQuery | QUrl::StripTrailingSlash);
}

QString summarizeResults(const QList<SessionQuestion> &questions)
{
    QHash<QString, int> counts;
    for (const SessionQuestion &question : questions) {
        counts[question.result] += 1;
    }

    QStringList summary;
    if (counts.value("solved clean") > 0) {
        summary << QString::number(counts.value("solved clean")) + " clean";
    }
    if (counts.value("solved messy") > 0) {
        summary << QString::number(counts.value("solved messy")) + " messy";
    }
    if (counts.value("partial") > 0) {
        summary << QString::number(counts.value("partial")) + " partial";
    }
    if (counts.value("failed") > 0) {
        summary << QString::number(counts.value("failed")) + " failed";
    }

    return summary.isEmpty() ? QStringLiteral("No results") : summary.join(" / ");
}

QJsonObject questionToJson(const Question &question)
{
    QJsonObject object;
    object["title"] = question.title;
    object["slug"] = question.slug;
    object["category"] = question.category;
    object["difficulty"] = question.difficulty;
    object["neetcode_url"] = question.neetcodeUrl;
    object["leetcode_url"] = question.leetcodeUrl;
    object["repo_path"] = question.repoPath;
    object["submission_count"] = question.submissionCount;
    object["solved"] = question.solved;
    return object;
}

Question questionFromJson(const QJsonObject &object)
{
    Question question;
    question.title = object.value("title").toString();
    question.slug = object.value("slug").toString();
    question.category = object.value("category").toString();
    question.difficulty = object.value("difficulty").toString();
    question.neetcodeUrl = object.value("neetcode_url").toString();
    question.leetcodeUrl = object.value("leetcode_url").toString();
    question.repoPath = object.value("repo_path").toString();
    question.submissionCount = object.value("submission_count").toInt();
    question.solved = object.value("solved").toBool(true);
    return question;
}

QJsonObject testConfigToJson(const TestConfig &config)
{
    QJsonObject object;
    object["mode_name"] = config.modeName;
    object["preset_name"] = config.presetName;
    object["timer_minutes"] = config.timerMinutes;
    object["question_count"] = config.questionCount;
    object["difficulty_filter"] = config.difficultyFilter;
    object["selected_categories"] = QJsonArray::fromStringList(config.selectedCategories);
    return object;
}

TestConfig testConfigFromJson(const QJsonObject &object)
{
    TestConfig config;
    config.modeName = object.value("mode_name").toString("Custom");
    config.presetName = object.value("preset_name").toString();
    config.timerMinutes = object.value("timer_minutes").toInt(30);
    config.questionCount = object.value("question_count").toInt(2);
    config.difficultyFilter = object.value("difficulty_filter").toString("Any");

    const QJsonArray categories = object.value("selected_categories").toArray();
    for (const QJsonValue &value : categories) {
        config.selectedCategories << value.toString();
    }

    return config;
}

QJsonObject sessionQuestionToJson(const SessionQuestion &question)
{
    QJsonObject object = questionToJson(question.question);
    object["result"] = question.result;
    return object;
}

SessionQuestion sessionQuestionFromJson(const QJsonObject &object)
{
    SessionQuestion question;
    question.question = questionFromJson(object);
    question.result = object.value("result").toString("partial");
    return question;
}

QJsonObject sessionRecordToJson(const SessionRecord &record)
{
    QJsonObject object;
    object["session_number"] = record.sessionNumber;
    object["date"] = record.date.toString("dd-MM-yyyy");
    object["started_at"] = record.startedAt.toString(Qt::ISODate);
    object["ended_at"] = record.endedAt.toString(Qt::ISODate);
    object["elapsed_seconds"] = record.elapsedSeconds;
    object["config"] = testConfigToJson(record.config);

    QJsonArray questions;
    for (const SessionQuestion &question : record.questions) {
        questions.append(sessionQuestionToJson(question));
    }
    object["questions"] = questions;

    return object;
}

SessionRecord sessionRecordFromJson(const QJsonObject &object)
{
    SessionRecord record;
    record.sessionNumber = object.value("session_number").toInt(1);
    record.date = QDate::fromString(object.value("date").toString(), "dd-MM-yyyy");
    record.startedAt = QDateTime::fromString(object.value("started_at").toString(), Qt::ISODate);
    record.endedAt = QDateTime::fromString(object.value("ended_at").toString(), Qt::ISODate);
    record.elapsedSeconds = object.value("elapsed_seconds").toInt();
    record.config = testConfigFromJson(object.value("config").toObject());

    const QJsonArray questions = object.value("questions").toArray();
    for (const QJsonValue &value : questions) {
        record.questions.append(sessionQuestionFromJson(value.toObject()));
    }

    return record;
}

} // namespace Reviewer
