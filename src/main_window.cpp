#include "main_window.h"

#include "app_paths.h"
#include "web_app_server.h"
#include "web_bridge.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace Reviewer {

namespace {

// The same URL on every launch lets a browser keep an old document forever.
// A per-launch query makes each open a fresh page load.
QUrl freshSessionUrl(const QUrl &base)
{
    QUrl url = base;
    url.setQuery(QStringLiteral("v=%1").arg(QDateTime::currentMSecsSinceEpoch()));
    return url;
}

} // namespace

MainWindow::MainWindow(QString repoRoot, QWidget *parent)
    : QMainWindow(parent)
    , m_repoRoot(std::move(repoRoot))
{
    setWindowTitle("dojo reviewer");
    resize(560, 320);

    m_bridge = new WebBridge(m_repoRoot, this);
    m_server = new WebAppServer(m_bridge, QDir(m_repoRoot).filePath(QStringLiteral("web")), this);

    QString errorMessage;
    if (!m_server->start(&errorMessage)) {
        QMessageBox::critical(this, "dojo reviewer", QStringLiteral("Could not start local app server.\n\n%1").arg(errorMessage));
        return;
    }

    writeServerStateFile();

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(14);

    auto *title = new QLabel("dojo reviewer", central);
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

    connect(m_openButton, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(freshSessionUrl(m_server->baseUrl())); });
    connect(quitButton, &QPushButton::clicked, this, &QWidget::close);

    QDesktopServices::openUrl(freshSessionUrl(m_server->baseUrl()));
}

void MainWindow::writeServerStateFile()
{
    const QString sessionsRoot = AppPaths::sessionsRoot(m_repoRoot);
    QDir().mkpath(sessionsRoot);

    const QString statePath = QDir(sessionsRoot).filePath(QStringLiteral(".server.json"));

    QJsonObject state;
    state["pid"] = static_cast<qint64>(QCoreApplication::applicationPid());
    state["port"] = m_server->baseUrl().port();
    state["url"] = m_server->baseUrl().toString();
    state["startedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);

    QFile stateFile(statePath);
    if (stateFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        stateFile.write(QJsonDocument(state).toJson(QJsonDocument::Compact));
    }

    connect(qApp, &QCoreApplication::aboutToQuit, this, [statePath] {
        QFile::remove(statePath);
    });
}

} // namespace Reviewer
