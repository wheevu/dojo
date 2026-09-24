#pragma once

#include "models.h"

namespace Reviewer {

class RepoScanner {
public:
    QList<Question> scanSolvedQuestions(const QString &repoRoot, QString *errorMessage = nullptr) const;
};

} // namespace Reviewer
