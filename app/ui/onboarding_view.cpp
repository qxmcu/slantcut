#include "ui/onboarding_view.h"

#include "ui/controls.h"
#include "ui/icons.h"

using namespace Qt::StringLiterals;

namespace
{
constexpr qreal textLine = 1.5;
}

OnboardingView::OnboardingView(QWidget* parent)
    : QWidget(parent), m_title(new Label(theme::text::title, &theme::Colors::text, this)),
      m_text(new Label(theme::text::paragraph, &theme::Colors::muted, this))
{
    setAccessibleName(tr("Welcome"));
    m_title->setWrapped(theme::titleLine, true);
    m_title->setAlignment(Qt::AlignHCenter);
    m_text->setWrapped(textLine, true);
    m_text->setAlignment(Qt::AlignHCenter);
    show(State::Welcome);
}

Button* OnboardingView::addButton(const QString& name, bool isPrimary)
{
    Button* button = nullptr;
    if (isPrimary) {
        button = Button::primary(name, {}, this);
        button->setContent([name, button](paint::Row& row, bool) {
            row.space((button->width() - paint::width(name, theme::text::primary)) / 2 -
                      theme::bar::controlPadding - theme::bar::createGap);
            row.text(name, theme::text::primary, theme::colors().side);
        });
    } else {
        button = Button::plain(name, this);
        button->look().line = &theme::Colors::line;
        button->setContent([name, button](paint::Row& row, bool) {
            row.space((button->width() - paint::width(name, theme::text::button)) / 2 -
                      theme::bar::controlPadding - theme::gap);
            row.text(name, theme::text::button, theme::colors().text);
        });
    }
    m_buttons.append(button);
    return button;
}

void OnboardingView::show(State state)
{
    m_state = state;
    for (Button* button : std::exchange(m_buttons, {})) {
        button->hide();
        button->deleteLater();
    }
    const auto connectButton = [this](const QString& name) {
        connect(addButton(name, true), &Button::clicked, this, &OnboardingView::connectClicked);
    };
    const auto sampleButton = [this](bool isPrimary) {
        connect(addButton(tr("Try with sample tickets"), isPrimary), &Button::clicked, this,
                &OnboardingView::sampleClicked);
    };
    switch (state) {
    case State::Welcome:
        m_title->setText(u"Slantcut"_s);
        m_text->setText(tr("A fast way to work with Jira."));
        connectButton(tr("Connect Jira"));
        sampleButton(false);
        break;
    case State::WaitingForBrowser:
        m_title->setText(tr("Finish in your browser"));
        m_text->setText(tr("Allow Slantcut to use Jira on the page that just opened. You come "
                           "back here by yourself."));
        connect(addButton(tr("Cancel"), false), &Button::clicked, this,
                &OnboardingView::cancelClicked);
        break;
    case State::ChooseSite:
        m_title->setText(tr("Choose a Jira site"));
        m_text->setText(tr("Your account can use more than one."));
        break;
    case State::Cancelled:
        m_title->setText(tr("Sign-in was cancelled"));
        m_text->setText(tr("Nothing was connected. You can start again at any time."));
        connectButton(tr("Connect Jira"));
        break;
    case State::Offline:
        m_title->setText(tr("You are offline"));
        m_text->setText(tr("Slantcut could not reach Jira. Check your internet connection, then "
                           "try again."));
        connectButton(tr("Try again"));
        break;
    case State::NoAccess:
        m_title->setText(tr("No Jira on this account"));
        m_text->setText(tr("You signed in, but this account cannot use Jira. Sign in with the "
                           "account you use at work."));
        connectButton(tr("Use another account"));
        break;
    case State::NeedsApproval:
        m_title->setText(tr("Your admin must approve this app"));
        m_text->setText(tr("Your company decides which apps can use Jira. Ask your Jira admin to "
                           "approve Slantcut, then try again."));
        connectButton(tr("Try again"));
        break;
    case State::NotAvailable:
        m_title->setText(tr("Sign-in is not ready yet"));
        m_text->setText(tr("This test version cannot connect to Jira. You can look around with "
                           "sample tickets until the next one."));
        sampleButton(true);
        break;
    }
    for (Button* button : std::as_const(m_buttons))
        button->show();
    arrange();
    if (!m_buttons.isEmpty() && isVisible())
        m_buttons.first()->setFocus(Qt::OtherFocusReason);
}

void OnboardingView::showSites(const QStringList& sites)
{
    show(State::ChooseSite);
    for (int i = 0; i < sites.size(); ++i) {
        Button* button = addButton(sites[i], false);
        connect(button, &Button::clicked, this, [this, i] { emit siteChosen(i); });
        button->show();
    }
    arrange();
    if (!m_buttons.isEmpty())
        m_buttons.first()->setFocus(Qt::OtherFocusReason);
}

void OnboardingView::arrange()
{
    const qreal wide = std::min<qreal>(theme::start::width, width() - 2 * theme::board::padding);
    if (wide <= 0)
        return;
    const qreal left = (width() - wide) / 2;
    const qreal title = m_title->naturalHeight(wide);
    const qreal text = m_text->naturalHeight(wide);
    const qreal buttons = qreal(m_buttons.size()) * (theme::start::buttonHeight + theme::gap);
    const qreal all = theme::start::logoSize + theme::start::lineGap + title + theme::gap + text +
                      theme::start::lineGap + buttons;
    qreal y = std::round(std::max<qreal>(theme::board::padding, (height() - all) / 2));
    m_logoTop = y;
    y += theme::start::logoSize + theme::start::lineGap;
    m_title->place({left, y, wide, title});
    y += title + theme::gap;
    m_text->place({left, y, wide, text});
    y += text + theme::start::lineGap;
    for (Button* button : std::as_const(m_buttons)) {
        button->place({left, y, wide, theme::start::buttonHeight});
        y += theme::start::buttonHeight + theme::gap;
    }
    update();
}

void OnboardingView::resizeEvent(QResizeEvent*)
{
    arrange();
}

void OnboardingView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), theme::colors().background);
    const qreal size = theme::start::logoSize;
    icons::drawLogo(painter, {std::round((width() - size) / 2), m_logoTop, size, size});
}
