#include "exercise_bank.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSet>

#include <utility>

namespace Reviewer {

namespace {

QString textField(const QJsonObject &object, const char *key)
{
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isString() ? value.toString() : QString();
}

} // namespace

ExerciseBank::ExerciseBank(QString repoRoot)
    : m_repoRoot(std::move(repoRoot))
{
}

bool ExerciseBank::load(QString *errorMessage)
{
    if (m_loaded) {
        return true;
    }

    m_error.clear();
    const auto fail = [&](const QString &message) {
        m_error = message;
        if (errorMessage) {
            *errorMessage = message;
        }
        m_modules.clear();
        m_loaded = false;
        return false;
    };

    QFile file(QDir(m_repoRoot).filePath(QStringLiteral("practice/exercises.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        return fail(QStringLiteral("Could not read practice/exercises.json"));
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return fail(QStringLiteral("practice/exercises.json is not valid JSON: %1").arg(parseError.errorString()));
    }

    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("version")).toInt() != 2) {
        return fail(QStringLiteral("practice/exercises.json must use version 2"));
    }
    const QJsonArray modules = root.value(QStringLiteral("modules")).toArray();
    if (modules.isEmpty()) {
        return fail(QStringLiteral("practice/exercises.json has no modules"));
    }

    QHash<QString, Module> loaded;
    QSet<QString> variantIds;
    for (const QJsonValue &moduleValue : modules) {
        if (!moduleValue.isObject()) {
            return fail(QStringLiteral("practice/exercises.json has a module that is not an object"));
        }
        const QJsonObject object = moduleValue.toObject();
        Module module;
        module.id = textField(object, "id").trimmed();
        module.title = textField(object, "title").trimmed();
        module.summary = textField(object, "summary").trimmed();
        module.answerKind = textField(object, "answerKind").trimmed().toLower();
        if (module.id.isEmpty() || module.title.isEmpty()) {
            return fail(QStringLiteral("practice/exercises.json has a module without an id or title"));
        }
        if (loaded.contains(module.id)) {
            return fail(QStringLiteral("practice/exercises.json repeats module %1").arg(module.id));
        }
        if (module.answerKind != QLatin1String("output") && module.answerKind != QLatin1String("code")
            && module.answerKind != QLatin1String("explain")) {
            return fail(QStringLiteral("module %1 has an invalid answerKind").arg(module.id));
        }

        const QJsonArray variants = object.value(QStringLiteral("variants")).toArray();
        if (variants.isEmpty()) {
            return fail(QStringLiteral("module %1 has no variants").arg(module.id));
        }
        int index = 0;
        for (const QJsonValue &variantValue : variants) {
            if (!variantValue.isObject()) {
                return fail(QStringLiteral("module %1 has a variant that is not an object").arg(module.id));
            }
            const QJsonObject variantObject = variantValue.toObject();
            Variant variant;
            variant.id = textField(variantObject, "id").trimmed();
            if (variant.id.isEmpty()) {
                return fail(QStringLiteral("module %1 has a variant without an id").arg(module.id));
            }
            if (variantIds.contains(variant.id)) {
                return fail(QStringLiteral("practice/exercises.json repeats variant %1").arg(variant.id));
            }
            if (index == 0 && variant.id != module.id) {
                return fail(QStringLiteral("module %1 must keep its row id on its first variant").arg(module.id));
            }
            if (index > 0 && variant.id == module.id) {
                return fail(QStringLiteral("module %1 uses its row id on more than one variant").arg(module.id));
            }

            for (const char *key : {"title", "prompt", "code", "starter", "placeholder",
                                    "expectedOutput", "explanation"}) {
                if (!variantObject.value(QLatin1String(key)).isString()) {
                    return fail(QStringLiteral("variant %1 is missing a string field: %2")
                                    .arg(variant.id, QString::fromLatin1(key)));
                }
            }
            const QJsonValue checklist = variantObject.value(QStringLiteral("checklist"));
            if (!checklist.isArray()) {
                return fail(QStringLiteral("variant %1 has no checklist").arg(variant.id));
            }
            QVariantList checklistItems;
            for (const QJsonValue &item : checklist.toArray()) {
                if (!item.isString()) {
                    return fail(QStringLiteral("variant %1 has a non-string checklist item").arg(variant.id));
                }
                checklistItems << item.toString();
            }

            QVariantMap data;
            data["id"] = variant.id;
            data["title"] = textField(variantObject, "title");
            data["prompt"] = textField(variantObject, "prompt");
            data["code"] = textField(variantObject, "code");
            data["starter"] = textField(variantObject, "starter");
            data["placeholder"] = textField(variantObject, "placeholder");
            data["expectedOutput"] = textField(variantObject, "expectedOutput");
            data["explanation"] = textField(variantObject, "explanation");
            data["checklist"] = checklistItems;
            const QString judgeProblem = textField(variantObject, "judgeProblem");
            if (!judgeProblem.isEmpty()) {
                data["judgeProblem"] = judgeProblem;
            }
            variant.data = data;
            module.variants.append(variant);
            variantIds.insert(variant.id);
            ++index;
        }
        loaded.insert(module.id, module);
    }

    m_modules = std::move(loaded);
    m_loaded = true;
    return true;
}

const ExerciseBank::Module *ExerciseBank::findModule(const QString &moduleId) const
{
    const auto it = m_modules.constFind(moduleId);
    return it == m_modules.constEnd() ? nullptr : &it.value();
}

bool ExerciseBank::hasModule(const QString &moduleId) const
{
    return findModule(moduleId) != nullptr;
}

QString ExerciseBank::moduleTitle(const QString &moduleId) const
{
    const Module *module = findModule(moduleId);
    return module ? module->title : QString();
}

QString ExerciseBank::moduleSummary(const QString &moduleId) const
{
    const Module *module = findModule(moduleId);
    return module ? module->summary : QString();
}

QString ExerciseBank::answerKind(const QString &moduleId) const
{
    const Module *module = findModule(moduleId);
    return module ? module->answerKind : QString();
}

int ExerciseBank::variantCount(const QString &moduleId) const
{
    const Module *module = findModule(moduleId);
    return module ? module->variants.size() : 0;
}

QStringList ExerciseBank::variantIds(const QString &moduleId) const
{
    QStringList ids;
    const Module *module = findModule(moduleId);
    if (!module) {
        return ids;
    }
    for (const Variant &variant : module->variants) {
        ids << variant.id;
    }
    return ids;
}

QVariantMap ExerciseBank::variantMap(const Module &module, int index) const
{
    QVariantMap map = module.variants.at(index).data;
    map["moduleId"] = module.id;
    map["moduleTitle"] = module.title;
    map["summary"] = module.summary;
    map["answerKind"] = module.answerKind;
    map["variantIndex"] = index + 1;
    map["variantCount"] = module.variants.size();
    return map;
}

bool ExerciseBank::firstVariant(const QString &moduleId, QVariantMap *exercise) const
{
    const Module *module = findModule(moduleId);
    if (!module || !exercise) {
        return false;
    }
    *exercise = variantMap(*module, 0);
    return true;
}

bool ExerciseBank::variant(const QString &moduleId, const QString &variantId, QVariantMap *exercise,
                           QString *errorMessage) const
{
    const Module *module = findModule(moduleId);
    if (!module) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("No curated exercise for this row.");
        }
        return false;
    }
    for (int index = 0; index < module->variants.size(); ++index) {
        if (module->variants.at(index).id.compare(variantId, Qt::CaseInsensitive) == 0) {
            if (exercise) {
                *exercise = variantMap(*module, index);
            }
            return true;
        }
    }
    if (errorMessage) {
        *errorMessage = QStringLiteral("That exercise is not part of this row.");
    }
    return false;
}

QVariantMap ExerciseBank::choose(const QString &moduleId, const QHash<QString, VariantUse> &history,
                                 QString *errorMessage) const
{
    const Module *module = findModule(moduleId);
    if (!module) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("No curated exercise for this row.");
        }
        return {};
    }

    int bestIndex = 0;
    VariantUse bestUse = history.value(module->variants.first().id);
    for (int index = 1; index < module->variants.size(); ++index) {
        const VariantUse candidate = history.value(module->variants.at(index).id);
        bool better = false;
        if (candidate.attempts != bestUse.attempts) {
            better = candidate.attempts < bestUse.attempts;
        } else if (candidate.lastAt != bestUse.lastAt) {
            if (!candidate.lastAt.isValid()) {
                better = true;
            } else if (!bestUse.lastAt.isValid()) {
                better = false;
            } else {
                better = candidate.lastAt < bestUse.lastAt;
            }
        }
        if (better) {
            bestIndex = index;
            bestUse = candidate;
        }
    }
    return variantMap(*module, bestIndex);
}

} // namespace Reviewer
