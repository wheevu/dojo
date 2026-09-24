#include "history_page.h"

#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>

namespace Reviewer {

HistoryPage::HistoryPage(QWidget *parent)
    : QWidget(parent)
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(32, 28, 32, 28);
    rootLayout->setSpacing(18);

    auto *header = new QHBoxLayout();
    auto *title = new QLabel("Review Session History", this);
    title->setProperty("pageTitle", true);
    auto *backButton = new QPushButton("Back to Setup", this);
    backButton->setProperty("secondaryButton", true);
    header->addWidget(title);
    header->addStretch();
    header->addWidget(backButton);
    rootLayout->addLayout(header);

    auto *content = new QHBoxLayout();
    content->setSpacing(14);
    m_table = new QTableWidget(this);
    m_table->setProperty("surfaceTable", true);
    m_table->setColumnCount(5);
    m_table->setHorizontalHeaderLabels({"Date", "Mode", "Duration", "Questions", "Summary"});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    content->addWidget(m_table, 2);

    m_details = new QTextEdit(this);
    m_details->setProperty("monoText", true);
    m_details->setReadOnly(true);
    m_details->setPlaceholderText("Select a session to inspect its questions and results.");
    content->addWidget(m_details, 1);

    rootLayout->addLayout(content, 1);

    connect(backButton, &QPushButton::clicked, this, &HistoryPage::backRequested);
    connect(m_table, &QTableWidget::currentCellChanged, this, [this](int currentRow) {
        if (currentRow < 0 || currentRow >= m_sessions.size()) {
            m_details->clear();
            return;
        }

        const SessionRecord &record = m_sessions.at(currentRow);
        QString text;
        text += QStringLiteral("File: %1\n").arg(record.fileName);
        text += QStringLiteral("Date: %1\n").arg(record.date.toString("dd-MM-yyyy"));
        text += QStringLiteral("Mode: %1\n").arg(record.config.modeName);
        text += QStringLiteral("Timer: %1 min\n").arg(record.config.timerMinutes);
        text += QStringLiteral("Questions: %1\n\n").arg(record.questions.size());
        for (const SessionQuestion &question : record.questions) {
            text += QStringLiteral("• %1 — %2 — %3 — %4\n")
                        .arg(question.question.title, question.question.category, question.question.difficulty, question.result);
        }
        m_details->setText(text);
    });
}

void HistoryPage::setSessions(const QList<SessionRecord> &sessions)
{
    m_sessions = sessions;
    m_table->setRowCount(sessions.size());

    for (int row = 0; row < sessions.size(); ++row) {
        const SessionRecord &record = sessions.at(row);
        m_table->setItem(row, 0, new QTableWidgetItem(record.date.toString("dd-MM-yyyy")));
        m_table->setItem(row, 1, new QTableWidgetItem(record.config.modeName));
        m_table->setItem(row, 2, new QTableWidgetItem(QStringLiteral("%1 min").arg(record.config.timerMinutes)));
        m_table->setItem(row, 3, new QTableWidgetItem(QString::number(record.questions.size())));
        m_table->setItem(row, 4, new QTableWidgetItem(summarizeResults(record.questions)));
    }

    if (!sessions.isEmpty()) {
        m_table->selectRow(0);
    } else {
        m_details->setText("No saved review sessions yet.");
    }
}

} // namespace Reviewer
