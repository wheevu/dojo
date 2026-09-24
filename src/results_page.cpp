#include "results_page.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace Reviewer {

namespace {

QString formatElapsed(int elapsedSeconds)
{
    const int minutes = elapsedSeconds / 60;
    const int seconds = elapsedSeconds % 60;
    return QStringLiteral("%1m %2s").arg(minutes).arg(seconds, 2, 10, QLatin1Char('0'));
}

} // namespace

ResultsPage::ResultsPage(QWidget *parent)
    : QWidget(parent)
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(32, 28, 32, 28);
    rootLayout->setSpacing(18);

    auto *title = new QLabel("Review Results", this);
    title->setProperty("pageTitle", true);
    rootLayout->addWidget(title);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setProperty("subtleText", true);
    rootLayout->addWidget(m_summaryLabel);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    m_resultsContainer = new QWidget(scrollArea);
    m_resultsLayout = new QVBoxLayout(m_resultsContainer);
    m_resultsLayout->setAlignment(Qt::AlignTop);
    m_resultsLayout->setSpacing(12);
    scrollArea->setWidget(m_resultsContainer);
    rootLayout->addWidget(scrollArea, 1);

    auto *actions = new QHBoxLayout();
    auto *backButton = new QPushButton("Back to Setup", this);
    backButton->setProperty("secondaryButton", true);
    auto *saveButton = new QPushButton("Save Session", this);
    saveButton->setProperty("primaryButton", true);
    actions->addWidget(backButton);
    actions->addStretch();
    actions->addWidget(saveButton);
    rootLayout->addLayout(actions);

    connect(saveButton, &QPushButton::clicked, this, &ResultsPage::saveRequested);
    connect(backButton, &QPushButton::clicked, this, &ResultsPage::backRequested);
}

void ResultsPage::beginReview(const TestConfig &config,
                              const QList<Question> &questions,
                              const QDateTime &startedAt,
                              const QDateTime &endedAt,
                              int elapsedSeconds)
{
    m_config = config;
    m_startedAt = startedAt;
    m_endedAt = endedAt;
    m_elapsedSeconds = elapsedSeconds;
    m_rows.clear();

    QLayoutItem *item = nullptr;
    while ((item = m_resultsLayout->takeAt(0)) != nullptr) {
        if (item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
    }

    m_summaryLabel->setText(QStringLiteral("%1 • %2 questions • elapsed %3")
                                .arg(config.modeName)
                                .arg(questions.size())
                                .arg(formatElapsed(elapsedSeconds)));

    for (const Question &question : questions) {
        auto *card = new QFrame(m_resultsContainer);
        card->setProperty("surfaceCard", true);

        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(18, 18, 18, 18);
        layout->setSpacing(10);
        auto *title = new QLabel(question.title, card);
        title->setProperty("sectionTitle", true);
        layout->addWidget(title);

        auto *meta = new QLabel(QStringLiteral("%1 • %2 • %3").arg(question.category, question.difficulty, question.repoPath), card);
        meta->setWordWrap(true);
        meta->setProperty("subtleText", true);
        layout->addWidget(meta);

        auto *row = new QHBoxLayout();
        auto *resultLabel = new QLabel("Result", card);
        resultLabel->setProperty("subtleText", true);
        row->addWidget(resultLabel);
        auto *combo = new QComboBox(card);
        combo->addItems({"solved clean", "solved messy", "partial", "failed"});
        combo->setCurrentText("partial");
        row->addWidget(combo);
        row->addStretch();
        layout->addLayout(row);

        m_rows.append({question, combo});
        m_resultsLayout->addWidget(card);
    }

    m_resultsLayout->addStretch();
}

SessionRecord ResultsPage::buildSessionRecord() const
{
    SessionRecord record;
    record.date = m_startedAt.date();
    record.startedAt = m_startedAt;
    record.endedAt = m_endedAt;
    record.elapsedSeconds = m_elapsedSeconds;
    record.config = m_config;

    for (const ResultRow &row : m_rows) {
        SessionQuestion question;
        question.question = row.question;
        question.result = row.combo->currentText();
        record.questions.append(question);
    }

    return record;
}

} // namespace Reviewer
