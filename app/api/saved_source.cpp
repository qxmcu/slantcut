#include "api/saved_source.h"

#include "core/ticket_store.h"

#include <QPointer>

using namespace Qt::StringLiterals;

namespace
{
// About two screens of tickets.
constexpr int firstTickets = 50;
constexpr int mostFound = 50;

template <typename Value>
std::function<void(const Value&)> deliver(QObject* receiver, std::function<void(const Value&)> done)
{
    return [target = QPointer<QObject>(receiver), done = std::move(done)](const Value& value) {
        if (target)
            QMetaObject::invokeMethod(target, [done, value] { done(value); }, Qt::QueuedConnection);
    };
}

JiraError unreadable()
{
    return {JiraError::Kind::BadReply,
            SavedSource::tr("The tickets saved on this computer could not be read. Close the app "
                            "and open it again.")};
}

TicketStore::List listFor(const TicketQuery& query)
{
    switch (query.kind) {
    case TicketQuery::Kind::MyIssues:
        return TicketStore::assignedToMe();
    case TicketQuery::Kind::Space:
        return TicketStore::inSpace(query.value);
    case TicketQuery::Kind::Starred:
        return TicketStore::withKeys(query.starred);
    case TicketQuery::Kind::Search:
        return TicketStore::matching(query.value);
    default:
        return TicketStore::openAndMine();
    }
}
} // namespace

SavedSource::SavedSource(const QString& path, QObject* parent)
    : TicketSource(parent), m_worker(new QObject)
{
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.setObjectName(u"Saved tickets"_s);
    m_thread.start();
    QMetaObject::invokeMethod(m_worker, [this, path] {
        m_store = std::make_unique<TicketStore>(path);
        if (!m_store->isOpen())
            m_store.reset();
    });
}

SavedSource::~SavedSource()
{
    QMetaObject::invokeMethod(m_worker, [this] {
        m_store.reset();
        m_thread.quit();
    });
    m_thread.wait();
}

QString SavedSource::fileIn(const QString& folder)
{
    return folder + u"/tickets.sqlite"_s;
}

QStringList SavedSource::filesIn(const QString& folder)
{
    const QString file = fileIn(folder);
    return {file, file + u"-wal"_s, file + u"-shm"_s, file + u"-journal"_s};
}

void SavedSource::read(std::function<void(TicketStore*)> run)
{
    QMetaObject::invokeMethod(m_worker, [this, run = std::move(run)] { run(m_store.get()); });
}

void SavedSource::fetchTickets(const TicketQuery& query, QObject* receiver,
                               std::function<void(const TicketListReply&)> done)
{
    read([query, done = deliver(receiver, std::move(done))](TicketStore* store) {
        if (!store) {
            done({unreadable()});
            return;
        }
        if (query.kind == TicketQuery::Kind::Filter) {
            done({JiraError::offline()});
            return;
        }
        const TicketStore::List list = listFor(query);
        if (query.kind == TicketQuery::Kind::Search) {
            QList<TicketSummary> found = store->find(list, mostFound + 1);
            const bool hasMore = found.size() > mostFound;
            if (hasMore)
                found.removeLast();
            done({.tickets = found, .hasMore = hasMore});
            return;
        }
        const QList<TicketSummary> first = store->find(list, firstTickets);
        if (first.size() < firstTickets) {
            done({.tickets = first});
            return;
        }
        done({.tickets = first, .hasMore = true, .isPartial = true});
        done({.tickets = store->find(list)});
    });
}

void SavedSource::fetchTicket(const QString& key, QObject* receiver,
                              std::function<void(const TicketReply&)> done)
{
    read([key, done = deliver(receiver, std::move(done))](TicketStore* store) {
        if (!store)
            done({unreadable()});
        else if (const std::optional<Ticket> ticket = store->ticket(key))
            done({{}, *ticket});
        else
            // Only the tickets of the user are saved. Any other one has to come from Jira.
            done({JiraError::offline()});
    });
}

void SavedSource::fetchSpaces(QObject* receiver, std::function<void(const SpacesReply&)> done)
{
    read([done = deliver(receiver, std::move(done))](TicketStore* store) {
        done(store ? SpacesReply{{}, store->spaces()} : SpacesReply{unreadable()});
    });
}

void SavedSource::fetchPerson(QObject* receiver, std::function<void(const PersonReply&)> done)
{
    read([done = deliver(receiver, std::move(done))](TicketStore* store) {
        done(store ? PersonReply{{}, store->personName()} : PersonReply{unreadable()});
    });
}

void SavedSource::fetchFilters(QObject* receiver, std::function<void(const FiltersReply&)> done)
{
    deliver(receiver, std::move(done))({JiraError::offline()});
}

void SavedSource::fetchBoard(const QString&, QObject* receiver,
                             std::function<void(const BoardReply&)> done)
{
    deliver(receiver, std::move(done))({JiraError::offline()});
}

void SavedSource::fetchBoardId(const QString&, QObject* receiver, std::function<void(int)> done)
{
    deliver(receiver, std::function<void(const int&)>(std::move(done)))(0);
}

void SavedSource::saveComment(const QString&, const Comment&, const QJsonObject&, QObject* receiver,
                              std::function<void(const SaveCommentReply&)> done)
{
    deliver(receiver, std::move(done))({.error = JiraError::offline()});
}
