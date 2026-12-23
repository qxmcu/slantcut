#include "api/sign_in_callback.h"

#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace
{
constexpr qsizetype longestRequest = 32 * 1024;
// For the browser to fetch the last page.
constexpr std::chrono::seconds lastPageTime(10);
constexpr std::chrono::seconds requestTime(15);
constexpr int mostConnections = 16;
} // namespace

SignInCallback::SignInCallback(const QByteArray& state, const BrowserPages& pages, QObject* parent)
    : QObject(parent), m_state(state), m_pages(pages)
{
}

bool SignInCallback::listen(quint16 port)
{
    // Browsers try either address for "localhost".
    for (const QHostAddress::SpecialAddress address :
         {QHostAddress::LocalHost, QHostAddress::LocalHostIPv6}) {
        auto* server = new QTcpServer(this);
        server->setMaxPendingConnections(mostConnections);
        connect(server, &QTcpServer::newConnection, this, [this, server] { accept(server); });
        if (server->listen(QHostAddress(address), port)) {
            m_servers.append(server);
            continue;
        }
        const bool isBusy = server->serverError() == QAbstractSocket::AddressInUseError ||
                            server->serverError() == QAbstractSocket::SocketAccessError;
        delete server;
        // A computer can have IPv6 turned off, but not IPv4.
        if (isBusy || address == QHostAddress::LocalHost) {
            qDeleteAll(std::exchange(m_servers, {}));
            return false;
        }
    }
    return true;
}

void SignInCallback::accept(QTcpServer* server)
{
    while (QTcpSocket* socket = server->nextPendingConnection()) {
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        QTimer::singleShot(requestTime, socket, [this, socket] {
            if (socket != m_browser)
                socket->abort();
        });
    }
}

void SignInCallback::read(QTcpSocket* socket)
{
    if (socket == m_browser)
        return;
    const QByteArray head = socket->peek(longestRequest);
    const qsizetype end = head.indexOf("\r\n\r\n");
    if (end < 0) {
        if (head.size() >= longestRequest)
            socket->abort();
        return;
    }
    socket->readAll();
    const QList<QByteArray> lines = head.first(end).split('\n');
    const QList<QByteArray> start = lines.first().trimmed().split(' ');
    const QByteArray port = QByteArray::number(socket->localPort());
    // A web page can point its own name at this computer. Its requests name that page.
    const bool isForUs = std::ranges::any_of(lines, [&](const QByteArray& line) {
        return line.trimmed().compare("host: localhost:" + port, Qt::CaseInsensitive) == 0;
    });
    const QUrl url(QString::fromLatin1(start.value(1)));
    if (start.value(0) != "GET" || !isForUs) {
        send(socket, "400 Bad Request", {});
        return;
    }
    const std::pair<QString, const QByteArray*> pages[]{{u"/signed-in"_s, &m_pages.signedIn},
                                                        {u"/cancelled"_s, &m_pages.cancelled},
                                                        {u"/failed"_s, &m_pages.failed}};
    for (const auto& [path, page] : pages) {
        if (url.path() == path) {
            send(socket, "200 OK", {}, *page);
            return;
        }
    }
    if (url.path() != u"/callback") {
        send(socket, "404 Not Found", {});
        return;
    }
    const QUrlQuery query(url);
    const auto value = [&](const QString& name) {
        return query.queryItemValue(name, QUrl::FullyDecoded).replace(u'+', u' ');
    };
    // Someone else could have sent this, so the sign-in goes on waiting for the right one.
    if (m_hasAnswer || query.queryItemValue(u"state"_s, QUrl::FullyDecoded).toLatin1() != m_state) {
        send(socket, "400 Bad Request", {}, m_pages.failed);
        return;
    }
    m_hasAnswer = true;
    m_browser = socket;
    const QByteArray code = query.queryItemValue(u"code"_s, QUrl::FullyDecoded).toLatin1();
    if (code.isEmpty())
        emit refused(value(u"error"_s), value(u"error_description"_s));
    else
        emit codeArrived(code);
}

void SignInCallback::finish(Page page)
{
    if (!m_browser) {
        deleteLater();
        return;
    }
    // Another address keeps the code out of the address bar and the history.
    const QByteArray path = page == Page::SignedIn    ? "/signed-in"
                            : page == Page::Cancelled ? "/cancelled"
                                                      : "/failed";
    send(std::exchange(m_browser, nullptr), "303 See Other", "Location: " + path + "\r\n");
    QTimer::singleShot(lastPageTime, this, &QObject::deleteLater);
}

void SignInCallback::send(QTcpSocket* socket, const QByteArray& status, const QByteArray& headers,
                          const QByteArray& body)
{
    socket->write("HTTP/1.1 " + status +
                  "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                  QByteArray::number(body.size()) +
                  "\r\nConnection: close\r\nCache-Control: no-store\r\n"
                  "Referrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n"
                  "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
                  "img-src data:; font-src data:; frame-ancestors 'none'\r\n" +
                  headers + "\r\n" + body);
    socket->disconnectFromHost();
}
