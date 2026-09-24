#pragma once

#include "models.h"

#include <QWidget>

class QLabel;
class QCheckBox;
class QComboBox;
class QFrame;
class QGridLayout;
class QGroupBox;
class QHBoxLayout;
class QPushButton;
class QSpinBox;

namespace Reviewer {

class SetupPage : public QWidget {
    Q_OBJECT

public:
    explicit SetupPage(QWidget *parent = nullptr);

    void setAvailableQuestions(const QList<Question> &questions);
    TestConfig buildConfig(QString *errorMessage = nullptr) const;

signals:
    void startRequested();
    void historyRequested();

private:
    void refreshCategoryCheckboxes();
    void updateModeVisibility();
    void updatePresetSummary();
    int selectedTimerMinutes() const;
    int selectedQuestionCount() const;

    QList<Question> m_questions;
    QLabel *m_infoLabel = nullptr;
    QComboBox *m_modeCombo = nullptr;
    QComboBox *m_presetCombo = nullptr;
    QWidget *m_presetPanel = nullptr;
    QLabel *m_presetSummaryLabel = nullptr;
    QWidget *m_customPanel = nullptr;
    QComboBox *m_timerCombo = nullptr;
    QSpinBox *m_customTimerSpin = nullptr;
    QComboBox *m_countCombo = nullptr;
    QSpinBox *m_customCountSpin = nullptr;
    QComboBox *m_difficultyCombo = nullptr;
    QFrame *m_categoriesCard = nullptr;
    QWidget *m_categoriesContainer = nullptr;
    QGridLayout *m_categoriesLayout = nullptr;
    QList<QCheckBox *> m_categoryChecks;
    QPushButton *m_selectAllCategoriesButton = nullptr;
    QPushButton *m_clearCategoriesButton = nullptr;
    QPushButton *m_startButton = nullptr;
};

} // namespace Reviewer
