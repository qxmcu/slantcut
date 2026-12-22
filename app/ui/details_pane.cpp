#include "ui/details_pane.h"

#include "ui/theme.h"

#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

DetailsPane::DetailsPane(QWidget* parent)
    : QScrollArea(parent), m_status(new QPushButton(this)), m_fields(nullptr), m_layout(nullptr)
{
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMinimumWidth(theme::smallestPane);
    auto* content = new QWidget(this);
    content->setProperty(theme::look, u"pane"_s);
    m_layout = new QVBoxLayout(content);
    m_layout->setContentsMargins(theme::space8, theme::space16, theme::space8, theme::space16);
    m_layout->setSpacing(theme::space12);
    m_status->setProperty(theme::look, u"field"_s);
    m_status->setFont(theme::textFont(theme::normalText, QFont::DemiBold));
    m_status->setToolTip(tr("Change this in Jira"));
    connect(m_status, &QPushButton::clicked, this, &DetailsPane::editClicked);
    auto* heading = new QLabel(tr("Details"), content);
    heading->setFont(theme::headingFont(theme::bodyText));
    heading->setContentsMargins(theme::space8, 0, 0, 0);
    m_layout->addWidget(m_status, 0, Qt::AlignLeft);
    m_layout->addWidget(heading);
    m_layout->addStretch();
    setWidget(content);
}

void DetailsPane::show(const Ticket& ticket)
{
    m_status->setText(ticket.summary.status);
    m_status->setAccessibleName(tr("Status: %1").arg(ticket.summary.status));
    m_status->setProperty("group", QString::number(int(ticket.summary.statusGroup)));
    m_status->style()->unpolish(m_status);
    m_status->style()->polish(m_status);

    if (m_fields) {
        m_fields->hide();
        m_fields->deleteLater();
    }
    m_fields = new QWidget(widget());
    auto* rows = new QVBoxLayout(m_fields);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(theme::space8);
    for (const TicketField& field : ticket.fields) {
        auto* name = new QLabel(field.name, m_fields);
        name->setProperty(theme::look, u"secondary"_s);
        name->setFont(theme::textFont(theme::smallText));
        name->setContentsMargins(theme::space8, 0, 0, 0);
        const bool isEmpty = field.value.isEmpty();
        // An "&" in a value would otherwise become a keyboard shortcut.
        QString shown = isEmpty ? tr("None") : field.value;
        auto* value = new QPushButton(shown.replace(u'&', u"&&"_s), m_fields);
        value->setProperty(theme::look, u"field"_s);
        value->setProperty("isEmpty", isEmpty);
        value->setFont(theme::numberFont(theme::normalText));
        value->setToolTip(isEmpty ? tr("Change this in Jira")
                                  : field.value + u'\n' + tr("Change this in Jira"));
        value->setAccessibleName(tr("%1: %2").arg(field.name, isEmpty ? tr("None") : field.value));
        value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        connect(value, &QPushButton::clicked, this, &DetailsPane::editClicked);
        auto* pair = new QVBoxLayout;
        pair->setSpacing(0);
        pair->addWidget(name);
        pair->addWidget(value);
        rows->addLayout(pair);
    }
    m_layout->insertWidget(2, m_fields);
}
