#include "setup_page.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace Reviewer {

SetupPage::SetupPage(QWidget *parent)
    : QWidget(parent)
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(32, 28, 32, 28);
    rootLayout->setSpacing(18);

    auto *title = new QLabel("NeetCode Reviewer", this);
    title->setProperty("pageTitle", true);
    rootLayout->addWidget(title);

    auto *subtitle = new QLabel("Build a timed review test from the questions already solved in this repo.", this);
    subtitle->setWordWrap(true);
    subtitle->setProperty("subtleText", true);
    rootLayout->addWidget(subtitle);

    auto *infoCard = new QFrame(this);
    infoCard->setProperty("surfaceCard", true);
    auto *infoLayout = new QVBoxLayout(infoCard);
    infoLayout->setContentsMargins(18, 16, 18, 16);
    infoLayout->setSpacing(6);

    auto *infoTitle = new QLabel("Repo summary", infoCard);
    infoTitle->setProperty("sectionTitle", true);
    infoLayout->addWidget(infoTitle);

    m_infoLabel = new QLabel(infoCard);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setProperty("subtleText", true);
    infoLayout->addWidget(m_infoLabel);
    rootLayout->addWidget(infoCard);

    auto *reviewCard = new QFrame(this);
    reviewCard->setProperty("surfaceCard", true);
    auto *reviewLayout = new QVBoxLayout(reviewCard);
    reviewLayout->setContentsMargins(18, 18, 18, 18);
    reviewLayout->setSpacing(16);

    auto *reviewTitle = new QLabel("Review configuration", reviewCard);
    reviewTitle->setProperty("sectionTitle", true);
    reviewLayout->addWidget(reviewTitle);

    auto *modeRow = new QGridLayout();
    modeRow->setHorizontalSpacing(12);
    modeRow->setVerticalSpacing(10);
    m_modeCombo = new QComboBox(reviewCard);
    m_modeCombo->addItems({"Custom", "Preset"});
    m_presetCombo = new QComboBox(reviewCard);
    m_presetCombo->addItems({"Light Review", "Standard Interview", "Brutal"});
    modeRow->addWidget(new QLabel("Mode type", reviewCard), 0, 0);
    modeRow->addWidget(m_modeCombo, 0, 1);
    reviewLayout->addLayout(modeRow);

    m_presetPanel = new QFrame(reviewCard);
    m_presetPanel->setProperty("subtlePanel", true);
    auto *presetPanelLayout = new QGridLayout(m_presetPanel);
    presetPanelLayout->setContentsMargins(14, 14, 14, 14);
    presetPanelLayout->setHorizontalSpacing(12);
    presetPanelLayout->setVerticalSpacing(10);
    presetPanelLayout->addWidget(new QLabel("Preset", m_presetPanel), 0, 0);
    presetPanelLayout->addWidget(m_presetCombo, 0, 1);
    m_presetSummaryLabel = new QLabel(m_presetPanel);
    m_presetSummaryLabel->setWordWrap(true);
    m_presetSummaryLabel->setProperty("subtleText", true);
    presetPanelLayout->addWidget(m_presetSummaryLabel, 1, 0, 1, 2);
    reviewLayout->addWidget(m_presetPanel);

    m_customPanel = new QFrame(reviewCard);
    m_customPanel->setProperty("subtlePanel", true);
    auto *configLayout = new QGridLayout(m_customPanel);
    configLayout->setContentsMargins(14, 14, 14, 14);
    configLayout->setHorizontalSpacing(12);
    configLayout->setVerticalSpacing(10);

    auto *customTitle = new QLabel("Test setup", m_customPanel);
    customTitle->setProperty("sectionTitle", true);
    configLayout->addWidget(customTitle, 0, 0, 1, 3);

    m_timerCombo = new QComboBox(m_customPanel);
    m_timerCombo->addItems({"15 min", "30 min", "45 min", "Custom"});
    m_customTimerSpin = new QSpinBox(m_customPanel);
    m_customTimerSpin->setRange(1, 240);
    m_customTimerSpin->setSuffix(" min");
    m_customTimerSpin->setValue(30);

    m_countCombo = new QComboBox(m_customPanel);
    m_countCombo->addItems({"1", "2", "3", "Custom"});
    m_customCountSpin = new QSpinBox(m_customPanel);
    m_customCountSpin->setRange(1, 50);
    m_customCountSpin->setValue(2);

    m_difficultyCombo = new QComboBox(m_customPanel);
    m_difficultyCombo->addItems({"Any", "Easy", "Medium", "Hard"});

    configLayout->addWidget(new QLabel("Timer", m_customPanel), 1, 0);
    configLayout->addWidget(m_timerCombo, 1, 1);
    configLayout->addWidget(m_customTimerSpin, 1, 2);

    configLayout->addWidget(new QLabel("Question count", m_customPanel), 2, 0);
    configLayout->addWidget(m_countCombo, 2, 1);
    configLayout->addWidget(m_customCountSpin, 2, 2);

    configLayout->addWidget(new QLabel("Difficulty", m_customPanel), 3, 0);
    configLayout->addWidget(m_difficultyCombo, 3, 1, 1, 2);
    reviewLayout->addWidget(m_customPanel);

    rootLayout->addWidget(reviewCard);

    m_categoriesCard = new QFrame(this);
    m_categoriesCard->setProperty("surfaceCard", true);
    auto *categoriesRootLayout = new QVBoxLayout(m_categoriesCard);
    categoriesRootLayout->setContentsMargins(18, 18, 18, 18);
    categoriesRootLayout->setSpacing(14);

    auto *categoriesHeader = new QHBoxLayout();
    auto *categoriesTitle = new QLabel("Categories", m_categoriesCard);
    categoriesTitle->setProperty("sectionTitle", true);
    categoriesHeader->addWidget(categoriesTitle);
    categoriesHeader->addStretch();
    m_selectAllCategoriesButton = new QPushButton("Select all", m_categoriesCard);
    m_selectAllCategoriesButton->setProperty("secondaryButton", true);
    m_clearCategoriesButton = new QPushButton("Clear all", m_categoriesCard);
    m_clearCategoriesButton->setProperty("secondaryButton", true);
    categoriesHeader->addWidget(m_selectAllCategoriesButton);
    categoriesHeader->addWidget(m_clearCategoriesButton);
    categoriesRootLayout->addLayout(categoriesHeader);

    auto *categoriesHint = new QLabel("Only categories represented by solved repo questions are available.", m_categoriesCard);
    categoriesHint->setProperty("subtleText", true);
    categoriesHint->setWordWrap(true);
    categoriesRootLayout->addWidget(categoriesHint);

    auto *scrollArea = new QScrollArea(m_categoriesCard);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    m_categoriesContainer = new QWidget(scrollArea);
    m_categoriesLayout = new QGridLayout(m_categoriesContainer);
    m_categoriesLayout->setContentsMargins(0, 0, 0, 0);
    m_categoriesLayout->setHorizontalSpacing(12);
    m_categoriesLayout->setVerticalSpacing(10);
    m_categoriesLayout->setAlignment(Qt::AlignTop);
    scrollArea->setWidget(m_categoriesContainer);
    categoriesRootLayout->addWidget(scrollArea);
    rootLayout->addWidget(m_categoriesCard, 1);

    auto *actionsLayout = new QHBoxLayout();
    auto *historyButton = new QPushButton("Open History", this);
    historyButton->setProperty("secondaryButton", true);
    m_startButton = new QPushButton("Start Review Test", this);
    m_startButton->setProperty("primaryButton", true);
    actionsLayout->addWidget(historyButton);
    actionsLayout->addStretch();
    actionsLayout->addWidget(m_startButton);
    rootLayout->addLayout(actionsLayout);

    connect(m_modeCombo, &QComboBox::currentTextChanged, this, [this] { updateModeVisibility(); });
    connect(m_presetCombo, &QComboBox::currentTextChanged, this, [this] { updatePresetSummary(); });
    connect(m_timerCombo, &QComboBox::currentTextChanged, this, [this] { updateModeVisibility(); });
    connect(m_countCombo, &QComboBox::currentTextChanged, this, [this] { updateModeVisibility(); });
    connect(m_startButton, &QPushButton::clicked, this, &SetupPage::startRequested);
    connect(historyButton, &QPushButton::clicked, this, &SetupPage::historyRequested);
    connect(m_selectAllCategoriesButton, &QPushButton::clicked, this, [this] {
        for (QCheckBox *check : m_categoryChecks) {
            check->setChecked(true);
        }
    });
    connect(m_clearCategoriesButton, &QPushButton::clicked, this, [this] {
        for (QCheckBox *check : m_categoryChecks) {
            check->setChecked(false);
        }
    });

    updatePresetSummary();
    updateModeVisibility();
}

