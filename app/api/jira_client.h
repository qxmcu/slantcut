#pragma once

#include "api/ticket_source.h"

#include <QJsonObject>
#include <QObject>
#include <QThread>
#include <QUrl>
#include <QUrlQuery>
#include <chrono>
#include <functional>

class QNetworkAccessManager;
class QNetworkRequest;

// Talks to one Jira site. Network work and JSON parsing happen on the client's own thread.
// Each reply is delivered on the thread of its receiver, or dropped if the receiver is gone.
class JiraClient : public TicketSource
{
    Q_OBJECT

public:
    // Either the value for the Authorization header or the reason why there is none.
    using Permit = std::function<void(const JiraError& error, const QByteArray& authorization)>;
    // Asks for the login of a request. The first value is the header Jira did not accept, or empty
    // for a first try. The answer must arrive on the thread of the object.
    using Login = std::function<void(const QByteArray& refused, QObject* receiver, Permit done)>;

    // "api" is where requests go, which can have a path of its own.
    JiraClient(const QUrl& api, Login login, QObject* parent = nullptr);
    // With a login that never changes, for tests.
    JiraClient(const QUrl& api, const QByteArray& authorization, QObject* parent = nullptr);
    ~JiraClient() override;

    void setTimeout(std::chrono::milliseconds timeout);

    void fetchTickets(const TicketQuery& query, QObject* receiver,
                      std::function<void(const TicketListReply&)> done) override;
    void fetchTicket(const QString& key, QObject* receiver,
                     std::function<void(const TicketReply&)> done) override;
    void fetchSpaces(QObject* receiver, std::function<void(const SpacesReply&)> done) override;
    void fetchFilters(QObject* receiver, std::function<void(const FiltersReply&)> done) override;
    void fetchBoard(const QString& space, QObject* receiver,
                    std::function<void(const BoardReply&)> done) override;
    void fetchBoardId(const QString& space, QObject* receiver,
                      std::function<void(int)> done) override;
    void fetchPerson(QObject* receiver, std::function<void(const PersonReply&)> done) override;
    void saveComment(const QString& ticket, const Comment& base, const QJsonObject& body,
                     QObject* receiver, std::function<void(const SaveCommentReply&)> done) override;

    void fetchComment(const QString& ticket, const QString& id, QObject* receiver,
                      std::function<void(const CommentReply&)> done);

    // The JQL for a list. Empty for starred tickets, which are fetched by key.
    static QString jql(const TicketQuery& query);

private:
    struct Reply {
        JiraError error;
        QJsonObject json;
    };
    using Handler = std::function<void(const Reply&)>;

    // These run on the network thread.
    void send(const QByteArray& method, const QString& path, const QJsonObject& body,
              Handler handler, const QUrlQuery& query = {});
    void ask(const QByteArray& method, const QNetworkRequest& request, const QByteArray& data,
             const QByteArray& refused, Handler handler);
    void fetchStarred(const QStringList& keys, const TicketListReply& soFar,
                      std::function<void(const TicketListReply&)> done);
    void findBoard(const QString& space, std::function<void(const BoardReply&)> done);
    void fetchColumns(Board board, std::function<void(const BoardReply&)> done);
    void fetchSprint(Board board, std::function<void(const BoardReply&)> done);
    void fetchBoardTickets(Board board, const QString& path, const QString& page,
                           std::function<void(const BoardReply&)> done);
    void fetchPage(const QString& jql, const QString& page, const TicketListReply& soFar,
                   std::function<void(const TicketListReply&)> done);
    void write(const QString& path, const QJsonObject& body,
               std::function<void(const SaveCommentReply&)> done);

    QUrl m_api;
    Login m_login;
    std::chrono::milliseconds m_timeout{20000};
    QThread m_thread;
    QObject* m_worker;
    QNetworkAccessManager* m_network = nullptr;
};
