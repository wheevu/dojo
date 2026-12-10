#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Reviewer {

// How often one variant has been attempted. Open attempts count too, so a
// paused draft is not handed out again as if it were fresh.
struct VariantUse {
    int attempts = 0;
    QDateTime lastAt;
};

// practice/exercises.json is a set of modules, one per bank row, and each
// module owns an ordered list of variants. The first variant keeps the row id
// so drafts and log entries written before the pool existed still resolve.
class ExerciseBank {
public:
    explicit ExerciseBank(QString repoRoot);

    bool load(QString *errorMessage = nullptr);
    bool loaded() const { return m_loaded; }

    bool hasModule(const QString &moduleId) const;
    QString moduleTitle(const QString &moduleId) const;
    QString moduleSummary(const QString &moduleId) const;
    QString answerKind(const QString &moduleId) const;
    int variantCount(const QString &moduleId) const;
    QStringList variantIds(const QString &moduleId) const;

    bool firstVariant(const QString &moduleId, QVariantMap *exercise) const;
    bool variant(const QString &moduleId, const QString &variantId, QVariantMap *exercise,
                 QString *errorMessage = nullptr) const;
    QVariantMap choose(const QString &moduleId, const QHash<QString, VariantUse> &history,
                       QString *errorMessage = nullptr) const;

private:
    struct Variant {
        QString id;
        QVariantMap data;
    };

    struct Module {
        QString id;
        QString title;
        QString summary;
        QString answerKind;
        QList<Variant> variants;
    };

    const Module *findModule(const QString &moduleId) const;
    QVariantMap variantMap(const Module &module, int index) const;

    QString m_repoRoot;
    QHash<QString, Module> m_modules;
    bool m_loaded = false;
    QString m_error;
};

} // namespace Reviewer
