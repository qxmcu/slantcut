#include "ui/onboarding_view.h"

#include "ui/controls.h"
#include "ui/icons.h"

#include <QClipboard>
#include <QGuiApplication>

using namespace Qt::StringLiterals;

namespace
{
constexpr qreal textLine = 1.5;
}

OnboardingView::OnboardingView(QWidget* parent)
    : QWidget(parent), m_title(new Label(theme::text::title, &theme::Colors::text, this)),
      m_text(new Label(theme::text::paragraph, &theme::Colors::muted, this)),
      m_message(new Label(theme::text::normal, &theme::Colors::body, this))
{
    setAccessibleName(tr("Welcome"));
    m_title->setWrapped(theme::titleLine, true);
    m_title->setAlignment(Qt::AlignHCenter);
    m_text->setWrapped(textLine, true);
    m_text->setAlignment(Qt::AlignHCenter);
    m_message->setWrapped(textLine);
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
    m_message->setText({});
    const auto connectButton = [this](const QString& name) {
        connect(addButton(name, true), &Button::clicked, this, &OnboardingView::connectClicked);
    };
    const auto sampleButton = [this](bool isPrimary) {
        connect(addButton(tr("Try with sample tickets"), isPrimary), &Button::clicked, this,
                &OnboardingView::sampleClicked);
    };
    const auto cancelButton = [this] {
        connect(addButton(tr("Cancel"), false), &Button::clicked, this,
                &OnboardingView::cancelClicked);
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
        m_text->setText(tr("Allow Slantcut to use Jira on the page that just opened. We'll "
                           "bring you back here."));
        connect(addButton(tr("Open the page again"), false), &Button::clicked, this,
                &OnboardingView::openPageClicked);
        // Atlassian tells only the user about this, not the app.
        connect(addButton(tr("My admin needs to approve this"), false), &Button::clicked, this,
                &OnboardingView::approvalClicked);
        cancelButton();
        break;
    case State::NoBrowser:
        m_title->setText(tr("Your browser did not open"));
        m_text->setText(tr("Copy the address of the sign-in page and open it in a browser on this "
                           "computer."));
        connect(addButton(tr("Copy the address"), true), &Button::clicked, this,
                &OnboardingView::copyPageClicked);
        cancelButton();
        break;
    case State::Finishing:
        m_title->setText(tr("Connecting to Jira"));
        m_text->setText(tr("This takes a few seconds."));
        cancelButton();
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
        addApprovalMessage();
        connectButton(tr("Try again"));
        break;
    case State::PortBusy:
        m_title->setText(tr("Another app is in the way"));
        m_text->setText(tr("Slantcut needs port 51837 on this computer to finish signing in, and "
                           "another app uses it. Close that app or restart the computer, then try "
                           "again."));
        connectButton(tr("Try again"));
        break;
    case State::TookTooLong:
        m_title->setText(tr("Sign-in took too long"));
        m_text->setText(tr("Slantcut stopped waiting for your browser. Nothing was connected."));
        connectButton(tr("Try again"));
        break;
    case State::WrongClock:
        m_title->setText(tr("Check the date and time"));
        m_text->setText(tr("The clock of this computer looks wrong, so no secure connection is "
                           "possible. Correct it in the system settings, then try again."));
        connectButton(tr("Try again"));
        break;
    case State::ServerDown:
        m_title->setText(tr("Sign-in is not available right now"));
        m_text->setText(tr("The Slantcut sign-in server has a problem. Your Jira account is fine. "
                           "Try again in a few minutes."));
        connectButton(tr("Try again"));
        break;
    case State::Failed:
        m_title->setText(tr("Sign-in did not work"));
        m_text->setText(tr("Jira did not finish the sign-in. Nothing was connected. Start again "
                           "to get a new page."));
        connectButton(tr("Try again"));
        break;
    case State::SignInAgain:
        m_title->setText(tr("Sign in again"));
        m_text->setText(tr("Jira ended your sign-in. This happens after a new password, a long "
                           "break or when access was removed."));
        connectButton(tr("Connect Jira"));
        break;
    }
    for (Button* button : std::as_const(m_buttons))
        button->show();
    arrange();
    if (!m_buttons.isEmpty() && isVisible())
        m_buttons.first()->setFocus(Qt::OtherFocusReason);
}

void OnboardingView::addApprovalMessage()
{
    m_message->setText(
        tr("Hello, I would like to use Slantcut, a desktop app for Jira. Our site only allows apps "
           "that an admin has approved. Could you approve it? In Atlassian Administration, open "
           "Apps, choose our site, then Connected apps. Slantcut uses Jira with my own "
           "permissions. Thank you."));
    Button* copy = addButton(tr("Copy message"), false);
    connect(copy, &Button::clicked, this, [this] {
        QGuiApplication::clipboard()->setText(m_message->text());
        emit copied();
    });
}

void OnboardingView::showSites(const QStringList& sites)
{
    show(State::ChooseSite);
    for (int i = 0; i < sites.size(); ++i) {
        Button* button = addButton(sites[i], false);
        connect(button, &Button::clicked, this, [this, i] { emit siteChosen(i); });
        button->show();
    }
    Button* cancel = addButton(tr("Cancel"), false);
    connect(cancel, &Button::clicked, this, &OnboardingView::cancelClicked);
    cancel->show();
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
    const qreal padding = theme::start::messagePadding;
    const bool hasMessage = !m_message->text().isEmpty();
    m_messageBox = {};
    const qreal message = hasMessage ? m_message->naturalHeight(wide - 2 * padding) + 2 * padding +
                                           theme::start::lineGap
                                     : 0;
    const qreal buttons = qreal(m_buttons.size()) * (theme::start::buttonHeight + theme::gap);
    const qreal all = theme::start::logoSize + theme::start::lineGap + title + theme::gap + text +
                      theme::start::lineGap + message + buttons;
    qreal y = std::round(std::max<qreal>(theme::board::padding, (height() - all) / 2));
    m_logoTop = y;
    y += theme::start::logoSize + theme::start::lineGap;
    m_title->place({left, y, wide, title});
    y += title + theme::gap;
    m_text->place({left, y, wide, text});
    y += text + theme::start::lineGap;
    m_message->setVisible(hasMessage);
    if (hasMessage) {
        m_messageBox = {left, y, wide, message - theme::start::lineGap};
        m_message->place(m_messageBox.adjusted(padding, padding, -padding, -padding));
        y += message;
    }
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
    if (!m_messageBox.isEmpty())
        paint::box(painter, m_messageBox, theme::boxRadius, theme::colors().card,
                   theme::colors().line);
    icons::drawLogo(painter, {std::round((width() - size) / 2), m_logoTop, size, size});
}
