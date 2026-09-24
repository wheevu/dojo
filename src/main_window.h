#pragma once

#include <QMainWindow>

class QLabel;
class QPushButton;

namespace Reviewer {

class WebAppServer;
class WebBridge;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QString repoRoot, QWidget *parent = nullptr);

private:
    void writeServerStateFile();

    QString m_repoRoot;
    WebBridge *m_bridge = nullptr;
    WebAppServer *m_server = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_urlLabel = nullptr;
    QPushButton *m_openButton = nullptr;
};

} // namespace Reviewer
