#pragma once

#include "api/ticket_source.h"

#include <QWidget>

class Button;
class Lane;
class QScrollArea;
class StatePane;

// The running sprint of a space, or its board when it does not use sprints.
class BoardView : public QWidget
{
    Q_OBJECT

public:
    // The source must outlive this widget.
    explicit BoardView(TicketSource& source, QWidget* parent = nullptr);

    void open(const Space& space);
    void refresh();
    const Board& board() const
    {
        return m_board;
    }

signals:
    void ticketChosen(const QString& key);
    // A new ticket for the column with this status.
    void createClicked(const QString& status);
    void openInJiraClicked();
    void changed();
    void failed(const JiraError& error);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void show(const Board& board);
    void arrange();
    void moveTicket(const QString& key, const BoardColumn& column);
    void paintHeader(QPainter& painter, const QRectF& place) const;

    TicketSource& m_source;
    Space m_space;
    Board m_board;
    int m_request = 0;
    bool m_hasBoard = false;
    bool m_opensJira = false;

    StatePane* m_state;
    QScrollArea* m_scroll;
    QWidget* m_page;
    class Picture* m_header;
    QList<Lane*> m_lanes;
};
