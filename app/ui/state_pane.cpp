#include "ui/state_pane.h"

#include "ui/controls.h"

namespace
{
constexpr qreal textLine = 1.5;
}

StatePane::StatePane(QWidget* parent)
    : QWidget(parent), m_title(new Label(theme::text::section, &theme::Colors::text, this)),
      m_text(new Label(theme::text::normal, &theme::Colors::muted, this)),
      m_button(Button::plain({}, this))
{
    m_title->setWrapped(theme::titleLine);
    m_title->setAlignment(Qt::AlignHCenter);
    m_text->setWrapped(textLine);
    m_text->setAlignment(Qt::AlignHCenter);
    m_button->look().line = &theme::Colors::line;
    connect(m_button, &Button::clicked, this, &StatePane::buttonClicked);
}

void StatePane::show(const QString& title, const QString& text, const QString& button)
{
    m_title->setText(title);
    m_text->setText(text);
    m_button->setText(button);
    m_button->setAccessibleName(button);
    m_button->setContent([button](paint::Row& row, bool) {
        row.text(button, theme::text::button, theme::colors().text);
    });
    m_title->setVisible(!title.isEmpty());
    m_text->setVisible(!text.isEmpty());
    m_button->setVisible(!button.isEmpty());
    arrange();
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

void StatePane::resizeEvent(QResizeEvent*)
{
    arrange();
}

void StatePane::arrange()
{
    const qreal wide = std::min<qreal>(theme::start::width, width() - 2 * theme::board::padding);
    if (wide <= 0)
        return;
    const qreal left = (width() - wide) / 2;
    const qreal titleHeight = m_title->text().isEmpty() ? 0 : m_title->naturalHeight(wide);
    const qreal textHeight = m_text->text().isEmpty() ? 0 : m_text->naturalHeight(wide);
    qreal y = std::max<qreal>(theme::board::padding, height() * 0.36 - titleHeight);
    m_title->place({left, y, wide, titleHeight});
    y += titleHeight + theme::gap;
    m_text->place({left, y, wide, textHeight});
    y += textHeight + 2 * theme::gap;
    const qreal button = m_button->naturalWidth();
    m_button->place({(width() - button) / 2, y, button, theme::bar::controlHeight});
}
