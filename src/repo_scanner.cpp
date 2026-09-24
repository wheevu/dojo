#include "repo_scanner.h"

#include "app_paths.h"

#include <QDir>
#include <QFileInfoList>

namespace Reviewer {

QList<Question> RepoScanner::scanSolvedQuestions(const QString &repoRoot, QString *errorMessage) const
{
    const QString questionsRoot = AppPaths::questionsRoot(repoRoot);
    QDir dir(questionsRoot);
    if (!dir.exists()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not find the solved question directory: %1").arg(questionsRoot);
        }
        return {};
    }

    QList<Question> questions;
    const QFileInfoList entries = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &entry : entries) {
        const QDir questionDir(entry.absoluteFilePath());
        Question question;
        question.slug = entry.fileName();
        question.repoPath = QStringLiteral("Data Structures & Algorithms/%1").arg(entry.fileName());
        question.submissionCount = questionDir.entryList({QStringLiteral("*.cpp")}, QDir::Files, QDir::Name).size();
        question.solved = true;
        questions.append(question);
    }

    return questions;
}

} // namespace Reviewer
