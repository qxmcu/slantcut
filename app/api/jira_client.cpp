#include "api/jira_client.h"

#include "core/adf_document.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QSslConfiguration>

using namespace Qt::StringLiterals;

namespace
{
constexpr qsizetype mostTickets = 500;
constexpr int pageSize = 100;
// About what fits on the screen. Jira answers a small request sooner.
constexpr int firstPageSize = 20;

QString commentPath(const QString& ticket, const QString& id)
{
    return u"/rest/api/3/issue/%1/comment/%2"_s.arg(
        QString::fromLatin1(QUrl::toPercentEncoding(ticket)),
        QString::fromLatin1(QUrl::toPercentEncoding(id)));
}

// Delivers a reply on the receiver's thread, unless the receiver has been deleted.
template <typename Value>
std::function<void(const Value&)> deliver(QObject* receiver, std::function<void(const Value&)> done)
{
    return [target = QPointer<QObject>(receiver), done = std::move(done)](const Value& value) {
        if (target)
            QMetaObject::invokeMethod(target, [done, value] { done(value); }, Qt::QueuedConnection);
    };
}
} // namespace

JiraClient::JiraClient(const QUrl& api, const QByteArray& authorization, QObject* parent)
    : JiraClient(
          api,
          [authorization](const QByteArray& refused, QObject*, const Permit& done) {
              if (refused.isEmpty())
                  done({}, authorization);
              else
                  done(JiraError::signedOut(), {});
          },
          parent)
{
}

JiraClient::JiraClient(const QUrl& api, Login login, QObject* parent)
    : TicketSource(parent), m_api(api), m_login(std::move(login)), m_worker(new QObject)
{
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.setObjectName(u"Jira network"_s);
    m_thread.start();
    // A secure connection can take longer than Jira needs to answer, so it starts before the first
    // request.
    QMetaObject::invokeMethod(m_worker, [this] {
        m_network = new QNetworkAccessManager(m_worker);
        if (m_api.scheme() != u"https")
            return;
        // Without this Qt would open a second connection for the first request.
        QSslConfiguration secure = QSslConfiguration::defaultConfiguration();
        secure.setAllowedNextProtocols(
            {QSslConfiguration::ALPNProtocolHTTP2, QSslConfiguration::NextProtocolHttp1_1});
        m_network->connectToHostEncrypted(m_api.host(), quint16(m_api.port(443)), secure);
    });
}

JiraClient::~JiraClient()
{
    m_thread.quit();
    m_thread.wait();
}

void JiraClient::setTimeout(std::chrono::milliseconds timeout)
{
    QMetaObject::invokeMethod(m_worker, [this, timeout] { m_timeout = timeout; });
}

void JiraClient::send(const QByteArray& method, const QString& path, const QJsonObject& body,
                      Handler handler, const QUrlQuery& query)
{
    QUrl address = m_api;
    address.setPath(m_api.path() + path, QUrl::TolerantMode);
    address.setQuery(query);
    QNetworkRequest request(address);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    request.setHeader(QNetworkRequest::UserAgentHeader, JiraError::userAgent());
    // Following a redirect could send the login to another server.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    ask(method, request,
        body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact), {},
        std::move(handler));
}

