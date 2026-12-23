#pragma once

#include "api/ticket_source.h"

#include <QDate>

// Made-up tickets for trying the app without a Jira account. Changes last until the app closes.
class SampleSource : public TicketSource, public TicketEditing
{
    Q_OBJECT

public:
    // The running sprint is placed around this day.
    explicit SampleSource(const QDate& today = QDate::currentDate(), QObject* parent = nullptr);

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

    bool isOnThisComputer() const override
    {
        return true;
    }
    TicketEditing* editing() override
    {
        return this;
    }
    QStringList choices(Field field) const override;
    void change(const QString& key, Field field, const QString& value) override;
    void addComment(const QString& key, const QString& words) override;
    QString create(const QString& title, const QString& status) override;

private:
    struct Samples {
        QList<Ticket> tickets;
        // The design shows a shorter title in lists for the first ticket.
        QHash<QString, QString> longTitles;
        QStringList people;
    };
    static Samples read();
    // Runs once the samples have been read.
    void whenReady(std::function<void()> run);
    Ticket* find(const QString& key);
    bool matches(const Ticket& ticket, const TicketQuery& query) const;

    QDate m_today;
    Samples m_samples;
    bool m_isReady = false;
    QList<std::function<void()>> m_waiting;
    int m_nextComment = 1000;
};
