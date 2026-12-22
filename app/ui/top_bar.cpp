#include "ui/top_bar.h"

#include "ui/theme.h"

#include <QAction>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>

using namespace Qt::StringLiterals;

TopBar::TopBar(QAction* create, QAction* notifications, QMenu* settings, QWidget* parent)
    : QWidget(parent), m_search(new QLineEdit(this))
{
    setProperty(theme::look, u"topBar"_s);
    setAttribute(Qt::WA_StyledBackground);
    setFixedHeight(theme::topBarHeight);

    auto* logo = new QLabel(this);
    logo->setPixmap(
        QIcon(u":/logo.svg"_s).pixmap(QSize(theme::logoSize, theme::logoSize), devicePixelRatio()));
    auto* name = new QLabel(u"Slantcut"_s, this);
    name->setFont(theme::headingFont(theme::bodyText));

    m_search->setPlaceholderText(tr("Search tickets"));
    m_search->setAccessibleName(tr("Search tickets"));
    m_search->setClearButtonEnabled(true);
    m_search->setMaximumWidth(theme::searchWidth);

    const auto button = [this](QAction* action) {
        auto* made = new QPushButton(action->text(), this);
        made->setToolTip(action->toolTip());
        connect(made, &QPushButton::clicked, action, &QAction::trigger);
        connect(action, &QAction::enabledChanged, made, &QPushButton::setEnabled);
        made->setEnabled(action->isEnabled());
        return made;
    };
    QPushButton* createButton = button(create);
    createButton->setProperty(theme::look, u"main"_s);
    auto* settingsButton = new QPushButton(tr("Settings"), this);
    settingsButton->setMenu(settings);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(theme::space16, 0, theme::space16, 0);
    layout->setSpacing(theme::space8);
    layout->addWidget(logo);
    layout->addWidget(name);
    layout->addStretch(1);
    layout->addWidget(m_search, 4);
    layout->addWidget(createButton);
    layout->addStretch(1);
    layout->addWidget(button(notifications));
    layout->addWidget(settingsButton);
}