void JiraClient::ask(const QByteArray& method, const QNetworkRequest& request,
                     const QByteArray& data, const QByteArray& refused, Handler handler)
{
    m_login(refused, m_worker, [=, this](const JiraError& error, const QByteArray& authorization) {
        if (error) {
            handler({error, {}});
            return;
        }
        QNetworkRequest allowed = request;
        allowed.setRawHeader("Authorization", authorization);
        allowed.setTransferTimeout(m_timeout);
        QNetworkReply* reply = m_network->sendCustomRequest(allowed, method, data);
        const auto clock = JiraError::watchClock(reply);
        connect(reply, &QNetworkReply::finished, m_worker, [=, this] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray content = reply->readAll();
            if (*clock) {
                handler({JiraError::wrongClock(), {}});
            } else if (reply->error() == QNetworkReply::OperationCanceledError ||
                       reply->error() == QNetworkReply::TimeoutError) {
                handler({JiraError::timeout(), {}});
            } else if (status == 0 || (status < 300 && reply->error() != QNetworkReply::NoError)) {
                handler({JiraError::offline(), {}});
            } else if (status == 401 && refused.isEmpty()) {
                // Jira did nothing yet, so the request can be sent again with a new login.
                ask(method, request, data, authorization, handler);
            } else if (status == 401) {
                handler({JiraError::accessRefused(), {}});
            } else if (status >= 300) {
                handler({JiraError::fromStatus(status, content,
                                               reply->rawHeader("Retry-After").toInt()),
                         {}});
            } else {
                const QJsonDocument document = QJsonDocument::fromJson(content);
                // Some requests answer with a list instead of an object.
                const QJsonObject json = document.isArray()
                                             ? QJsonObject{{u"values"_s, document.array()}}
                                             : document.object();
                if (json.isEmpty())
                    handler({JiraError::badReply(), {}});
                else
                    handler({{}, json});
            }
        });
    });
}

QString JiraClient::jql(const TicketQuery& query)
{
    using Kind = TicketQuery::Kind;
    switch (query.kind) {
    case Kind::Inbox:
        return u"(assignee = currentUser() OR reporter = currentUser()) AND "
               "statusCategory != Done ORDER BY updated DESC"_s;
    case Kind::MyIssues:
        return u"assignee = currentUser() AND statusCategory != Done ORDER BY updated DESC"_s;
    case Kind::Space:
        return u"project = \"%1\" ORDER BY updated DESC"_s.arg(query.value);
    case Kind::Filter:
        return query.value;
    case Kind::Starred:
        return {};
    case Kind::Search:
        break;
    }
    static const QRegularExpression key(u"^\\s*[A-Za-z][A-Za-z0-9_]*-\\d+\\s*$"_s);
    if (key.match(query.value).hasMatch())
        return u"issuekey = \"%1\""_s.arg(query.value.trimmed().toUpper());
    // Anything but letters and digits can have a meaning in a search.
    static const QRegularExpression other(u"[^\\p{L}\\p{N}]+"_s,
                                          QRegularExpression::UseUnicodePropertiesOption);
    QStringList parts;
    for (const QString& word : query.value.split(other, Qt::SkipEmptyParts))
        parts.append(u"summary ~ \"%1*\""_s.arg(word));
    return parts.isEmpty() ? QString() : parts.join(u" AND "_s) + u" ORDER BY updated DESC"_s;
}

void JiraClient::fetchTickets(const TicketQuery& query, QObject* receiver,
                              std::function<void(const TicketListReply&)> done)
{
    const QString words = jql(query);
    QMetaObject::invokeMethod(
        m_worker, [this, words, query, done = deliver(receiver, std::move(done))] {
            if (query.kind == TicketQuery::Kind::Starred) {
                fetchStarred(query.starred, {}, done);
            } else if (words.isEmpty()) {
                done({});
            } else if (query.kind == TicketQuery::Kind::Search) {
                fetchPage(words, {}, {}, [done](const TicketListReply& reply) {
                    // Jira refuses the key of a ticket that does not exist.
                    done(reply.error.kind == JiraError::Kind::Refused ? TicketListReply() : reply);
                });
            } else {
                fetchPage(words, {}, {}, done);
            }
        });
}

void JiraClient::fetchStarred(const QStringList& keys, const TicketListReply& soFar,
                              std::function<void(const TicketListReply&)> done)
{
    if (keys.isEmpty()) {
        done(soFar);
        return;
    }
    // A search fails when one of the tickets is gone. This request leaves it out instead.
    constexpr qsizetype mostAtOnce = 100;
    const QJsonObject request{
        {u"issueIdsOrKeys"_s,
         QJsonArray::fromStringList(keys.first(std::min(mostAtOnce, keys.size())))},
        {u"fields"_s, QJsonArray::fromStringList(jira::summaryFields())},
    };
    send("POST", u"/rest/api/3/issue/bulkfetch"_s, request, [=, this](const Reply& reply) {
        if (reply.error) {
            done({reply.error});
            return;
        }
        TicketListReply all = soFar;
        for (const QJsonValue& issue : reply.json["issues"_L1].toArray())
            all.tickets.append(jira::readSummary(issue.toObject()));
        fetchStarred(keys.sliced(std::min(mostAtOnce, keys.size())), all, done);
    });
}

