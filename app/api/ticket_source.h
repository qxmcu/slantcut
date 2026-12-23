#pragma once

#include "api/jira_error.h"
#include "core/ticket.h"

#include <QObject>
#include <functional>

struct CommentReply {
    JiraError error = {};
    Comment comment = {};
};

struct TicketListReply {
    JiraError error = {};
    QList<TicketSummary> tickets = {};
    // Jira has more than the app asked for.
    bool hasMore = false;
    // The start of the list. The whole list follows in another reply.
    bool isPartial = false;
};

struct TicketReply {
    JiraError error = {};
    Ticket ticket = {};
};

struct SpacesReply {
    JiraError error = {};
    QList<Space> spaces = {};
};

struct FiltersReply {
    JiraError error = {};
    QList<SavedFilter> filters = {};
};

struct BoardReply {
    JiraError error = {};
    Board board = {};
};

struct PersonReply {
    JiraError error = {};
    QString name = {};
};

struct SaveCommentReply {
    enum class Result {
        Saved,
        // Someone changed the comment first. Nothing was sent, and "comment" is their version.
        ChangedInJira,
        Failed,
    };
    Result result = Result::Failed;
    JiraError error = {};
    Comment comment = {};
};

struct TicketQuery {
    enum class Kind { Inbox, MyIssues, Starred, Space, Filter, Search };
    Kind kind = Kind::Inbox;
    // The key of the space, the JQL of the filter or the words to search for.
    QString value = {};
    // Which tickets are starred on this computer. Jira does not know.
    QStringList starred = {};
};

// Changes that only the sample tickets accept for now. With real tickets they open Jira.
class TicketEditing
{
public:
    enum class Field { Status, Assignee, Priority };

    virtual ~TicketEditing() = default;
    virtual QStringList choices(Field field) const = 0;
    virtual void change(const QString& key, Field field, const QString& value) = 0;
    virtual void addComment(const QString& key, const QString& words) = 0;
    // Returns the key of the new ticket. An empty status means the first one.
    virtual QString create(const QString& title, const QString& status) = 0;
};

// Where tickets come from: a Jira site or the samples. Each reply is delivered on the thread of
// its receiver, or dropped if the receiver is gone.
class TicketSource : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // At most 500 tickets, the newest change first. A long list can come in two replies, so that
    // the first tickets show sooner.
    virtual void fetchTickets(const TicketQuery& query, QObject* receiver,
                              std::function<void(const TicketListReply&)> done) = 0;
    virtual void fetchTicket(const QString& key, QObject* receiver,
                             std::function<void(const TicketReply&)> done) = 0;
    // The spaces with the latest activity first.
    virtual void fetchSpaces(QObject* receiver, std::function<void(const SpacesReply&)> done) = 0;
    // The filters the user starred in Jira.
    virtual void fetchFilters(QObject* receiver, std::function<void(const FiltersReply&)> done) = 0;
    virtual void fetchBoard(const QString& space, QObject* receiver,
                            std::function<void(const BoardReply&)> done) = 0;
    // Calls back with 0 when the space has no board or Jira does not answer.
    virtual void fetchBoardId(const QString& space, QObject* receiver,
                              std::function<void(int)> done) = 0;
    // The user.
    virtual void fetchPerson(QObject* receiver, std::function<void(const PersonReply&)> done) = 0;
    // "base" is the version the user started from.
    virtual void saveComment(const QString& ticket, const Comment& base, const QJsonObject& body,
                             QObject* receiver,
                             std::function<void(const SaveCommentReply&)> done) = 0;

    // Answers at once, so there is no reason to wait until the user stops typing.
    virtual bool isOnThisComputer() const
    {
        return false;
    }
    // Null when changes are made in Jira.
    virtual TicketEditing* editing()
    {
        return nullptr;
    }
};
