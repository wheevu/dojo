#pragma once

#include "models.h"

#include <QDateTime>
#include <QWidget>

class QLabel;
class QComboBox;
class QVBoxLayout;

namespace Reviewer {

class ResultsPage : public QWidget {
    Q_OBJECT

public:
    explicit ResultsPage(QWidget *parent = nullptr);

    void beginReview(const TestConfig &config,
                     const QList<Question> &questions,
                     const QDateTime &startedAt,
                     const QDateTime &endedAt,
                     int elapsedSeconds);
    SessionRecord buildSessionRecord() const;

signals:
    void saveRequested();
    void backRequested();

private:
    struct ResultRow {
        Question question;
        QComboBox *combo = nullptr;
    };

    QList<ResultRow> m_rows;
    TestConfig m_config;
    QDateTime m_startedAt;
    QDateTime m_endedAt;
    int m_elapsedSeconds = 0;
    QLabel *m_summaryLabel = nullptr;
    QWidget *m_resultsContainer = nullptr;
    QVBoxLayout *m_resultsLayout = nullptr;
};

} // namespace Reviewer
