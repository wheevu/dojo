#pragma once

#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace Reviewer {

struct Question {
    QString title;
    QString slug;
    QString category;
    QString difficulty;
    QString neetcodeUrl;
    QString leetcodeUrl;
    QString repoPath;
    int submissionCount = 0;
    bool solved = true;
};

struct TestConfig {
    QString modeName = "Custom";
    QString presetName;
    int timerMinutes = 30;
    int questionCount = 2;
    QString difficultyFilter = "Any";
    QStringList selectedCategories;
};

struct SessionQuestion {
    Question question;
    QString result = "partial";
};

struct SessionRecord {
    int sessionNumber = 1;
    QDate date;
    QDateTime startedAt;
    QDateTime endedAt;
    int elapsedSeconds = 0;
    TestConfig config;
    QList<SessionQuestion> questions;
    QString fileName;
};

QString humanizeSlug(const QString &slug);
QString normalizeDifficulty(const QString &difficulty);
QString extractSlugFromUrl(const QString &url);
QString canonicalizeUrl(const QString &url);
QString summarizeResults(const QList<SessionQuestion> &questions);

QJsonObject questionToJson(const Question &question);
Question questionFromJson(const QJsonObject &object);
QJsonObject testConfigToJson(const TestConfig &config);
TestConfig testConfigFromJson(const QJsonObject &object);
QJsonObject sessionQuestionToJson(const SessionQuestion &question);
SessionQuestion sessionQuestionFromJson(const QJsonObject &object);
QJsonObject sessionRecordToJson(const SessionRecord &record);
SessionRecord sessionRecordFromJson(const QJsonObject &object);

} // namespace Reviewer
