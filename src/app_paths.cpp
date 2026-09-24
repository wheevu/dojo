#include "app_paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace Reviewer {

namespace {

bool isRepoRoot(const QString &path)
{
    const QDir dir(path);
    return dir.exists("Data Structures & Algorithms") && dir.exists("neetcode-150-list.json")
           && dir.exists("leetcode_questions.json");
}

QString walkUp(const QString &start)
{
    QDir dir(start);
    for (int depth = 0; depth < 8; ++depth) {
        if (isRepoRoot(dir.absolutePath())) {
            return dir.absolutePath();
        }
        if (!dir.cdUp()) {
            break;
        }
    }
    return {};
}

} // namespace

QString AppPaths::findRepoRoot()
{
    const QString fromCurrent = walkUp(QDir::currentPath());
    if (!fromCurrent.isEmpty()) {
        return fromCurrent;
    }

    const QString fromApp = walkUp(QCoreApplication::applicationDirPath());
    return fromApp;
}

QString AppPaths::questionsRoot(const QString &repoRoot)
{
    return QDir(repoRoot).filePath("Data Structures & Algorithms");
}

QString AppPaths::neetcodeListPath(const QString &repoRoot)
{
    return QDir(repoRoot).filePath("neetcode-150-list.json");
}

QString AppPaths::leetcodeQuestionsPath(const QString &repoRoot)
{
    return QDir(repoRoot).filePath("leetcode_questions.json");
}

QString AppPaths::sessionsRoot(const QString &repoRoot)
{
    return QDir(repoRoot).filePath("Review sessions");
}

} // namespace Reviewer
