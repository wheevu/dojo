#pragma once

#include <QString>

namespace Reviewer {

class AppPaths {
public:
    static QString findRepoRoot();
    static QString questionsRoot(const QString &repoRoot);
    static QString neetcodeListPath(const QString &repoRoot);
    static QString leetcodeQuestionsPath(const QString &repoRoot);
    static QString sessionsRoot(const QString &repoRoot);
};

} // namespace Reviewer
