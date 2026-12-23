#pragma once

#include "api/ticket_source.h"

#include <QThread>
#include <memory>

class TicketStore;

// The tickets saved on this computer. Reading happens on the source's own thread.
class SavedSource : public TicketSource
{
    Q_OBJECT

public:
    explicit SavedSource(const QString& path, QObject* parent = nullptr);
    ~SavedSource() override;

    // Where the saved tickets are inside a folder.
    static QString fileIn(const QString& folder);
    // The same file and the ones SQLite keeps next to it, which hold tickets as well.
    static QStringList filesIn(const QString& folder);

    void fetchTickets(const TicketQuery& query, QObject* receiver,
                      std::function<void(const TicketListReply&)> done) override;
    void fetchTicket(const QString& key, QObject* receiver,
                     std::function<void(const TicketReply&)> done) override;
    void fetchSpaces(QObject* receiver, std::function<void(const SpacesReply&)> done) override;
    // Jira works out filters and boards, so these need a connection.
    void fetchFilters(QObject* receiver, std::function<void(const FiltersReply&)> done) override;
    void fetchBoard(const QString& space, QObject* receiver,
                    std::function<void(const BoardReply&)> done) override;
    void fetchBoardId(const QString& space, QObject* receiver,
                      std::function<void(int)> done) override;
    void fetchPerson(QObject* receiver, std::function<void(const PersonReply&)> done) override;
    void saveComment(const QString& ticket, const Comment& base, const QJsonObject& body,
                     QObject* receiver, std::function<void(const SaveCommentReply&)> done) override;

    bool isOnThisComputer() const override
    {
        return true;
    }

private:
    // Runs on the thread of the store. The store is null when the file cannot be read.
    void read(std::function<void(TicketStore*)> run);

    QThread m_thread;
    QObject* m_worker;
    // Made, used and deleted on that thread.
    std::unique_ptr<TicketStore> m_store;
};
