#include "ui/ticket_list_pane.h"

#include "ui/theme.h"
#include "ui/ticket_list_delegate.h"
#include "ui/ticket_list_model.h"

#include <QActionGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

StatePane::StatePane(QWidget* parent)
    : QWidget(parent), m_title(new QLabel(this)), m_text(new QLabel(this)),
      m_button(new QPushButton(this))
{
    m_title->setFont(theme::headingFont(theme::bodyText));
    m_title->setWordWrap(true);
    m_title->setAlignment(Qt::AlignHCenter);
    m_text->setProperty(theme::look, u"secondary"_s);
    m_text->setWordWrap(true);
    m_text->setAlignment(Qt::AlignHCenter);
    m_button->setProperty(theme::look, u"outline"_s);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(theme::space32, theme::space32, theme::space32, theme::space32);
    layout->setSpacing(theme::space8);
    layout->addStretch(1);
    layout->addWidget(m_title);
    layout->addWidget(m_text);
    layout->addSpacing(theme::space8);
    layout->addWidget(m_button, 0, Qt::AlignHCenter);
    layout->addStretch(2);
    connect(m_button, &QPushButton::clicked, this, &StatePane::buttonClicked);
}

void StatePane::show(const QString& title, const QString& text, const QString& button)
{
    m_title->setText(title);
    m_title->setVisible(!title.isEmpty());
    m_text->setText(text);
    m_text->setVisible(!text.isEmpty());
    m_button->setText(button);
    m_button->setVisible(!button.isEmpty());
}

void StatePane::showError(const JiraError& error, const QString& title)
{
    switch (error.kind) {
    case JiraError::Kind::Offline:
        show(tr("You are offline"), error.message, tr("Try again"));
        break;
    case JiraError::Kind::NotAllowed:
        show(tr("You do not have access"), error.message);
        break;
    default:
        show(title, error.message, tr("Try again"));
    }
}

TicketListPane::TicketListPane(QWidget* parent)
    : QWidget(parent), m_model(new TicketListModel(this)), m_filter(new TicketListFilter(this)),
      m_title(new QLabel(this)), m_filterButton(new QPushButton(tr("Filter"), this)),
      m_sortButton(new QPushButton(this)), m_stack(new QStackedWidget(this)),
      m_list(new QListView(this)), m_state(new StatePane(this))
{
    setProperty(theme::look, u"pane"_s);
    setAttribute(Qt::WA_StyledBackground);
    setMinimumWidth(theme::smallestPane + theme::space32 * 2);

    m_title->setFont(theme::headingFont(theme::bodyText));
    addFilterMenu(m_filterButton);
    addSortMenu(m_sortButton);

    m_filter->setSourceModel(m_model);
    m_filter->sort(0, Qt::DescendingOrder);
    m_list->setModel(m_filter);
    m_list->setItemDelegate(new TicketListDelegate(m_list));
    m_list->setUniformItemSizes(true);
    m_list->setMouseTracking(true);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setAccessibleName(tr("Tickets"));
    m_stack->addWidget(m_list);
    setFocusProxy(m_list);
    m_stack->addWidget(m_state);

    auto* header = new QHBoxLayout;
    header->setContentsMargins(theme::space16, theme::space8, theme::space8, theme::space8);
    header->setSpacing(theme::space4);
    header->addWidget(m_title, 1);
    header->addWidget(m_filterButton);
    header->addWidget(m_sortButton);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(header);
    layout->addWidget(m_stack, 1);

    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex& now) {
                if (now.isValid())
                    emit ticketChosen(now.data(TicketListModel::KeyRole).toString());
            });
    connect(m_state, &StatePane::buttonClicked, this, [this] {
        if (m_problem == Problem::None && m_filter->isNarrowed()) {
            m_filterButton->menu()->actions().first()->trigger();
            emit clearSearchClicked();
        } else {
            emit retryClicked();
        }
    });
}