void SetupPage::setAvailableQuestions(const QList<Question> &questions)
{
    m_questions = questions;

    QStringList categories;
    for (const Question &question : questions) {
        if (!question.category.isEmpty() && !categories.contains(question.category)) {
            categories << question.category;
        }
    }
    std::sort(categories.begin(), categories.end());

    refreshCategoryCheckboxes();
    int row = 0;
    int column = 0;
    for (const QString &category : categories) {
        auto *check = new QCheckBox(category, m_categoriesContainer);
        check->setChecked(true);
        check->setProperty("categoryCheck", true);
        m_categoryChecks.append(check);
        m_categoriesLayout->addWidget(check, row, column);
        column += 1;
        if (column == 2) {
            column = 0;
            row += 1;
        }
    }

    m_infoLabel->setText(QStringLiteral("Detected %1 solved questions across %2 categories. Questions are sourced from the repo folders, then enriched with the bundled JSON metadata.")
                             .arg(questions.size())
                             .arg(categories.size()));
}

TestConfig SetupPage::buildConfig(QString *errorMessage) const
{
    TestConfig config;
    const bool presetMode = m_modeCombo->currentText() == "Preset";

    if (presetMode) {
        config.modeName = m_presetCombo->currentText();
        config.presetName = config.modeName;

        if (config.modeName == "Light Review") {
            config.timerMinutes = 15;
            config.questionCount = 1;
            config.difficultyFilter = "Mixed";
        } else if (config.modeName == "Standard Interview") {
            config.timerMinutes = 30;
            config.questionCount = 2;
            config.difficultyFilter = "Mixed";
        } else {
            config.timerMinutes = 45;
            config.questionCount = 3;
            config.difficultyFilter = "Mixed";
        }
    } else {
        config.modeName = "Custom";
        config.timerMinutes = selectedTimerMinutes();
        config.questionCount = selectedQuestionCount();
        config.difficultyFilter = m_difficultyCombo->currentText();
    }

    for (QCheckBox *check : m_categoryChecks) {
        if (check->isChecked()) {
            config.selectedCategories << check->text();
        }
    }

    if (config.selectedCategories.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Select at least one category before starting a test.");
        }
    }

    return config;
}

