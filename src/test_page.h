#pragma once

#include "models.h"

#include <QDateTime>
#include <QWidget>

class QLabel;
class QPushButton;
class QScrollArea;
class QTimer;
class QVBoxLayout;

namespace Reviewer {

class TestPage : public QWidget {
    Q_OBJECT

public:
    explicit TestPage(QWidget *parent = nullptr);

    void startTest(const TestConfig &config, const QList<Question> &questions);

    TestConfig config() const;
    QList<Question> questions() const;
    QDateTime startedAt() const;
    QDateTime endedAt() const;
    int elapsedSeconds() const;

signals:
    void finishRequested();

private:
    void rebuildCards();
    void updateTimerLabel();
    void finishTest();

    TestConfig m_config;
    QList<Question> m_questions;
    QLabel *m_modeLabel = nullptr;
    QLabel *m_timerLabel = nullptr;
    QWidget *m_cardsContainer = nullptr;
    QVBoxLayout *m_cardsLayout = nullptr;
    QTimer *m_timer = nullptr;
    int m_remainingSeconds = 0;
    int m_durationSeconds = 0;
    QDateTime m_startedAt;
    QDateTime m_endedAt;
};

} // namespace Reviewer
