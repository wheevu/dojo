#include "session_store.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace Reviewer {

SessionStore::SessionStore(QString sessionsRoot)
    : m_sessionsRoot(std::move(sessionsRoot))
{
}

bool SessionStore::saveSession(SessionRecord *record, QString *errorMessage) const
{
    if (!record) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("No session data was provided.");
        }
        return false;
    }

    if (!ensureDirectory(errorMessage)) {
        return false;
    }

    record->sessionNumber = nextSessionNumberForDate(record->date);
    record->fileName = QStringLiteral("session%1-%2.json")
                           .arg(record->sessionNumber)
                           .arg(record->date.toString("dd-MM-yyyy"));

    const QString fullPath = QDir(m_sessionsRoot).filePath(record->fileName);
    QSaveFile file(fullPath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not create session file: %1").arg(fullPath);
        }
        return false;
    }

    const QJsonDocument document(sessionRecordToJson(*record));
    file.write(document.toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not save session file: %1").arg(fullPath);
        }
        return false;
    }

    return true;
}

QList<SessionRecord> SessionStore::loadSessions(QString *errorMessage) const
{
    QList<SessionRecord> sessions;
    if (!ensureDirectory(errorMessage)) {
        return sessions;
    }

    QDir dir(m_sessionsRoot);
    const QFileInfoList entries = dir.entryInfoList({QStringLiteral("session*-*.json")}, QDir::Files, QDir::Name);
    for (const QFileInfo &entry : entries) {
        QFile file(entry.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            continue;
        }

        SessionRecord record = sessionRecordFromJson(document.object());
        record.fileName = entry.fileName();
        sessions.append(record);
    }

    std::sort(sessions.begin(), sessions.end(), [](const SessionRecord &left, const SessionRecord &right) {
        if (left.date != right.date) {
            return left.date > right.date;
        }
        return left.sessionNumber > right.sessionNumber;
    });

    return sessions;
}

bool SessionStore::ensureDirectory(QString *errorMessage) const
{
    QDir dir;
    if (dir.exists(m_sessionsRoot)) {
        return true;
    }

    if (dir.mkpath(m_sessionsRoot)) {
        return true;
    }

    if (errorMessage) {
        *errorMessage = QStringLiteral("Could not create session directory: %1").arg(m_sessionsRoot);
    }
    return false;
}

int SessionStore::nextSessionNumberForDate(const QDate &date) const
{
    QDir dir(m_sessionsRoot);
    const QString suffix = QStringLiteral("-%1.json").arg(date.toString("dd-MM-yyyy"));
    const QFileInfoList entries = dir.entryInfoList({QStringLiteral("session*%1").arg(suffix)}, QDir::Files, QDir::Name);

    int maxNumber = 0;
    const QRegularExpression pattern(QStringLiteral("^session(\\d+)-\\d{2}-\\d{2}-\\d{4}\\.json$"));
    for (const QFileInfo &entry : entries) {
        const QRegularExpressionMatch match = pattern.match(entry.fileName());
        if (!match.hasMatch()) {
            continue;
        }
        maxNumber = std::max(maxNumber, match.captured(1).toInt());
    }

    return maxNumber + 1;
}

} // namespace Reviewer
