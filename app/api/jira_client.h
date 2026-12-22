#pragma once

#include "api/jira_error.h"
#include "core/ticket.h"

#include <QJsonObject>
#include <QObject>
#include <QThread>
#include <QUrl>
#include <QUrlQuery>
#include <chrono>
#include <functional>

class QNetworkAccessManager;

struct CommentReply {
    JiraError error;
    Comment comment;
};

struct TicketListReply {
    JiraError error;
    QList<TicketSummary> tickets;
    // Jira has more than the app asked for.
    bool hasMore = false;
};

struct TicketReply {
    JiraError error;
    Ticket ticket;
};

struct SpacesReply {
    JiraError error;
    QList<Space> spaces;
};

struct SaveCommentReply {
    enum class Result {
        Saved,
        // Someone changed the comment first. Nothing was sent, and "comment" is their version.
        ChangedInJira,
        Failed,
    };
    Result result = Result::Failed;
    JiraError error;
    Comment comment;
};

// Talks to one Jira site. Network work and JSON parsing happen on the client's own thread.
// Each reply is delivered on the thread of its receiver, or dropped if the receiver is gone.
class JiraClient : public QObject
{
    Q_OBJECT

public:
    JiraClient(const QUrl& site, const QByteArray& authorization, QObject* parent = nullptr);
    ~JiraClient() override;

    void setTimeout(std::chrono::milliseconds timeout);

    // Tickets that match a JQL query, at most 500.
    void fetchTickets(const QString& jql, QObject* receiver,
                      std::function<void(const TicketListReply&)> done);
    void fetchTicket(const QString& key, QObject* receiver,
                     std::function<void(const TicketReply&)> done);
    // The spaces with the latest activity first.
    void fetchSpaces(QObject* receiver, std::function<void(const SpacesReply&)> done);

    void fetchComment(const QString& ticket, const QString& id, QObject* receiver,
                      std::function<void(const CommentReply&)> done);
    // "base" is the version the user started from.
    void saveComment(const QString& ticket, const Comment& base, const QJsonObject& body,
                     QObject* receiver, std::function<void(const SaveCommentReply&)> done);

private:
    struct Reply {
        JiraError error;
        QJsonObject json;
    };
    using Handler = std::function<void(const Reply&)>;

    // These run on the network thread.
    void send(const QByteArray& method, const QString& path, const QJsonObject& body,
              Handler handler, const QUrlQuery& query = {});
    void fetchPage(const QString& jql, const QString& page, const TicketListReply& soFar,
                   std::function<void(const TicketListReply&)> done);
    void write(const QString& path, const QJsonObject& body,
               std::function<void(const SaveCommentReply&)> done);

    QUrl m_site;
    QByteArray m_authorization;
    std::chrono::milliseconds m_timeout{20000};
    QThread m_thread;
    QObject* m_worker;
    QNetworkAccessManager* m_network = nullptr;
};