void TicketListPane::addFilterMenu(QPushButton* button)
{
    auto* menu = new QMenu(button);
    auto* choices = new QActionGroup(menu);
    const auto add = [&](const QString& name, std::optional<StatusGroup> group) {
        QAction* choice = menu->addAction(name);
        choice->setCheckable(true);
        choice->setChecked(!group);
        choices->addAction(choice);
        connect(choice, &QAction::triggered, this, [=, this] {
            m_filterButton->setText(group ? tr("Filter: %1").arg(name) : tr("Filter"));
            m_filter->setGroup(group);
            updateState();
        });
    };
    add(tr("All statuses"), {});
    add(tr("To do"), StatusGroup::ToDo);
    add(tr("In progress"), StatusGroup::InProgress);
    add(tr("Done"), StatusGroup::Done);
    button->setMenu(menu);
}

void TicketListPane::addSortMenu(QPushButton* button)
{
    auto* menu = new QMenu(button);
    auto* choices = new QActionGroup(menu);
    const auto add = [&](const QString& name, int role) {
        QAction* choice = menu->addAction(name);
        choice->setCheckable(true);
        choice->setChecked(role == TicketListModel::UpdatedRole);
        choices->addAction(choice);
        connect(choice, &QAction::triggered, this, [=, this] {
            m_sortButton->setText(tr("Sort: %1").arg(name));
            m_filter->setSortRole(role);
        });
    };
    add(tr("Updated"), TicketListModel::UpdatedRole);
    add(tr("Created"), TicketListModel::CreatedRole);
    add(tr("Key"), TicketListModel::NumberRole);
    button->setText(tr("Sort: %1").arg(tr("Updated")));
    button->setMenu(menu);
}

void TicketListPane::showLoading(const QString& title)
{
    m_title->setText(title);
    m_model->setTickets({});
    m_problem = Problem::Loading;
    updateState();
}

void TicketListPane::showTickets(const QList<TicketSummary>& tickets)
{
    const QString open = currentKey();
    m_model->setTickets(tickets);
    m_problem = Problem::None;
    updateState();
    // Stay on the same ticket after a refresh.
    int row = 0;
    for (int i = 0; i < m_filter->rowCount(); ++i) {
        if (m_filter->index(i, 0).data(TicketListModel::KeyRole).toString() == open)
            row = i;
    }
    m_list->setCurrentIndex(m_filter->index(row, 0));
}

void TicketListPane::showError(const JiraError& error)
{
    m_model->setTickets({});
    m_problem = Problem::Failed;
    m_state->showError(error, tr("Tickets did not load"));
    updateState();
}

void TicketListPane::showNotConnected()
{
    m_problem = Problem::NotConnected;
    updateState();
}

void TicketListPane::setSearch(const QString& words)
{
    m_filter->setWords(words);
    updateState();
}

void TicketListPane::updateState()
{
    const bool hasTickets = m_filter->rowCount() > 0;
    m_filterButton->setEnabled(m_model->rowCount() > 0);
    m_sortButton->setEnabled(m_model->rowCount() > 0);
    const QWidget* focused = window()->focusWidget();
    const bool hadFocus = focused && (focused == m_state || m_state->isAncestorOf(focused));
    const bool showList = m_problem == Problem::None && hasTickets;
    m_stack->setCurrentWidget(showList ? static_cast<QWidget*>(m_list) : m_state);
    // The message held the focus while there was no list to give it to.
    if (showList && hadFocus)
        m_list->setFocus();
    if (m_problem == Problem::Loading)
        m_state->show(tr("Loading tickets"));
    else if (m_problem == Problem::NotConnected)
        m_state->show(tr("Not connected to Jira"), tr("This test version cannot sign in yet."));
    else if (m_problem == Problem::None && !hasTickets && m_filter->isNarrowed())
        m_state->show(tr("No matching tickets"), tr("Try fewer words or another status."),
                      tr("Show all tickets"));
    else if (m_problem == Problem::None && !hasTickets)
        m_state->show(tr("No tickets here"),
                      tr("Tickets show up here when they match this list in Jira."), tr("Refresh"));
}

void TicketListPane::move(int rows)
{
    const int row =
        std::clamp(m_list->currentIndex().row() + rows, 0, std::max(0, m_filter->rowCount() - 1));
    m_list->setCurrentIndex(m_filter->index(row, 0));
}

QString TicketListPane::currentKey() const
{
    return m_list->currentIndex().data(TicketListModel::KeyRole).toString();
}

int TicketListPane::ticketCount() const
{
    return m_model->rowCount();
}

void TicketListPane::focusList()
{
    m_stack->currentWidget()->setFocus(Qt::ShortcutFocusReason);
}
