#pragma once

#include "core/ticket.h"

#include <QScrollArea>

class QPushButton;
class QVBoxLayout;

// The status and fields of a ticket, in Jira's order.
class DetailsPane : public QScrollArea
{
    Q_OBJECT

public:
    explicit DetailsPane(QWidget* parent = nullptr);

    void show(const Ticket& ticket);

signals:
    void editClicked();

private:
    QPushButton* m_status;
    QWidget* m_fields;
    QVBoxLayout* m_layout;
};