void JiraClient::fetchPage(const QString& jql, const QString& page, const TicketListReply& soFar,
                           std::function<void(const TicketListReply&)> done)
{
    QJsonObject request{
        {u"jql"_s, jql},
        {u"maxResults"_s, page.isEmpty() ? firstPageSize : pageSize},
        {u"fields"_s, QJsonArray::fromStringList(jira::summaryFields())},
    };
    if (!page.isEmpty())
        request["nextPageToken"_L1] = page;
    // Sent in the body, so that search words do not end up in the logs of servers on the way.
    send("POST", u"/rest/api/3/search/jql"_s, request, [=, this](const Reply& reply) {
        if (reply.error) {
            done({reply.error});
            return;
        }
        TicketListReply all = soFar;
        for (const QJsonValue& issue : reply.json["issues"_L1].toArray())
            all.tickets.append(jira::readSummary(issue.toObject()));
        const QString next = reply.json["nextPageToken"_L1].toString();
        if (next.isEmpty() || all.tickets.size() >= mostTickets) {
            all.hasMore = !next.isEmpty();
            done(all);
        } else {
            if (page.isEmpty())
                done({.tickets = all.tickets, .hasMore = true, .isPartial = true});
            fetchPage(jql, next, all, done);
        }
    });
}

void JiraClient::fetchTicket(const QString& key, QObject* receiver,
                             std::function<void(const TicketReply&)> done)
{
    QMetaObject::invokeMethod(m_worker, [this, key, done = deliver(receiver, std::move(done))] {
        send(
            "GET", u"/rest/api/3/issue/"_s + QString::fromLatin1(QUrl::toPercentEncoding(key)), {},
            [done](const Reply& reply) {
                done({reply.error, reply.error ? Ticket() : jira::readTicket(reply.json)});
            },
            QUrlQuery{{u"fields"_s, u"*all"_s}, {u"expand"_s, u"names,schema,changelog"_s}});
    });
}

void JiraClient::fetchSpaces(QObject* receiver, std::function<void(const SpacesReply&)> done)
{
    QMetaObject::invokeMethod(m_worker, [this, done = deliver(receiver, std::move(done))] {
        send(
            "GET", u"/rest/api/3/project/search"_s, {},
            [done](const Reply& reply) {
                QList<Space> spaces;
                for (const QJsonValue& value : reply.json["values"_L1].toArray()) {
                    const QJsonObject space = value.toObject();
                    spaces.append({space["key"_L1].toString(), space["name"_L1].toString(),
                                   space["style"_L1].toString() == u"next-gen"});
                }
                done({reply.error, spaces});
            },
            QUrlQuery{{u"orderBy"_s, u"-lastIssueUpdatedTime"_s}, {u"maxResults"_s, u"10"_s}});
    });
}

void JiraClient::fetchFilters(QObject* receiver, std::function<void(const FiltersReply&)> done)
{
    QMetaObject::invokeMethod(m_worker, [this, done = deliver(receiver, std::move(done))] {
        send("GET", u"/rest/api/3/filter/favourite"_s, {}, [done](const Reply& reply) {
            QList<SavedFilter> filters;
            for (const QJsonValue& value : reply.json["values"_L1].toArray()) {
                const QJsonObject filter = value.toObject();
                filters.append({filter["name"_L1].toString(), filter["jql"_L1].toString()});
            }
            done({reply.error, filters});
        });
    });
}

void JiraClient::fetchPerson(QObject* receiver, std::function<void(const PersonReply&)> done)
{
    QMetaObject::invokeMethod(m_worker, [this, done = deliver(receiver, std::move(done))] {
        send("GET", u"/rest/api/3/myself"_s, {}, [done](const Reply& reply) {
            done({reply.error, reply.json["displayName"_L1].toString()});
        });
    });
}

