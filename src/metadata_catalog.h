#pragma once

#include "models.h"

#include <QHash>

namespace Reviewer {

class MetadataCatalog {
public:
    bool load(const QString &neetcodePath, const QString &leetcodePath, QString *errorMessage = nullptr);
    Question enrich(const Question &scannedQuestion) const;
    QList<Question> allQuestions() const;

private:
    QHash<QString, Question> m_neetcodeMetadata;
    QHash<QString, Question> m_leetcodeMetadata;

    static QString deriveCategoryFromTags(const QStringList &topicTags, const QString &slug);
    static Question manualOverride(const QString &slug);
};

} // namespace Reviewer
