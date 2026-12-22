#pragma once

#include <QWidget>

class Button;
class Label;

// The first screen: connect a Jira site or look around with sample tickets. Every problem with
// signing in is explained here with one next step.
class OnboardingView : public QWidget
{
    Q_OBJECT

public:
    enum class State {
        Welcome,
        WaitingForBrowser,
        ChooseSite,
        Cancelled,
        Offline,
        NoAccess,
        NeedsApproval,
        // Until this version of the app can sign in.
        NotAvailable,
    };

    explicit OnboardingView(QWidget* parent = nullptr);

    void show(State state);
    // Asks for a site. Only needed when the account has more than one.
    void showSites(const QStringList& sites);
    State state() const
    {
        return m_state;
    }

signals:
    void connectClicked();
    void sampleClicked();
    void cancelClicked();
    void siteChosen(int index);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    Button* addButton(const QString& name, bool isPrimary);
    void arrange();

    State m_state = State::Welcome;
    Label* m_title;
    Label* m_text;
    QList<Button*> m_buttons;
    qreal m_logoTop = 0;
};