void SetupPage::refreshCategoryCheckboxes()
{
    qDeleteAll(m_categoryChecks);
    m_categoryChecks.clear();

    QLayoutItem *child = nullptr;
    while ((child = m_categoriesLayout->takeAt(0)) != nullptr) {
        delete child;
    }
}

void SetupPage::updateModeVisibility()
{
    const bool presetMode = m_modeCombo->currentText() == "Preset";
    m_presetPanel->setVisible(presetMode);
    m_customPanel->setVisible(!presetMode);
    m_customTimerSpin->setVisible(m_timerCombo->currentText() == "Custom");
    m_customCountSpin->setVisible(m_countCombo->currentText() == "Custom");
    updatePresetSummary();
}

void SetupPage::updatePresetSummary()
{
    QString summary;
    const QString preset = m_presetCombo->currentText();
    if (preset == "Light Review") {
        summary = "15 min • 1 question • Easy / Medium";
    } else if (preset == "Standard Interview") {
        summary = "30 min • 2 questions • Medium-focused";
    } else {
        summary = "45 min • 3 questions • Medium / Hard";
    }

    if (m_presetSummaryLabel) {
        m_presetSummaryLabel->setText(QStringLiteral("Preset summary: %1").arg(summary));
    }
}

int SetupPage::selectedTimerMinutes() const
{
    const QString current = m_timerCombo->currentText();
    if (current == "15 min") {
        return 15;
    }
    if (current == "30 min") {
        return 30;
    }
    if (current == "45 min") {
        return 45;
    }
    return m_customTimerSpin->value();
}

int SetupPage::selectedQuestionCount() const
{
    const QString current = m_countCombo->currentText();
    if (current == "1" || current == "2" || current == "3") {
        return current.toInt();
    }
    return m_customCountSpin->value();
}

} // namespace Reviewer
