#include "web_app_server.h"

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QUrl>

namespace Reviewer {

namespace {

QByteArray statusText(int statusCode)
{
    switch (statusCode) {
    case 200:
        return "OK";
    case 400:
        return "Bad Request";
    case 404:
        return "Not Found";
    default:
        return "Internal Server Error";
    }
}

QByteArray buildHttpResponse(int statusCode, const QByteArray &contentType, const QByteArray &body)
{
    QByteArray response;
    response += "HTTP/1.1 " + QByteArray::number(statusCode) + ' ' + statusText(statusCode) + "\r\n";
    response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "Connection: close\r\n\r\n";
    response += body;
    return response;
}

QVariant parseJsonBody(const QByteArray &body)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(body, &error);
    if (error.error != QJsonParseError::NoError) {
        return {};
    }

    if (document.isObject()) {
        return document.object().toVariantMap();
    }
    if (document.isArray()) {
        return document.array().toVariantList();
    }
    return {};
}

} // namespace

WebAppServer::WebAppServer(WebBridge *bridge, QString staticRoot, QObject *parent)
    : QObject(parent)
    , m_bridge(bridge)
    , m_staticRoot(std::move(staticRoot))
{
    connect(&m_server, &QTcpServer::newConnection, this, &WebAppServer::handleNewConnection);
}

bool WebAppServer::start(QString *errorMessage)
{
    if (m_server.listen(QHostAddress::LocalHost, 0)) {
        return true;
    }

    if (errorMessage) {
        *errorMessage = m_server.errorString();
    }
    return false;
}

QUrl WebAppServer::baseUrl() const
{
    return QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(m_server.serverPort()));
}

void WebAppServer::handleNewConnection()
{
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        auto *buffer = new QByteArray();

        connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer] {
            buffer->append(socket->readAll());
            if (!requestComplete(*buffer)) {
                return;
            }

            const HttpRequest request = parseRequest(*buffer);
            socket->write(handleRequest(request));
            socket->disconnectFromHost();
        });

        connect(socket, &QTcpSocket::disconnected, socket, [socket, buffer] {
            delete buffer;
            socket->deleteLater();
        });
    }
}

bool WebAppServer::requestComplete(const QByteArray &buffer) const
{
    const int headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        return false;
    }

    const QByteArray headers = buffer.left(headerEnd);
    int contentLength = 0;
    for (const QByteArray &line : headers.split('\n')) {
        const QByteArray trimmed = line.trimmed();
        if (trimmed.toLower().startsWith("content-length:")) {
            contentLength = trimmed.mid(sizeof("Content-Length:") - 1).trimmed().toInt();
            break;
        }
    }

    return buffer.size() >= headerEnd + 4 + contentLength;
}

WebAppServer::HttpRequest WebAppServer::parseRequest(const QByteArray &buffer) const
{
    HttpRequest request;
    const int headerEnd = buffer.indexOf("\r\n\r\n");
    const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
    if (lines.isEmpty()) {
        return request;
    }

    const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
    if (requestLine.size() >= 2) {
        request.method = requestLine.at(0).trimmed();
        request.path = QUrl::fromEncoded(requestLine.at(1).trimmed()).path();
        if (request.path.isEmpty()) {
            request.path = QStringLiteral("/");
        }
    }
    request.body = buffer.mid(headerEnd + 4);
    return request;
}

QByteArray WebAppServer::handleRequest(const HttpRequest &request)
{
    if (request.method == "GET" && (request.path == "/" || request.path == "/index.html")) {
        return staticResponse(QStringLiteral("index.html"), "text/html; charset=utf-8");
    }
    if (request.method == "GET" && request.path == "/styles.css") {
        return staticResponse(QStringLiteral("styles.css"), "text/css; charset=utf-8");
    }
    if (request.method == "GET" && request.path == "/app.js") {
        return staticResponse(QStringLiteral("app.js"), "application/javascript; charset=utf-8");
    }
    if (request.method == "GET" && request.path == "/api/bootstrap") {
        return jsonResponse(m_bridge->bootstrap());
    }
    if (request.method == "GET" && request.path == "/api/history") {
        return jsonResponse(QVariantMap{{"ok", true}, {"history", m_bridge->loadHistory()}});
    }
    if (request.method == "POST" && request.path == "/api/generate-test") {
        return jsonResponse(m_bridge->generateTest(parseJsonBody(request.body).toMap()));
    }
    if (request.method == "POST" && request.path == "/api/save-session") {
        return jsonResponse(m_bridge->saveSession(parseJsonBody(request.body).toMap()));
    }
    if (request.method == "POST" && request.path == "/api/open-url") {
        const QVariantMap payload = parseJsonBody(request.body).toMap();
        m_bridge->openUrl(payload.value("url").toString());
        return jsonResponse(QVariantMap{{"ok", true}});
    }

    return errorResponse(404, QStringLiteral("Route not found."));
}

QByteArray WebAppServer::staticResponse(const QString &resourcePath, const QByteArray &contentType) const
{
    QFile file(QDir(m_staticRoot).filePath(resourcePath));
    if (!file.open(QIODevice::ReadOnly)) {
        return errorResponse(404, QStringLiteral("Resource not found."));
    }
    return buildHttpResponse(200, contentType, file.readAll());
}

QByteArray WebAppServer::jsonResponse(const QVariant &payload, int statusCode) const
{
    QJsonDocument document;
    if (payload.canConvert<QVariantMap>()) {
        document = QJsonDocument::fromVariant(payload.toMap());
    } else if (payload.canConvert<QVariantList>()) {
        document = QJsonDocument::fromVariant(payload.toList());
    } else {
        document = QJsonDocument(QJsonObject{{"ok", false}, {"error", QStringLiteral("Invalid JSON payload")}});
    }

    return buildHttpResponse(statusCode, "application/json; charset=utf-8", document.toJson(QJsonDocument::Compact));
}

QByteArray WebAppServer::errorResponse(int statusCode, const QString &message) const
{
    return jsonResponse(QVariantMap{{"ok", false}, {"error", message}}, statusCode);
}

} // namespace Reviewer