void JiraClient::findBoard(const QString& space, std::function<void(const BoardReply&)> done)
{
    send(
        "GET", u"/rest/agile/1.0/board"_s, {},
        [done](const Reply& reply) {
            const QJsonArray boards = reply.json["values"_L1].toArray();
            if (reply.error || boards.isEmpty()) {
                done({reply.error, {}});
                return;
            }
            const QJsonObject first = boards.first().toObject();
            done({{},
                  {.id = first["id"_L1].toInt(),
                   .name = first["name"_L1].toString(),
                   .hasSprints = first["type"_L1].toString() != u"kanban"}});
        },
        QUrlQuery{{u"projectKeyOrId"_s, space}, {u"maxResults"_s, u"1"_s}});
}

void JiraClient::fetchBoardId(const QString& space, QObject* receiver,
                              std::function<void(int)> done)
{
    const std::function<void(const int&)> answer = done;
    QMetaObject::invokeMethod(m_worker, [this, space, done = deliver(receiver, answer)] {
        findBoard(space, [done](const BoardReply& reply) { done(reply.board.id); });
    });
}

// A board is five small requests: which board, its columns, the groups of their statuses, the
// running sprint and the tickets.
void JiraClient::fetchBoard(const QString& space, QObject* receiver,
                            std::function<void(const BoardReply&)> done)
{
    QMetaObject::invokeMethod(m_worker, [this, space, done = deliver(receiver, std::move(done))] {
        findBoard(space, [this, done](const BoardReply& reply) {
            if (reply.error || reply.board.id == 0)
                done(reply);
            else
                fetchColumns(reply.board, done);
        });
    });
}

void JiraClient::fetchColumns(Board board, std::function<void(const BoardReply&)> done)
{
    const QString path = u"/rest/agile/1.0/board/%1/configuration"_s.arg(board.id);
    send("GET", path, {}, [this, board, done](const Reply& reply) mutable {
        if (reply.error) {
            done({reply.error, {}});
            return;
        }
        for (const QJsonValue& value :
             reply.json["columnConfig"_L1].toObject()["columns"_L1].toArray()) {
            BoardColumn column{.name = value["name"_L1].toString(), .statusIds = {}};
            for (const QJsonValue& status : value["statuses"_L1].toArray())
                column.statusIds.append(status["id"_L1].toString());
            board.columns.append(column);
        }
        send("GET", u"/rest/api/3/status"_s, {}, [this, board, done](const Reply& answer) mutable {
            if (answer.error) {
                done({answer.error, {}});
                return;
            }
            QHash<QString, StatusGroup> groups;
            for (const QJsonValue& status : answer.json["values"_L1].toArray())
                groups[status["id"_L1].toString()] = jira::readGroup(status.toObject());
            for (BoardColumn& column : board.columns)
                column.group = groups.value(column.statusIds.value(0));
            fetchSprint(board, done);
        });
    });
}

void JiraClient::fetchSprint(Board board, std::function<void(const BoardReply&)> done)
{
    const QString tickets = u"/rest/software/1.0/board/%1"_s.arg(board.id);
    if (!board.hasSprints) {
        fetchBoardTickets(board, tickets + u"/issue"_s, {}, done);
        return;
    }
    send(
        "GET", u"/rest/agile/1.0/board/%1/sprint"_s.arg(board.id), {},
        [this, board, tickets, done](const Reply& reply) mutable {
            // A space managed by its team can have sprints turned off.
            if (reply.error.kind == JiraError::Kind::Refused) {
                board.hasSprints = false;
                fetchBoardTickets(board, tickets + u"/issue"_s, {}, done);
                return;
            }
            const QJsonArray sprints = reply.json["values"_L1].toArray();
            if (reply.error || sprints.isEmpty()) {
                done({reply.error, board});
                return;
            }
            const QJsonObject sprint = sprints.first().toObject();
            const auto day = [&](QLatin1StringView name) {
                return QDateTime::fromString(sprint[name].toString(), Qt::ISODateWithMs)
                    .toLocalTime()
                    .date();
            };
            board.sprint = sprint["name"_L1].toString();
            board.start = day("startDate"_L1);
            board.end = day("endDate"_L1);
            fetchBoardTickets(
                board, tickets + u"/sprint/%1/issue"_s.arg(sprint["id"_L1].toInteger()), {}, done);
        },
        QUrlQuery{{u"state"_s, u"active"_s}});
}

