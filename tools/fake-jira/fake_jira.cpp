#include "fake_jira.h"

#include <QHostAddress>
#include <QJsonArray>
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

void FakeJira::setTickets(const QJsonObject& sample)
{
    m_sample = sample;
    // The board finds tickets by the number of their status.
    static const QStringList names{u"To do"_s, u"In progress"_s, u"In review"_s, u"Done"_s};
    QJsonArray issues;
    for (const QJsonValue& value : sample["issues"_L1].toArray()) {
        QJsonObject issue = value.toObject();
        QJsonObject fields = issue["fields"_L1].toObject();
        QJsonObject status = fields["status"_L1].toObject();
        status["id"_L1] = QString::number(names.indexOf(status["name"_L1].toString()) + 1);
        fields["status"_L1] = status;
        issue["fields"_L1] = fields;
        issues.append(issue);
    }
    m_sample["issues"_L1] = issues;
}

QJsonArray FakeJira::part(QLatin1StringView name, const QByteArray& usual) const
{
    return m_sample.contains(name) ? m_sample[name].toArray()
                                   : QJsonDocument::fromJson(usual).array();
}

QJsonDocument FakeJira::boardAnswer(const QByteArray& path) const
{
    if (path == "/rest/agile/1.0/board") {
        const QJsonArray boards =
            part("boards"_L1, R"([{"id":7,"name":"PAY board","type":"scrum"}])");
        return QJsonDocument(QJsonObject{{u"values"_s, boards}, {u"isLast"_s, true}});
    }
    if (path == "/rest/agile/1.0/board/7/configuration") {
        const QJsonArray columns = part("columns"_L1, R"([
            {"name":"To do","statuses":[{"id":"1"}]},
            {"name":"In progress","statuses":[{"id":"2"}]},
            {"name":"In review","statuses":[{"id":"3"}]},
            {"name":"Done","statuses":[{"id":"4"}]}])");
        return QJsonDocument(
            QJsonObject{{u"id"_s, 7}, {u"columnConfig"_s, QJsonObject{{u"columns"_s, columns}}}});
    }
    if (path == "/rest/agile/1.0/board/7/sprint") {
        const QJsonArray sprints = part("sprints"_L1, R"([{"id":31,"name":"Payments 31",
            "state":"active","startDate":"2026-12-14T12:00:00.000Z",
            "endDate":"2026-12-28T12:00:00.000Z"}])");
        return QJsonDocument(QJsonObject{{u"values"_s, sprints}, {u"isLast"_s, true}});
    }
    if (path == "/rest/software/1.0/board/7/issue" ||
        path == "/rest/software/1.0/board/7/sprint/31/issue")
        return QJsonDocument(
            QJsonObject{{u"issues"_s, m_sample["issues"_L1]}, {u"isLast"_s, true}});
    return {};
}

QJsonDocument FakeJira::ticketAnswer(const Request& request) const
{
    const QByteArray path = request.path.first(
        request.path.contains('?') ? request.path.indexOf('?') : request.path.size());
    const QJsonArray issues = m_sample["issues"_L1].toArray();
    if (path == "/rest/api/3/project/search")
        return QJsonDocument(
            QJsonObject{{u"values"_s, m_sample["spaces"_L1]}, {u"isLast"_s, true}});
    if (path == "/rest/api/3/myself")
        return QJsonDocument(
            QJsonObject{{u"accountId"_s, u"fake-person"_s}, {u"displayName"_s, u"Mara Roth"_s}});
    if (path == "/rest/api/3/filter/favourite")
        return QJsonDocument(
            part("filters"_L1, R"([{"name":"High priority","jql":"priority = High"}])"));
    if (path == "/rest/api/3/status")
        return QJsonDocument::fromJson(R"([
            {"id":"1","name":"To do","statusCategory":{"key":"new"}},
            {"id":"2","name":"In progress","statusCategory":{"key":"indeterminate"}},
            {"id":"3","name":"In review","statusCategory":{"key":"indeterminate"}},
            {"id":"4","name":"Done","statusCategory":{"key":"done"}}])");
    if (path == "/rest/api/3/issue/bulkfetch") {
        // Tickets that are gone are left out, like Jira does.
        QJsonArray found;
        for (const QJsonValue& issue : issues) {
            if (request.body["issueIdsOrKeys"_L1].toArray().contains(issue["key"_L1]))
                found.append(issue);
        }
        return QJsonDocument(QJsonObject{{u"issues"_s, found}});
    }
    if (const QJsonDocument board = boardAnswer(path); !board.isNull())
        return board;
    if (path == "/rest/api/3/search/jql") {
        // The token is where the next page starts. Jira sends 50 tickets when no number is asked.
        const int from = request.body["nextPageToken"_L1].toString().toInt();
        const int size = std::min(request.body["maxResults"_L1].toInt(50), 100);
        QJsonArray page;
        for (int i = from; i < std::min(from + size, int(issues.size())); ++i)
            page.append(issues[i]);
        QJsonObject answer{{u"issues"_s, page}, {u"isLast"_s, from + size >= issues.size()}};
        if (from + size < issues.size())
            answer["nextPageToken"_L1] = QString::number(from + size);
        return QJsonDocument(answer);
    }
    for (const QJsonValue& value : issues) {
        QJsonObject issue = value.toObject();
        if (path != "/rest/api/3/issue/" + issue["key"_L1].toString().toLatin1())
            continue;
        issue["names"_L1] = m_sample["names"_L1];
        issue["schema"_L1] = m_sample["schema"_L1];
        return QJsonDocument(issue);
    }
    return {};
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
    if (!answerFirst(socket, request))
        answer(socket, request);
}

void FakeJira::answer(QTcpSocket* socket, const Request& request)
{
    Failure failure = m_failures.take(request.method);
    if (failure.after > 0) {
        --failure.after;
        m_failures[request.method] = std::exchange(failure, {});
    }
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
    if (const QJsonDocument reply = ticketAnswer(request); !reply.isNull()) {
        send(socket, 200, reply.toJson(QJsonDocument::Compact));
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
