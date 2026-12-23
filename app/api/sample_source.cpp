#include "api/sample_source.h"

#include "core/adf_document.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QThreadPool>

using namespace Qt::StringLiterals;

namespace
{
const QString highPriority = u"priority = High"_s;
const QString inReview = u"status = \"In review\""_s;
constexpr int boardId = 1;

QList<BoardColumn> columns()
{
    return {{SampleSource::tr("To do"), {u"1"_s}, StatusGroup::ToDo},
            {SampleSource::tr("In progress"), {u"2"_s}, StatusGroup::InProgress},
            {SampleSource::tr("In review"), {u"3"_s}, StatusGroup::Review},
            {SampleSource::tr("Done"), {u"4"_s}, StatusGroup::Done}};
}

void setStatus(TicketSummary& ticket, const QString& name)
{
    for (const BoardColumn& column : columns()) {
        if (column.name != name)
            continue;
        ticket.status = name;
        ticket.statusId = column.statusIds.first();
        ticket.statusGroup = column.group;
    }
}

QJsonObject paragraph(const QString& words)
{
    return adf::document(
        {QJsonObject{{u"type"_s, u"paragraph"_s}, {u"content"_s, QJsonArray{adf::text(words)}}}});
}

template <typename Value>
void answer(QObject* receiver, std::function<void(const Value&)> done, const Value& value)
{
    // Never at once, so that callers work the same way with a real site.
    if (receiver)
        QMetaObject::invokeMethod(receiver, [done, value] { done(value); }, Qt::QueuedConnection);
}
} // namespace

SampleSource::SampleSource(const QDate& today, QObject* parent)
    : TicketSource(parent), m_today(today)
{
    QThreadPool::globalInstance()->start([source = QPointer<SampleSource>(this)] {
        const Samples samples = read();
        QMetaObject::invokeMethod(qApp, [source, samples] {
            if (!source)
                return;
            source->m_samples = samples;
            source->m_isReady = true;
            for (const auto& run : std::exchange(source->m_waiting, {}))
                run();
        });
    });
}

SampleSource::Samples SampleSource::read()
{
    QFile file(u":/sample-tickets.json"_s);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("The sample tickets are missing");
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    // The tickets are moved in time, so that the newest changed a few minutes ago.
    const qint64 shift = QDateTime::fromString(json["now"_L1].toString(), Qt::ISODateWithMs)
                             .secsTo(QDateTime::currentDateTimeUtc());
    Samples samples;
    for (const QJsonValue& person : json["people"_L1].toArray())
        samples.people.append(person.toString());
    for (const QJsonValue& value : json["issues"_L1].toArray()) {
        QJsonObject issue = value.toObject();
        issue["names"_L1] = json["names"_L1];
        issue["schema"_L1] = json["schema"_L1];
        Ticket ticket = jira::readTicket(issue);
        setStatus(ticket.summary, ticket.summary.status);
        ticket.summary.created = ticket.summary.created.addSecs(shift);
        ticket.summary.updated = ticket.summary.updated.addSecs(shift);
        for (Comment& comment : ticket.comments)
            comment.created = comment.created.addSecs(shift);
        for (Change& change : ticket.history)
            change.time = change.time.addSecs(shift);
        if (issue.contains("longTitle"_L1))
            samples.longTitles[ticket.summary.key] = issue["longTitle"_L1].toString();
        samples.tickets.append(ticket);
    }
    return samples;
}

void SampleSource::whenReady(std::function<void()> run)
{
    if (m_isReady)
        run();
    else
        m_waiting.append(std::move(run));
}

Ticket* SampleSource::find(const QString& key)
{
    for (Ticket& ticket : m_samples.tickets) {
        if (ticket.summary.key == key)
            return &ticket;
    }
    return nullptr;
}

bool SampleSource::matches(const Ticket& ticket, const TicketQuery& query) const
{
    const TicketSummary& summary = ticket.summary;
    switch (query.kind) {
    case TicketQuery::Kind::Inbox:
    case TicketQuery::Kind::Space:
        return true;
    case TicketQuery::Kind::MyIssues:
        return summary.assignee == m_samples.people.value(0);
    case TicketQuery::Kind::Starred:
        return query.starred.contains(summary.key);
    case TicketQuery::Kind::Filter:
        return query.value == highPriority ? summary.priority == u"High"
                                           : summary.statusGroup == StatusGroup::Review;
    case TicketQuery::Kind::Search:
        return (summary.key + u' ' + summary.title)
            .contains(query.value.trimmed(), Qt::CaseInsensitive);
    }
    Q_UNREACHABLE_RETURN(false);
}

void SampleSource::fetchTickets(const TicketQuery& query, QObject* receiver,
                                std::function<void(const TicketListReply&)> done)
{
    whenReady([=, this, receiver = QPointer<QObject>(receiver)] {
        TicketListReply reply;
        for (const Ticket& ticket : std::as_const(m_samples.tickets)) {
            if (matches(ticket, query))
                reply.tickets.append(ticket.summary);
        }
        answer(receiver, done, reply);
    });
}

