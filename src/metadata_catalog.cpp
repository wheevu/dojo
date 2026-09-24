#include "metadata_catalog.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Reviewer {

namespace {

QByteArray readFile(const QString &path, QString *errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not open metadata file: %1").arg(path);
        }
        return {};
    }

    return file.readAll();
}

bool hasAnyTag(const QStringList &tags, const QStringList &candidates)
{
    for (const QString &candidate : candidates) {
        if (tags.contains(candidate, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool MetadataCatalog::load(const QString &neetcodePath, const QString &leetcodePath, QString *errorMessage)
{
    m_neetcodeMetadata.clear();
    m_leetcodeMetadata.clear();

    QJsonParseError parseError;
    const QByteArray neetcodeData = readFile(neetcodePath, errorMessage);
    if (neetcodeData.isEmpty()) {
        return false;
    }

    const QJsonDocument neetcodeJson = QJsonDocument::fromJson(neetcodeData, &parseError);
    if (parseError.error != QJsonParseError::NoError || !neetcodeJson.isObject()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not parse NeetCode metadata JSON.");
        }
        return false;
    }

    const QJsonObject categories = neetcodeJson.object();
    for (auto categoryIt = categories.begin(); categoryIt != categories.end(); ++categoryIt) {
        const QString category = categoryIt.key();
        const QJsonObject questions = categoryIt.value().toObject();

        for (auto questionIt = questions.begin(); questionIt != questions.end(); ++questionIt) {
            const QJsonObject details = questionIt.value().toObject();
            const QString slug = extractSlugFromUrl(details.value("nurl").toString());
            if (slug.isEmpty()) {
                continue;
            }

            Question metadata;
            metadata.slug = slug;
            metadata.title = questionIt.key();
            metadata.category = category;
            metadata.difficulty = normalizeDifficulty(details.value("difficulty").toString());
            metadata.neetcodeUrl = canonicalizeUrl(details.value("nurl").toString());
            metadata.leetcodeUrl = canonicalizeUrl(details.value("url").toString());
            metadata.solved = true;
            m_neetcodeMetadata.insert(slug, metadata);
        }
    }

    const QByteArray leetcodeData = readFile(leetcodePath, errorMessage);
    if (leetcodeData.isEmpty()) {
        return false;
    }

    const QJsonDocument leetcodeJson = QJsonDocument::fromJson(leetcodeData, &parseError);
    if (parseError.error != QJsonParseError::NoError || !leetcodeJson.isArray()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not parse LeetCode metadata JSON.");
        }
        return false;
    }

    for (const QJsonValue &entryValue : leetcodeJson.array()) {
        const QJsonObject question = entryValue.toObject().value("data").toObject().value("question").toObject();
        const QString leetcodeUrl = canonicalizeUrl(question.value("url").toString());
        const QString slug = extractSlugFromUrl(leetcodeUrl);
        if (slug.isEmpty()) {
            continue;
        }

        QStringList tags;
        const QJsonArray topicTags = question.value("topicTags").toArray();
        for (const QJsonValue &tagValue : topicTags) {
            tags << tagValue.toObject().value("name").toString();
        }

        Question metadata;
        metadata.slug = slug;
        metadata.title = question.value("title").toString(humanizeSlug(slug));
        metadata.category = deriveCategoryFromTags(tags, slug);
        metadata.difficulty = normalizeDifficulty(question.value("difficulty").toString());
        metadata.neetcodeUrl = QStringLiteral("https://neetcode.io/problems/%1").arg(slug);
        metadata.leetcodeUrl = leetcodeUrl;
        metadata.solved = true;

        const Question override = manualOverride(slug);
        if (!override.slug.isEmpty()) {
            if (!override.title.isEmpty()) {
                metadata.title = override.title;
            }
            if (!override.category.isEmpty()) {
                metadata.category = override.category;
            }
            if (!override.difficulty.isEmpty()) {
                metadata.difficulty = override.difficulty;
            }
            if (!override.neetcodeUrl.isEmpty()) {
                metadata.neetcodeUrl = override.neetcodeUrl;
            }
        }

        m_leetcodeMetadata.insert(slug, metadata);
    }

    return true;
}

QList<Question> MetadataCatalog::allQuestions() const
{
    return m_neetcodeMetadata.values();
}

Question MetadataCatalog::enrich(const Question &scannedQuestion) const
{
    Question enriched = scannedQuestion;
    const QString slug = scannedQuestion.slug;

    if (m_neetcodeMetadata.contains(slug)) {
        const Question metadata = m_neetcodeMetadata.value(slug);
        enriched.title = metadata.title;
        enriched.category = metadata.category;
        enriched.difficulty = metadata.difficulty;
        enriched.neetcodeUrl = metadata.neetcodeUrl;
        enriched.leetcodeUrl = metadata.leetcodeUrl;
        return enriched;
    }

    if (m_leetcodeMetadata.contains(slug)) {
        const Question metadata = m_leetcodeMetadata.value(slug);
        enriched.title = metadata.title;
        enriched.category = metadata.category;
        enriched.difficulty = metadata.difficulty;
        enriched.neetcodeUrl = metadata.neetcodeUrl;
        enriched.leetcodeUrl = metadata.leetcodeUrl;
        return enriched;
    }

    const Question override = manualOverride(slug);
    if (!override.slug.isEmpty()) {
        enriched.title = override.title;
        enriched.category = override.category;
        enriched.difficulty = override.difficulty;
        enriched.neetcodeUrl = override.neetcodeUrl;
        enriched.leetcodeUrl = override.leetcodeUrl;
        return enriched;
    }

    enriched.title = humanizeSlug(slug);
    enriched.category = "Other";
    enriched.difficulty = "Unknown";
    enriched.neetcodeUrl = QStringLiteral("https://neetcode.io/problems/%1").arg(slug);
    return enriched;
}

QString MetadataCatalog::deriveCategoryFromTags(const QStringList &topicTags, const QString &slug)
{
    const Question override = manualOverride(slug);
    if (!override.category.isEmpty()) {
        return override.category;
    }

    if (hasAnyTag(topicTags, {"Math", "Geometry"})) {
        return "Math & Geometry";
    }
    if (hasAnyTag(topicTags, {"Bit Manipulation"})) {
        return "Bit Manipulation";
    }
    if (hasAnyTag(topicTags, {"Greedy"})) {
        return "Greedy";
    }
    if (hasAnyTag(topicTags, {"Backtracking"})) {
        return "Backtracking";
    }
    if (hasAnyTag(topicTags, {"Heap (Priority Queue)", "Heap", "Priority Queue"})) {
        return "Heap / Priority Queue";
    }
    if (hasAnyTag(topicTags, {"Trie"})) {
        return "Tries";
    }
    if (hasAnyTag(topicTags, {"Graph", "Depth-First Search", "Breadth-First Search", "Union Find", "Topological Sort"})) {
        return "Graphs";
    }
    if (hasAnyTag(topicTags, {"Tree", "Binary Tree", "Binary Search Tree"})) {
        return "Trees";
    }
    if (hasAnyTag(topicTags, {"Dynamic Programming", "Memoization"})) {
        return "1-D DP";
    }
    if (hasAnyTag(topicTags, {"Interval"})) {
        return "Intervals";
    }
    if (hasAnyTag(topicTags, {"Linked List"})) {
        return "Linked List";
    }
    if (hasAnyTag(topicTags, {"Binary Search"})) {
        return "Binary Search";
    }
    if (hasAnyTag(topicTags, {"Stack", "Monotonic Stack"})) {
        return "Stack";
    }
    if (hasAnyTag(topicTags, {"Sliding Window"})) {
        return "Sliding Window";
    }
    if (hasAnyTag(topicTags, {"Two Pointers"})) {
        return "Two Pointers";
    }
    if (hasAnyTag(topicTags, {"Array", "Hash Table", "String"})) {
        return "Arrays & Hashing";
    }

    return "Other";
}

Question MetadataCatalog::manualOverride(const QString &slug)
{
    if (slug == "roman-to-integer") {
        Question question;
        question.slug = slug;
        question.title = "Roman to Integer";
        question.category = "Math & Geometry";
        question.difficulty = "Easy";
        question.neetcodeUrl = "https://neetcode.io/problems/roman-to-integer";
        question.leetcodeUrl = "https://leetcode.com/problems/roman-to-integer";
        return question;
    }

    return {};
}

} // namespace Reviewer
