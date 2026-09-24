#include "test_generator.h"

#include <QRandomGenerator>

#include <algorithm>

namespace Reviewer {

namespace {

bool matchesCategory(const Question &question, const QStringList &categories)
{
    return categories.isEmpty() || categories.contains(question.category);
}

bool matchesDifficulty(const Question &question, const QString &difficulty)
{
    return difficulty == "Any" || question.difficulty == difficulty;
}

} // namespace

TestGenerator::GenerationResult TestGenerator::generate(const QList<Question> &pool, const TestConfig &config) const
{
    GenerationResult result;
    const QList<Question> filtered = filterByConfig(pool, config);
    result.matchedCount = filtered.size();

    if (filtered.size() < config.questionCount) {
        result.errorMessage = QStringLiteral("Only %1 questions match your filters. Relax the category or difficulty filters and try again.")
                                  .arg(filtered.size());
        return result;
    }

    QList<Question> selected;
    if (config.modeName == "Brutal") {
        QList<Question> hard;
        QList<Question> medium;
        for (const Question &question : filtered) {
            if (question.difficulty == "Hard") {
                hard.append(question);
            } else {
                medium.append(question);
            }
        }

        QList<Question> remaining = shuffleCopy(filtered);
        if (!hard.isEmpty()) {
            const QList<Question> shuffledHard = shuffleCopy(hard);
            selected.append(shuffledHard.first());
            remaining.removeIf([&](const Question &question) { return question.slug == shuffledHard.first().slug; });
        }

        const QList<Question> shuffledRemaining = shuffleCopy(remaining);
        for (const Question &question : shuffledRemaining) {
            if (selected.size() >= config.questionCount) {
                break;
            }
            selected.append(question);
        }
    } else if (config.modeName == "Standard Interview") {
        QList<Question> medium;
        QList<Question> other;
        for (const Question &question : filtered) {
            if (question.difficulty == "Medium") {
                medium.append(question);
            } else {
                other.append(question);
            }
        }

        for (const Question &question : shuffleCopy(medium)) {
            if (selected.size() >= config.questionCount) {
                break;
            }
            selected.append(question);
        }
        for (const Question &question : shuffleCopy(other)) {
            if (selected.size() >= config.questionCount) {
                break;
            }
            selected.append(question);
        }
    } else {
        const QList<Question> shuffled = shuffleCopy(filtered);
        for (const Question &question : shuffled) {
            if (selected.size() >= config.questionCount) {
                break;
            }
            selected.append(question);
        }
    }

    result.ok = selected.size() == config.questionCount;
    result.questions = selected;
    if (!result.ok) {
        result.errorMessage = QStringLiteral("Could not build a full test from the matched question pool.");
    }
    return result;
}

QList<Question> TestGenerator::filterByConfig(const QList<Question> &pool, const TestConfig &config)
{
    QList<Question> filtered;
    for (const Question &question : pool) {
        if (!matchesCategory(question, config.selectedCategories)) {
            continue;
        }

        if (config.modeName == "Light Review") {
            if (question.difficulty != "Easy" && question.difficulty != "Medium") {
                continue;
            }
        } else if (config.modeName == "Standard Interview") {
            if (question.difficulty == "Unknown") {
                continue;
            }
        } else if (config.modeName == "Brutal") {
            if (question.difficulty != "Medium" && question.difficulty != "Hard") {
                continue;
            }
        } else if (!matchesDifficulty(question, config.difficultyFilter)) {
            continue;
        }

        filtered.append(question);
    }

    return filtered;
}

QList<Question> TestGenerator::shuffleCopy(const QList<Question> &questions)
{
    QList<Question> shuffled = questions;
    auto *generator = QRandomGenerator::global();
    std::shuffle(shuffled.begin(), shuffled.end(), *generator);
    return shuffled;
}

} // namespace Reviewer
