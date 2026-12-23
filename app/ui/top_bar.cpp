#include "ui/top_bar.h"

#include "ui/controls.h"

#include <QKeySequence>

using namespace Qt::StringLiterals;

TopBar::TopBar(QWidget* parent)
    : QWidget(parent),
      m_sidebar(Button::iconButton(tr("Show or hide navigation"), u"panel-left"_s, this)),
      m_space(new Label(theme::text::normal, &theme::Colors::muted, this)),
      m_slash(new Label(theme::text::normal, &theme::Colors::muted, this)),
      m_page(new Label(theme::text::strong, &theme::Colors::text, this)), m_search(nullptr),
      m_create(Button::primary(tr("Create"), u"plus"_s, this))
{
    m_slash->setText(u"/"_s);
    const QString keys =
        QKeySequence(Qt::CTRL | Qt::Key_K).toString(QKeySequence::NativeText).replace(u'+', u' ');
    m_search = new Button(
        tr("Search issues"),
        {.padding = theme::bar::controlPadding,
         .fill = &theme::Colors::side,
         .line = &theme::Colors::line},
        [keys](paint::Row& row, bool) {
            const theme::Colors& colors = theme::colors();
            row.rightText(keys, theme::text::shortcut, colors.muted);
            row.icon(u"search"_s, theme::icon, colors.muted);
            row.text(tr("Search issues"), theme::text::search, colors.muted);
        },
        this);
    m_create->setToolTip(tr("Create an issue (C)"));
    connect(m_sidebar, &Button::clicked, this, &TopBar::sidebarClicked);
    connect(m_search, &Button::clicked, this, &TopBar::searchClicked);
    connect(m_create, &Button::clicked, this, &TopBar::createClicked);
}

void TopBar::setPlace(const QString& space, const QString& page)
{
    m_space->setText(space);
    m_page->setText(page);
    m_space->setVisible(!space.isEmpty());
    m_slash->setVisible(!space.isEmpty());
    arrange();
}

void TopBar::arrange()
{
    const qreal high = height() - 1;
    const qreal controlTop = (high - theme::bar::controlHeight) / 2;
    const qreal create = m_create->naturalWidth();
    qreal right = width() - theme::bar::right - create;
    m_create->place({right, controlTop, create, theme::bar::controlHeight});
    right -= theme::bar::gap + theme::bar::searchWidth;
    m_search->place({right, controlTop, theme::bar::searchWidth, theme::bar::controlHeight});
    right -= theme::bar::gap;

    qreal left = theme::bar::left;
    m_sidebar->place({left, (high - theme::iconButton) / 2, theme::iconButton, theme::iconButton});
    left += theme::iconButton + theme::bar::gap;
    QList<Label*> words{m_page};
    if (!m_space->text().isEmpty())
        words = {m_space, m_slash, m_page};
    for (Label* label : std::as_const(words)) {
        const qreal wide = std::min(label->naturalWidth(), std::max<qreal>(0, right - left));
        label->place({left, 0, wide, high});
        left += wide + theme::bar::gap;
    }
}

void TopBar::resizeEvent(QResizeEvent*)
{
    arrange();
}

void TopBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(0, height() - 1, width(), 1, theme::colors().line);
}