void SampleSource::fetchTicket(const QString& key, QObject* receiver,
                               std::function<void(const TicketReply&)> done)
{
    whenReady([=, this, receiver = QPointer<QObject>(receiver)] {
        TicketReply reply;
        if (const Ticket* ticket = find(key)) {
            reply.ticket = *ticket;
            reply.ticket.summary.title = m_samples.longTitles.value(key, ticket->summary.title);
        } else {
            reply.error = JiraError::fromStatus(404, {}, 0);
        }
        answer(receiver, done, reply);
    });
}

void SampleSource::fetchSpaces(QObject* receiver, std::function<void(const SpacesReply&)> done)
{
    answer(receiver, done, SpacesReply{{}, {{u"PAY"_s, tr("Payments"), false, u"credit-card"_s}}});
}

void SampleSource::fetchFilters(QObject* receiver, std::function<void(const FiltersReply&)> done)
{
    answer(receiver, done,
           FiltersReply{{}, {{tr("High priority"), highPriority}, {tr("In review"), inReview}}});
}

void SampleSource::fetchPerson(QObject* receiver, std::function<void(const PersonReply&)> done)
{
    whenReady([=, this, receiver = QPointer<QObject>(receiver)] {
        answer(receiver, done, PersonReply{{}, m_samples.people.value(0)});
    });
}

void SampleSource::fetchBoard(const QString&, QObject* receiver,
                              std::function<void(const BoardReply&)> done)
{
    whenReady([=, this, receiver = QPointer<QObject>(receiver)] {
        BoardReply reply;
        reply.board = {.id = boardId,
                       .name = tr("Payments"),
                       .hasSprints = true,
                       .sprint = u"Payments 31"_s,
                       .start = m_today.addDays(-8),
                       .end = m_today.addDays(6),
                       .columns = columns(),
                       .people = m_samples.people};
        for (const Ticket& ticket : std::as_const(m_samples.tickets))
            reply.board.tickets.append(ticket.summary);
        answer(receiver, done, reply);
    });
}

void SampleSource::fetchBoardId(const QString&, QObject* receiver, std::function<void(int)> done)
{
    answer(receiver, std::function<void(const int&)>(done), boardId);
}

void SampleSource::saveComment(const QString& ticket, const Comment& base, const QJsonObject& body,
                               QObject* receiver, std::function<void(const SaveCommentReply&)> done)
{
    SaveCommentReply reply{.error = JiraError::fromStatus(404, {}, 0)};
    if (Ticket* found = find(ticket)) {
        for (Comment& comment : found->comments) {
            if (comment.id != base.id)
                continue;
            comment.body = body;
            reply = {.result = SaveCommentReply::Result::Saved, .error = {}, .comment = comment};
        }
    }
    answer(receiver, done, reply);
}

QStringList SampleSource::choices(Field field) const
{
    switch (field) {
    case Field::Status: {
        QStringList names;
        for (const BoardColumn& column : columns())
            names.append(column.name);
        return names;
    }
    case Field::Assignee:
        return m_samples.people;
    case Field::Priority:
        return {tr("High"), tr("Medium"), tr("Low")};
    }
    Q_UNREACHABLE_RETURN({});
}

void SampleSource::change(const QString& key, Field field, const QString& value)
{
    Ticket* ticket = find(key);
    if (!ticket)
        return;
    TicketSummary& summary = ticket->summary;
    const QString before = field == Field::Status     ? summary.status
                           : field == Field::Assignee ? summary.assignee
                                                      : summary.priority;
    if (before == value)
        return;
    QString name;
    switch (field) {
    case Field::Status:
        name = u"status"_s;
        setStatus(summary, value);
        break;
    case Field::Assignee:
        name = u"assignee"_s;
        summary.assignee = value;
        break;
    case Field::Priority:
        name = u"priority"_s;
        summary.priority = value;
        break;
    }
    summary.updated = QDateTime::currentDateTimeUtc();
    ticket->history.prepend({m_samples.people.value(0), summary.updated, name, before, value});
    ++ticket->changeCount;
}

void SampleSource::addComment(const QString& key, const QString& words)
{
    Ticket* ticket = find(key);
    if (!ticket)
        return;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    ticket->comments.append({.id = QString::number(m_nextComment++),
                             .author = m_samples.people.value(0),
                             .updated = now.toString(Qt::ISODateWithMs),
                             .body = paragraph(words),
                             .created = now});
    ++ticket->commentCount;
    ticket->summary.updated = now;
}

QString SampleSource::create(const QString& title, const QString& status)
{
    int newest = 0;
    for (const Ticket& ticket : std::as_const(m_samples.tickets))
        newest = std::max(newest, ticket.summary.key.section(u'-', -1).toInt());
    const QDateTime now = QDateTime::currentDateTimeUtc();
    Ticket ticket;
    ticket.summary = {.key = u"PAY-%1"_s.arg(newest + 1),
                      .title = title,
                      .space = tr("Payments"),
                      .status = {},
                      .assignee = m_samples.people.value(0),
                      .created = now,
                      .updated = now,
                      .type = u"Task"_s,
                      .priority = tr("Medium"),
                      .tag = tr("Payments")};
    setStatus(ticket.summary, status.isEmpty() ? columns().first().name : status);
    ticket.sprint = {tr("Sprint"), u"Payments 31"_s};
    ticket.fields = {{tr("Reporter"), m_samples.people.value(0)}, {tr("Type"), u"Task"_s}};
    m_samples.tickets.prepend(ticket);
    return ticket.summary.key;
}
