#include "fake_jira.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QTcpSocket>
#include <QUrl>

using namespace Qt::StringLiterals;

namespace
{
QByteArray commentPath(const QString& ticket, const QString& id)
{
    return "/rest/api/3/issue/" + ticket.toLatin1() + "/comment/" + id.toLatin1();
}
} // namespace

FakeJira::FakeJira(QObject* parent) : QTcpServer(parent)
{
    connect(this, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket* socket = nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                m_buffers.remove(socket);
                socket->deleteLater();
            });
        }
    });
}

QUrl FakeJira::address() const
{
    return QUrl(u"http://127.0.0.1:%1"_s.arg(serverPort()));
}

void FakeJira::setComment(const QString& ticket, const QJsonObject& comment)
{
    m_comments[commentPath(ticket, comment["id"_L1].toString())] = comment;
}

QJsonObject FakeJira::comment(const QString& ticket, const QString& id) const
{
    return m_comments.value(commentPath(ticket, id));
}

void FakeJira::failNext(const QByteArray& method, const Failure& failure)
{
    m_failures[method] = failure;
}

void FakeJira::read(QTcpSocket* socket)
{
    QByteArray& buffer = m_buffers[socket];
    buffer += socket->readAll();
    const qsizetype headEnd = buffer.indexOf("\r\n\r\n");
    if (headEnd < 0)
        return;

    Request request;
    const QList<QByteArray> lines = buffer.first(headEnd).split('\n');
    const QList<QByteArray> start = lines.first().trimmed().split(' ');
    request.method = start.value(0);
    request.path = start.value(1);
    for (const QByteArray& line : lines.sliced(1)) {
        const qsizetype colon = line.indexOf(':');
        request.headers[line.first(colon).toLower()] = line.sliced(colon + 1).trimmed();
    }
    const qsizetype length = request.headers.value("content-length").toLongLong();
    if (buffer.size() < headEnd + 4 + length)
        return;
    request.body = QJsonDocument::fromJson(buffer.sliced(headEnd + 4, length)).object();
    buffer.remove(0, headEnd + 4 + length);
    m_requests.append(request);
    answer(socket, request);
}

void FakeJira::answer(QTcpSocket* socket, const Request& request)
{
    const Failure failure = m_failures.take(request.method);
    if (failure.dropConnection) {
        socket->abort();
        return;
    }
    if (failure.status) {
        send(socket, failure.status, failure.body,
             failure.retryAfter.isEmpty() ? QByteArray()
                                          : "Retry-After: " + failure.retryAfter + "\r\n");
        return;
    }
    if (request.headers.value("authorization").isEmpty()) {
        send(socket, 401, R"({"errorMessages":["Sign in first"]})");
        return;
    }
    const auto found = m_comments.find(request.path);
    if (found == m_comments.end()) {
        send(socket, 404, R"({"errorMessages":["Not found"],"errors":{}})");
        return;
    }
    const QJsonObject audience = request.body["visibility"_L1].toObject();
    if (audience.contains("value"_L1) && audience.contains("identifier"_L1)) {
        send(
            socket, 400,
            R"({"errorMessages":["The body parameters 'value' and 'identifier' are mutually exclusive."],"errors":{}})");
        return;
    }
    if (request.method == "PUT") {
        QJsonObject changed = *found;
        changed["body"_L1] = request.body["body"_L1];
        changed["updated"_L1] = u"2026-12-22T12:00:%1.000+0000"_s.arg(++m_changes, 2, 10, u'0');
        // Jira removes the audience limit when an update leaves it out.
        changed.remove("visibility"_L1);
        if (request.body.contains("visibility"_L1))
            changed["visibility"_L1] = request.body["visibility"_L1];
        *found = changed;
    }
    if (!failure.neverAnswer)
        send(socket, 200, QJsonDocument(*found).toJson(QJsonDocument::Compact));
}

void FakeJira::send(QTcpSocket* socket, int status, const QByteArray& body,
                    const QByteArray& headers)
{
    socket->write("HTTP/1.1 " + QByteArray::number(status) +
                  " Reply\r\nContent-Type: application/json\r\nContent-Length: " +
                  QByteArray::number(body.size()) + "\r\n" + headers + "\r\n" + body);
}
