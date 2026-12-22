#include "ui/command_menu.h"

#include "ui/theme.h"

#include <QAction>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

CommandMenu::CommandMenu(const QList<QAction*>& actions, QWidget* parent)
    : QWidget(parent, Qt::Popup), m_actions(actions), m_words(new QLineEdit(this)),
      m_list(new QListWidget(this))
{
    setProperty(theme::look, u"commandMenu"_s);
    setAttribute(Qt::WA_StyledBackground);
    setAccessibleName(tr("Command menu"));
    m_words->setPlaceholderText(tr("Find an action"));
    m_words->setAccessibleName(tr("Find an action"));
    m_words->installEventFilter(this);
    m_list->setAccessibleName(tr("Actions"));
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setFont(theme::headingFont(theme::normalText, QFont::Normal));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(theme::space8, theme::space8, theme::space8, theme::space8);
    layout->setSpacing(theme::space8);
    layout->addWidget(m_words);
    layout->addWidget(m_list);
    setFixedSize(theme::commandMenuWidth, theme::commandMenuHeight);

    connect(m_words, &QLineEdit::textChanged, this, &CommandMenu::filter);
    connect(m_words, &QLineEdit::returnPressed, this, &CommandMenu::runCurrent);
    connect(m_list, &QListWidget::itemClicked, this, &CommandMenu::runCurrent);
}

void CommandMenu::open()
{
    m_words->clear();
    filter({});
    const QWidget* window = parentWidget();
    move(window->mapToGlobal(QPoint((window->width() - width()) / 2, theme::topBarHeight)));
    show();
    m_words->setFocus();
}

void CommandMenu::filter(const QString& words)
{
    m_list->clear();
    for (QAction* action : std::as_const(m_actions)) {
        QString name = action->text();
        name.remove(u'&');
        if (!action->isEnabled() || !name.contains(words.trimmed(), Qt::CaseInsensitive))
            continue;
        const QString keys = action->shortcut().toString(QKeySequence::NativeText);
        auto* item = new QListWidgetItem(keys.isEmpty() ? name : name + u"   "_s + keys, m_list);
        item->setData(Qt::UserRole, QVariant::fromValue(action));
        item->setSizeHint(QSize(0, theme::controlHeight));
    }
    m_list->setCurrentRow(0);
}

void CommandMenu::runCurrent()
{
    const QListWidgetItem* item = m_list->currentItem();
    if (!item)
        return;
    hide();
    item->data(Qt::UserRole).value<QAction*>()->trigger();
}

bool CommandMenu::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_words && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Up || key == Qt::Key_Down) {
            const int row = m_list->currentRow() + (key == Qt::Key_Down ? 1 : -1);
            m_list->setCurrentRow(std::clamp(row, 0, std::max(0, m_list->count() - 1)));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
