#include "main_window.h"

#include "app_paths.h"
#include "web_app_server.h"
#include "web_bridge.h"

#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace Reviewer {

MainWindow::MainWindow(QString repoRoot, QWidget *parent)
    : QMainWindow(parent)
    , m_repoRoot(std::move(repoRoot))
{
    setWindowTitle("NeetCode Reviewer");
    resize(560, 320);

    m_bridge = new WebBridge(m_repoRoot, this);
    m_server = new WebAppServer(m_bridge, QDir(m_repoRoot).filePath(QStringLiteral("web")), this);

    QString errorMessage;
    if (!m_server->start(&errorMessage)) {
        QMessageBox::critical(this, "NeetCode Reviewer", QStringLiteral("Could not start local app server.\n\n%1").arg(errorMessage));
        return;
    }

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);

    auto *title = new QLabel("NeetCode Reviewer", central);
    title->setStyleSheet("font-size: 28px; font-weight: 700;");
    layout->addWidget(title);

    auto *subtitle = new QLabel("The reviewer UI is running as a local frontend in your browser. Keep this window open while you use it.", central);
    subtitle->setWordWrap(true);
    subtitle->setStyleSheet("color: #5b6470;");
    layout->addWidget(subtitle);

    m_statusLabel = new QLabel("Local server is running.", central);
    layout->addWidget(m_statusLabel);

    m_urlLabel = new QLabel(m_server->baseUrl().toString(), central);
    m_urlLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_urlLabel->setStyleSheet("font-family: Menlo, 'Courier New'; color: #1d4ed8;");
    layout->addWidget(m_urlLabel);

    auto *buttonRow = new QHBoxLayout();
    m_openButton = new QPushButton("Open reviewer", central);
    auto *quitButton = new QPushButton("Quit", central);
    buttonRow->addWidget(m_openButton);
    buttonRow->addWidget(quitButton);
    buttonRow->addStretch();
    layout->addLayout(buttonRow);
    layout->addStretch();

    setCentralWidget(central);

    connect(m_openButton, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(m_server->baseUrl()); });
    connect(quitButton, &QPushButton::clicked, this, &QWidget::close);

    QDesktopServices::openUrl(m_server->baseUrl());
}

} // namespace Reviewer
