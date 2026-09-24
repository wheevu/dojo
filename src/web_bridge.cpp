#include "web_bridge.h"

#include "app_paths.h"

#include <QDesktopServices>
#include <QHash>
#include <QUrl>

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

} // namespace

WebBridge::WebBridge(QString repoRoot, QObject *parent)
    : QObject(parent)
    , m_repoRoot(std::move(repoRoot))
    , m_sessionStore(AppPaths::sessionsRoot(m_repoRoot))
{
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
    QVariantList list;
    for (const SessionRecord &session : sessions) {
        list.append(sessionToMap(session));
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
