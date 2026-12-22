#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>

// Jira gives every status one of these groups, whatever the status is called.
enum class StatusGroup { ToDo, InProgress, Done };

// What a list needs to show a ticket.
struct TicketSummary {
    QString key;
    QString title;
    QString space;
    QString status;
    StatusGroup statusGroup = StatusGroup::ToDo;
    QString assignee;
    QDateTime created;
    QDateTime updated;
};

struct Comment {
    QString id;
    QString author;
    QString updated;
    QJsonObject body;
    QDateTime created = {};
    // Only some people can see it.
    bool isLimited = false;
};

struct Change {
    QString author;
    QDateTime time;
    QString field;
    QString from;
    QString to;
};

struct WorkEntry {
    QString author;
    QDateTime time;
    QString spent;
    QString note;
};

struct TicketField {
    QString name;
    // Empty when the field has no value.
    QString value;
};

struct Ticket {
    TicketSummary summary;
    // Empty when there is no description.
    QJsonObject description;
    QList<TicketField> fields;
    QList<Comment> comments;
    QList<Change> history;
    QList<WorkEntry> work;
    // Jira sends only some of these with a ticket.
    int commentCount = 0;
    int changeCount = 0;
    int workCount = 0;
};

struct Space {
    QString key;
    QString name;
};

namespace jira
{

TicketSummary readSummary(const QJsonObject& issue);
// Needs a reply that includes "names", "schema" and "changelog".
Ticket readTicket(const QJsonObject& issue);
Comment readComment(const QJsonObject& comment);

} // namespace jira
