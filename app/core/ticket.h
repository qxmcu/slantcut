#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

// Jira gives every status one of three groups, whatever the status is called. "Review" is not one
// of them. Only the sample tickets have it.
enum class StatusGroup { ToDo, InProgress, Review, Done };

// What a list needs to show a ticket.
struct TicketSummary {
    QString key = {};
    QString title = {};
    QString space = {};
    QString status = {};
    StatusGroup statusGroup = StatusGroup::ToDo;
    QString assignee = {};
    QDateTime created = {};
    QDateTime updated = {};
    QString statusId = {};
    QString type = {};
    QString priority = {};
    // The first component, or the first label when there is no component.
    QString tag = {};
};

struct Comment {
    QString id = {};
    QString author = {};
    QString updated = {};
    QJsonObject body = {};
    QDateTime created = {};
    // Only some people can see it.
    bool isLimited = false;
};

struct Change {
    QString author = {};
    QDateTime time = {};
    QString field = {};
    QString from = {};
    QString to = {};
};

struct WorkEntry {
    QString author = {};
    QDateTime time = {};
    QString spent = {};
    QString note = {};
};

struct TicketField {
    QString name = {};
    // Empty when the field has no value.
    QString value = {};
};

struct Ticket {
    TicketSummary summary = {};
    // Empty when there is no description.
    QJsonObject description = {};
    // The name of the field on this site, and the sprint the ticket is in now.
    TicketField sprint = {};
    // Everything else, for "More details".
    QList<TicketField> fields = {};
    QList<Comment> comments = {};
    QList<Change> history = {};
    QList<WorkEntry> work = {};
    // Jira sends only some of these with a ticket.
    int commentCount = 0;
    int changeCount = 0;
    int workCount = 0;
};

struct Space {
    QString key = {};
    QString name = {};
    // Jira uses other page addresses for spaces managed by their team.
    bool isTeamManaged = false;
    // The name of an icon in this app. Empty shows the first letter.
    QString icon = {};
};

struct SavedFilter {
    QString name = {};
    QString jql = {};
};

struct BoardColumn {
    QString name = {};
    QStringList statusIds = {};
    StatusGroup group = StatusGroup::ToDo;
};

struct Board {
    // 0 when the space has no board.
    int id = 0;
    QString name = {};
    bool hasSprints = false;
    // Empty when no sprint is running.
    QString sprint = {};
    QDate start = {};
    QDate end = {};
    QList<BoardColumn> columns = {};
    QStringList people = {};
    QList<TicketSummary> tickets = {};
    // Jira has more tickets than the app asked for.
    bool hasMore = false;
};

namespace jira
{

// The fields a list needs, by their Jira names.
QStringList summaryFields();
StatusGroup readGroup(const QJsonObject& status);
TicketSummary readSummary(const QJsonObject& issue);
// Needs a reply that includes "names", "schema" and "changelog".
Ticket readTicket(const QJsonObject& issue);
Comment readComment(const QJsonObject& comment);

} // namespace jira
