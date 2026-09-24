#pragma once

#include "models.h"

#include <QWidget>

class QTableWidget;
class QTextEdit;

namespace Reviewer {

class HistoryPage : public QWidget {
    Q_OBJECT

public:
    explicit HistoryPage(QWidget *parent = nullptr);

    void setSessions(const QList<SessionRecord> &sessions);

signals:
    void backRequested();

private:
    QList<SessionRecord> m_sessions;
    QTableWidget *m_table = nullptr;
    QTextEdit *m_details = nullptr;
};

} // namespace Reviewer
