#include "core/ticket.h"

#include "core/adf_document.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QLocale>

using namespace Qt::StringLiterals;

namespace jira
{

namespace
{
QString tr(const char* words)
{
    return QCoreApplication::translate("Ticket", words);
}

QDateTime time(const QJsonValue& value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

QString named(const QJsonValue& value, QLatin1StringView key = "name"_L1)
{
    return value.toObject().value(key).toString();
}

QString person(const QJsonValue& value)
{
    return named(value, "displayName"_L1);
}

QString joined(const QJsonArray& values)
{
    QStringList words;
    for (const QJsonValue& value : values)
        words.append(value.isObject() ? named(value) : value.toString());
    return words.join(u", "_s);
}

// The sprint a ticket is in now, not the finished ones it was in before.
QString currentSprint(const QJsonArray& sprints)
{
    QString latest;
    for (const QJsonValue& sprint : sprints) {
        if (named(sprint, "state"_L1) != u"closed")
            latest = named(sprint);
    }
    return latest;
}

// Sprint and story points have a different ID on every site, so they are found by their type.
QString customField(const QJsonObject& schema, QStringView type)
{
    for (auto field = schema.begin(); field != schema.end(); ++field) {
        if (named(field.value(), "custom"_L1) == type)
            return field.key();
    }
    return {};
}

TicketField readSprint(const QJsonObject& issue)
{
    const QString id =
        customField(issue["schema"_L1].toObject(), u"com.pyxis.greenhopper.jira:gh-sprint");
    if (id.isEmpty())
        return {};
    return {issue["names"_L1].toObject()[id].toString(),
            currentSprint(issue["fields"_L1].toObject()[id].toArray())};
}

QList<TicketField> readFields(const QJsonObject& issue)
{
    const QJsonObject fields = issue["fields"_L1].toObject();
    const QJsonObject schema = issue["schema"_L1].toObject();
    const QJsonObject names = issue["names"_L1].toObject();
    const QLocale locale;

    QList<TicketField> list{
        {tr("Reporter"), person(fields["reporter"_L1])},
        {tr("Type"), named(fields["issuetype"_L1])},
    };
    if (const QJsonObject parent = fields["parent"_L1].toObject(); !parent.isEmpty())
        list.append({tr("Parent"), parent["key"_L1].toString()});
    if (const QString id = customField(schema, u"com.pyxis.greenhopper.jira:jsw-story-points");
        !id.isEmpty()) {
        const QJsonValue points = fields[id];
        list.append({names[id].toString(),
                     points.isDouble() ? locale.toString(points.toDouble(), 'g', 6) : QString()});
    }
    list.append({tr("Components"), joined(fields["components"_L1].toArray())});
    list.append({tr("Fix versions"), joined(fields["fixVersions"_L1].toArray())});
    list.append({tr("Labels"), joined(fields["labels"_L1].toArray())});
    const QDate due = QDate::fromString(fields["duedate"_L1].toString(), Qt::ISODate);
    list.append(
        {tr("Due date"), due.isValid() ? locale.toString(due, u"d MMMM yyyy"_s) : QString()});
    return list;
}
} // namespace

QStringList summaryFields()
{
    return {u"summary"_s, u"status"_s,    u"assignee"_s, u"project"_s,    u"created"_s,
            u"updated"_s, u"issuetype"_s, u"priority"_s, u"components"_s, u"labels"_s};
}

StatusGroup readGroup(const QJsonObject& status)
{
    const QString group = named(status["statusCategory"_L1], "key"_L1);
    return group == u"done"            ? StatusGroup::Done
           : group == u"indeterminate" ? StatusGroup::InProgress
                                       : StatusGroup::ToDo;
}

TicketSummary readSummary(const QJsonObject& issue)
{
    const QJsonObject fields = issue["fields"_L1].toObject();
    const QJsonObject status = fields["status"_L1].toObject();
    const QString component = named(fields["components"_L1].toArray().first());
    return {
        .key = issue["key"_L1].toString(),
        .title = fields["summary"_L1].toString(),
        .space = named(fields["project"_L1]),
        .status = status["name"_L1].toString(),
        .statusGroup = readGroup(status),
        .assignee = person(fields["assignee"_L1]),
        .created = time(fields["created"_L1]),
        .updated = time(fields["updated"_L1]),
        .statusId = status["id"_L1].toString(),
        .type = named(fields["issuetype"_L1]),
        .priority = named(fields["priority"_L1]),
        .tag = component.isEmpty() ? fields["labels"_L1].toArray().first().toString() : component,
    };
}

Comment readComment(const QJsonObject& comment)
{
    return {
        .id = comment["id"_L1].toString(),
        .author = person(comment["author"_L1]),
        .updated = comment["updated"_L1].toString(),
        .body = comment["body"_L1].toObject(),
        .created = time(comment["created"_L1]),
        // Service desks mark internal notes with "jsdPublic" instead of an audience.
        .isLimited = comment.contains("visibility"_L1) || !comment["jsdPublic"_L1].toBool(true),
    };
}

Ticket readTicket(const QJsonObject& issue)
{
    const QJsonObject fields = issue["fields"_L1].toObject();
    Ticket ticket;
    ticket.summary = readSummary(issue);
    ticket.description = fields["description"_L1].toObject();
    ticket.sprint = readSprint(issue);
    ticket.fields = readFields(issue);

    const QJsonObject comments = fields["comment"_L1].toObject();
    for (const QJsonValue& comment : comments["comments"_L1].toArray())
        ticket.comments.append(readComment(comment.toObject()));
    ticket.commentCount = comments["total"_L1].toInt();

    const QJsonObject changelog = issue["changelog"_L1].toObject();
    for (const QJsonValue& value : changelog["histories"_L1].toArray()) {
        const QJsonObject entry = value.toObject();
        for (const QJsonValue& item : entry["items"_L1].toArray()) {
            ticket.history.append({person(entry["author"_L1]), time(entry["created"_L1]),
                                   named(item, "field"_L1), named(item, "fromString"_L1),
                                   named(item, "toString"_L1)});
        }
    }
    ticket.changeCount = changelog["total"_L1].toInt();

    const QJsonObject work = fields["worklog"_L1].toObject();
    for (const QJsonValue& value : work["worklogs"_L1].toArray()) {
        const QJsonObject entry = value.toObject();
        ticket.work.append({person(entry["author"_L1]), time(entry["started"_L1]),
                            entry["timeSpent"_L1].toString(),
                            adf::plainText(entry["comment"_L1].toObject())});
    }
    ticket.workCount = work["total"_L1].toInt();
    return ticket;
}

} // namespace jira
