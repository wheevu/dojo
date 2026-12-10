#pragma once

#include "web_bridge.h"

#include <QObject>
#include <QTcpServer>

namespace Reviewer {

class WebAppServer : public QObject {
    Q_OBJECT

public:
    explicit WebAppServer(WebBridge *bridge, QString staticRoot, QObject *parent = nullptr);

    bool start(QString *errorMessage = nullptr);
    QUrl baseUrl() const;

private:
    struct HttpRequest {
        QByteArray method;
        QString path;
        QByteArray body;
        QByteArray host;
        QByteArray origin;
        QByteArray contentType;
    };

    void handleNewConnection();
    bool requestComplete(const QByteArray &buffer) const;
    HttpRequest parseRequest(const QByteArray &buffer) const;
    QByteArray handleRequest(const HttpRequest &request);
    QByteArray staticResponse(const QString &resourcePath, const QByteArray &contentType) const;
    QByteArray assetVersion(const QString &resourcePath) const;
    QByteArray jsonResponse(const QVariant &payload, int statusCode = 200) const;
    QByteArray errorResponse(int statusCode, const QString &message) const;

    WebBridge *m_bridge = nullptr;
    QTcpServer m_server;
    QString m_staticRoot;
};

} // namespace Reviewer
