#pragma once

#include "models.h"

namespace Reviewer {

class SessionStore {
public:
    explicit SessionStore(QString sessionsRoot);

    bool saveSession(SessionRecord *record, QString *errorMessage = nullptr) const;
    QList<SessionRecord> loadSessions(QString *errorMessage = nullptr) const;

private:
    QString m_sessionsRoot;

    bool ensureDirectory(QString *errorMessage) const;
    int nextSessionNumberForDate(const QDate &date) const;
};

} // namespace Reviewer
