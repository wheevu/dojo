#include "test_page.h"

#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace Reviewer {

namespace {

QString formatDuration(int totalSeconds)
{
    const int minutes = totalSeconds / 60;
    const int seconds = totalSeconds % 60;
    return QStringLiteral("%1:%2").arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
}

QFrame *buildQuestionCard(const Question &question, QWidget *parent)
{
    auto *card = new QFrame(parent);
    card->setProperty("surfaceCard", true);

    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(8);
    auto *title = new QLabel(question.title, card);
    title->setProperty("sectionTitle", true);
    layout->addWidget(title);

    auto *meta = new QLabel(QStringLiteral("%1 • %2").arg(question.category, question.difficulty), card);
    meta->setProperty("subtleText", true);
    layout->addWidget(meta);

    auto *repoPath = new QLabel(question.repoPath, card);
    repoPath->setProperty("monoText", true);
    layout->addWidget(repoPath);

    auto *buttonRow = new QHBoxLayout();
    auto *neetButton = new QPushButton("Open NeetCode", card);
    neetButton->setProperty("secondaryButton", true);
    QObject::connect(neetButton, &QPushButton::clicked, card, [url = question.neetcodeUrl] {
        QDesktopServices::openUrl(QUrl(url));
    });
    buttonRow->addWidget(neetButton);

    if (!question.leetcodeUrl.isEmpty()) {
        auto *leetButton = new QPushButton("Open LeetCode", card);
        leetButton->setProperty("secondaryButton", true);
        QObject::connect(leetButton, &QPushButton::clicked, card, [url = question.leetcodeUrl] {
            QDesktopServices::openUrl(QUrl(url));
        });
        buttonRow->addWidget(leetButton);
    }

    buttonRow->addStretch();
    layout->addLayout(buttonRow);
    return card;
}

} // namespace

TestPage::TestPage(QWidget *parent)
    : QWidget(parent)
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(32, 28, 32, 28);
    rootLayout->setSpacing(18);

    auto *headerCard = new QFrame(this);
    headerCard->setProperty("surfaceCard", true);
    auto *headerLayout = new QHBoxLayout(headerCard);
    headerLayout->setContentsMargins(22, 20, 22, 20);
    headerLayout->setSpacing(20);

    auto *headerTextLayout = new QVBoxLayout();
    headerTextLayout->setSpacing(6);
    m_modeLabel = new QLabel(headerCard);
    m_modeLabel->setProperty("subtleText", true);
    headerTextLayout->addWidget(m_modeLabel);

    m_timerLabel = new QLabel(headerCard);
    m_timerLabel->setStyleSheet("font-size: 56px; font-weight: 700; font-family: Menlo, 'Courier New';");
    headerTextLayout->addWidget(m_timerLabel);
    headerLayout->addLayout(headerTextLayout);
    headerLayout->addStretch();

    auto *finishButton = new QPushButton("End Test", headerCard);
    finishButton->setProperty("secondaryButton", true);
    headerLayout->addWidget(finishButton, 0, Qt::AlignTop);
    rootLayout->addWidget(headerCard);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    m_cardsContainer = new QWidget(scrollArea);
    m_cardsLayout = new QVBoxLayout(m_cardsContainer);
    m_cardsLayout->setAlignment(Qt::AlignTop);
    m_cardsLayout->setSpacing(12);
    scrollArea->setWidget(m_cardsContainer);
    rootLayout->addWidget(scrollArea, 1);

    m_timer = new QTimer(this);
    m_timer->setInterval(1000);

    connect(finishButton, &QPushButton::clicked, this, [this] { finishTest(); });
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (m_remainingSeconds > 0) {
            --m_remainingSeconds;
            updateTimerLabel();
        }
        if (m_remainingSeconds <= 0) {
            finishTest();
        }
    });
}

void TestPage::startTest(const TestConfig &config, const QList<Question> &questions)
{
    m_config = config;
    m_questions = questions;
    m_durationSeconds = config.timerMinutes * 60;
    m_remainingSeconds = m_durationSeconds;
    m_startedAt = QDateTime::currentDateTime();
    m_endedAt = {};

    m_modeLabel->setText(QStringLiteral("%1 • %2 questions").arg(config.modeName).arg(config.questionCount));
    updateTimerLabel();
    rebuildCards();
    m_timer->start();
}

TestConfig TestPage::config() const
{
    return m_config;
}

QList<Question> TestPage::questions() const
{
    return m_questions;
}

QDateTime TestPage::startedAt() const
{
    return m_startedAt;
}

QDateTime TestPage::endedAt() const
{
    return m_endedAt;
}

int TestPage::elapsedSeconds() const
{
    return m_durationSeconds - m_remainingSeconds;
}

void TestPage::rebuildCards()
{
    QLayoutItem *item = nullptr;
    while ((item = m_cardsLayout->takeAt(0)) != nullptr) {
        if (item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
    }

    for (const Question &question : m_questions) {
        m_cardsLayout->addWidget(buildQuestionCard(question, m_cardsContainer));
    }
    m_cardsLayout->addStretch();
}

void TestPage::updateTimerLabel()
{
    m_timerLabel->setText(formatDuration(m_remainingSeconds));
}

void TestPage::finishTest()
{
    if (!m_timer->isActive() && m_endedAt.isValid()) {
        return;
    }

    m_timer->stop();
    m_endedAt = QDateTime::currentDateTime();
    emit finishRequested();
}

} // namespace Reviewer
