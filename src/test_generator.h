#pragma once

#include "models.h"

namespace Reviewer {

class TestGenerator {
public:
    struct GenerationResult {
        bool ok = false;
        QList<Question> questions;
        int matchedCount = 0;
        QString errorMessage;
    };

    GenerationResult generate(const QList<Question> &pool, const TestConfig &config) const;

private:
    static QList<Question> filterByConfig(const QList<Question> &pool, const TestConfig &config);
    static QList<Question> shuffleCopy(const QList<Question> &questions);
};

} // namespace Reviewer