void JiraClient::fetchBoardTickets(Board board, const QString& path, const QString& page,
                                   std::function<void(const BoardReply&)> done)
{
    QUrlQuery query{{u"maxResults"_s, u"100"_s}, {u"fields"_s, jira::summaryFields().join(u',')}};
    if (!page.isEmpty())
        query.addQueryItem(u"nextPageToken"_s, QString::fromLatin1(QUrl::toPercentEncoding(page)));
    send(
        "GET", path, {},
        [this, board, path, done](const Reply& reply) mutable {
            if (reply.error) {
                done({reply.error, {}});
                return;
            }
            for (const QJsonValue& issue : reply.json["issues"_L1].toArray()) {
                board.tickets.append(jira::readSummary(issue.toObject()));
                const QString& person = board.tickets.last().assignee;
                if (!person.isEmpty() && !board.people.contains(person))
                    board.people.append(person);
            }
            const QString next = reply.json["nextPageToken"_L1].toString();
            const bool isLast = next.isEmpty() || reply.json["isLast"_L1].toBool();
            board.hasMore = !isLast;
            if (isLast || board.tickets.size() >= mostTickets)
                done({{}, board});
            else
                fetchBoardTickets(board, path, next, done);
        },
        query);
}

void JiraClient::fetchComment(const QString& ticket, const QString& id, QObject* receiver,
                              std::function<void(const CommentReply&)> done)
{
    const QString path = commentPath(ticket, id);
    QMetaObject::invokeMethod(m_worker, [this, path, done = deliver(receiver, std::move(done))] {
        send("GET", path, {},
             [done](const Reply& reply) { done({reply.error, jira::readComment(reply.json)}); });
    });
}

void JiraClient::saveComment(const QString& ticket, const Comment& base, const QJsonObject& body,
                             QObject* receiver, std::function<void(const SaveCommentReply&)> done)
{
    using Result = SaveCommentReply::Result;
    const QString path = commentPath(ticket, base.id);
    QMetaObject::invokeMethod(m_worker, [this, path, base, body,
                                         done = deliver(receiver, std::move(done))] {
        // Jira has no version check of its own for comments, so look just before writing.
        send("GET", path, {}, [this, path, base, body, done](const Reply& now) {
            if (now.error) {
                done({Result::Failed, now.error, {}});
                return;
            }
            const Comment theirs = jira::readComment(now.json);
            if (!adf::sameContent(theirs.body, base.body)) {
                done({Result::ChangedInJira, {}, theirs});
                return;
            }
            QJsonObject update{{u"body"_s, body}};
            // Send the same audience back, so a limited comment stays limited. Jira returns both
            // "value" and "identifier" but accepts only one of them.
            if (QJsonObject audience = now.json["visibility"_L1].toObject(); !audience.isEmpty()) {
                if (audience.contains("identifier"_L1))
                    audience.remove("value"_L1);
                update["visibility"_L1] = audience;
            }
            write(path, update, done);
        });
    });
}

void JiraClient::write(const QString& path, const QJsonObject& body,
                       std::function<void(const SaveCommentReply&)> done)
{
    using Result = SaveCommentReply::Result;
    send("PUT", path, body, [this, path, body, done](const Reply& reply) {
        if (!reply.error) {
            done({Result::Saved, {}, jira::readComment(reply.json)});
            return;
        }
        if (reply.error.kind != JiraError::Kind::Timeout &&
            reply.error.kind != JiraError::Kind::Offline) {
            done({Result::Failed, reply.error, {}});
            return;
        }
        // The change may have reached Jira before the connection failed.
        send("GET", path, {}, [body, done, error = reply.error](const Reply& now) {
            const Comment saved = jira::readComment(now.json);
            if (!now.error && adf::sameContent(saved.body, body["body"_L1].toObject()))
                done({Result::Saved, {}, saved});
            else
                done({Result::Failed, error, {}});
        });
    });
}
