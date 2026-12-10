#include "web_app_server.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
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
    case 403:
        return "Forbidden";
    case 413:
        return "Content Too Large";
    case 415:
        return "Unsupported Media Type";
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
            if (buffer->size() > 1024 * 1024) {
                socket->write(errorResponse(413, QStringLiteral("This request is too large. Keep it under 1 MiB.")));
                socket->disconnectFromHost();
                return;
            }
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
    for (int i=1;i<lines.size();++i) {
        const QByteArray line=lines.at(i).trimmed(); const int colon=line.indexOf(':'); if(colon<0)continue;
        const QByteArray key=line.left(colon).trimmed().toLower(); const QByteArray value=line.mid(colon+1).trimmed();
        if(key=="host")request.host=value; else if(key=="origin")request.origin=value; else if(key=="content-type")request.contentType=value;
    }
    return request;
}

QByteArray WebAppServer::handleRequest(const HttpRequest &request)
{
    const QByteArray expectedHost=QByteArray("127.0.0.1:")+QByteArray::number(m_server.serverPort());
    const QByteArray localHost=QByteArray("localhost:")+QByteArray::number(m_server.serverPort());
    if(request.path.startsWith("/api/") && request.host.toLower()!=expectedHost && request.host.toLower()!=localHost)
        return errorResponse(403,QStringLiteral("Host is not allowed."));
    if(request.method=="POST" && request.path.startsWith("/api/") && request.contentType.toLower().split(';').first().trimmed()!="application/json")
        return errorResponse(415,QStringLiteral("POST API requests must use application/json."));
    if(request.method=="POST" && request.path.startsWith("/api/") && !request.origin.isEmpty()) {
        const QByteArray expectedOrigin=QByteArray("http://127.0.0.1:")+QByteArray::number(m_server.serverPort());
        const QByteArray localhostOrigin = QByteArray("http://") + localHost;
        if(request.origin!=expectedOrigin && request.origin!=localhostOrigin)return errorResponse(403,QStringLiteral("Origin is not allowed."));
    }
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
    if (request.method == "GET" && request.path == "/api/ring/status") {
        return jsonResponse(m_bridge->ringStatus());
    }
    if (request.method == "GET" && request.path == "/api/assistant/job") return jsonResponse(m_bridge->assistantJob());
    if (request.method == "POST" && request.path == "/api/ring/start") {
        return jsonResponse(m_bridge->ringStart(parseJsonBody(request.body).toMap()));
    }
    if (request.method == "POST" && request.path == "/api/ring/help") {
        return jsonResponse(m_bridge->ringHelp(parseJsonBody(request.body).toMap()));
    }
    if (request.method == "POST" && request.path == "/api/ring/save") return jsonResponse(m_bridge->ringSave(parseJsonBody(request.body).toMap()));
    if (request.method == "POST" && request.path == "/api/ring/check") return jsonResponse(m_bridge->ringCheck(parseJsonBody(request.body).toMap()));
    if (request.method == "POST" && request.path == "/api/assistant/cancel") return jsonResponse(m_bridge->assistantCancel(parseJsonBody(request.body).toMap()));
    if (request.method == "POST" && request.path == "/api/ring/close") {
        return jsonResponse(m_bridge->ringClose(parseJsonBody(request.body).toMap()));
    }
    if (request.method == "POST" && request.path == "/api/ring/discard") {
        return jsonResponse(m_bridge->ringDiscard(parseJsonBody(request.body).toMap()));
    }
    if (request.method == "POST" && request.path == "/api/assistant/ask") {
        return jsonResponse(m_bridge->assistantAsk(parseJsonBody(request.body).toMap()));
    }

    return errorResponse(404, QStringLiteral("Route not found."));
}

QByteArray WebAppServer::staticResponse(const QString &resourcePath, const QByteArray &contentType) const
{
    QFile file(QDir(m_staticRoot).filePath(resourcePath));
    if (!file.open(QIODevice::ReadOnly)) {
        return errorResponse(404, QStringLiteral("Resource not found."));
    }
    QByteArray body = file.readAll();
    // A restored browser tab can keep an old document alive indefinitely. The
    // page therefore links its assets with the file mtime, so even that tab
    // fetches the current stylesheet and script the next time it loads.
    if (resourcePath == QLatin1String("index.html")) {
        body.replace("href=\"styles.css\"", "href=\"styles.css?v=" + assetVersion(QStringLiteral("styles.css")) + "\"");
        body.replace("src=\"app.js\"", "src=\"app.js?v=" + assetVersion(QStringLiteral("app.js")) + "\"");
    }
    return buildHttpResponse(200, contentType, body);
}

QByteArray WebAppServer::assetVersion(const QString &resourcePath) const
{
    const QFileInfo info(QDir(m_staticRoot).filePath(resourcePath));
    return QByteArray::number(info.lastModified().toMSecsSinceEpoch());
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
