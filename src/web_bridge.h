#pragma once

#include "metadata_catalog.h"
#include "repo_scanner.h"
#include "session_store.h"
#include "test_generator.h"

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

namespace Reviewer {

class WebBridge : public QObject {
    Q_OBJECT

public:
    explicit WebBridge(QString repoRoot, QObject *parent = nullptr);

    Q_INVOKABLE QVariantMap bootstrap();
    Q_INVOKABLE QVariantMap generateTest(const QVariantMap &configMap);
    Q_INVOKABLE QVariantMap saveSession(const QVariantMap &payload);
    Q_INVOKABLE QVariantList loadHistory();
    Q_INVOKABLE void openUrl(const QString &url);

private:
    bool ensureCatalog(QString *errorMessage = nullptr);
    QVariantMap questionToMap(const Question &question) const;
    QVariantList questionLibraryToList(const QList<Question> &questions) const;
    QVariantMap testConfigToMap(const TestConfig &config) const;
    QVariantMap sessionToMap(const SessionRecord &record) const;
    QVariantList sessionsToList(const QList<SessionRecord> &sessions) const;
    TestConfig configFromMap(const QVariantMap &configMap, QString *errorMessage = nullptr) const;

    QString m_repoRoot;
    RepoScanner m_repoScanner;
    MetadataCatalog m_metadataCatalog;
    TestGenerator m_testGenerator;
    SessionStore m_sessionStore;
    QList<Question> m_questions;
    QList<Question> m_fullCatalog;
    bool m_catalogLoaded = false;
    TestConfig m_activeConfig;
    QList<Question> m_activeQuestions;
    QDateTime m_activeStartedAt;
};

} // namespace Reviewer
