#pragma once

#include "api/auth_server.h"
#include "api/sign_in_callback.h"

#include <QStringList>

// Who is signed in, and to which Jira site.
struct Account {
    QString personId = {};
    QString personName = {};
    QString siteId = {};
    // Where the pages of the site are, such as https://example.atlassian.net.
    QUrl site = {};

    bool isSameAs(const Account& other) const
    {
        return personId == other.personId && siteId == other.siteId;
    }
};

enum class SignInProblem {
    Cancelled,
    PortBusy,
    Offline,
    TookTooLong,
    NoAccess,
    NeedsApproval,
    WrongClock,
    ServerDown,
    Failed,
};

// One sign-in, from the page in the browser to an account with tokens. Used from one thread.
class SignIn : public QObject
{
    Q_OBJECT

public:
    struct Setup {
        QUrl page{QStringLiteral("https://auth.atlassian.com/authorize")};
        QUrl server = AuthServer::address();
        QUrl api{QStringLiteral("https://api.atlassian.com")};
        // Atlassian only returns to the address in its settings for the app, so the port is fixed.
        quint16 port = 51837;
        // How long to wait for the browser. A closed page cannot be noticed.
        std::chrono::milliseconds patience = std::chrono::minutes(10);
        // The first wait after the server had too many requests. Later ones are longer.
        std::chrono::milliseconds pause = std::chrono::seconds(4);
    };

    SignIn(const Setup& setup, const BrowserPages& pages, QNetworkAccessManager* network,
           QObject* parent);

    void start();
    void chooseSite(int index);

    static QStringList scopes();
    // A random part keeps many apps from coming back at the same moment.
    static std::chrono::milliseconds pauseBefore(int attempt, std::chrono::milliseconds first);

signals:
    void pageReady(const QUrl& page);
    // The browser came back and the rest happens without it.
    void returned();
    void sitesFound(const QStringList& sites);
    void finished(const Account& account, const Tokens& tokens);
    void failed(SignInProblem problem);

private:
    void swapCode(const QByteArray& code, int attempt);
    void fetchSites();
    void fetchPerson();
    // Calls back with the status and the reply. The status is 0 when there was none.
    void get(const QString& path, std::function<void(int status, const QJsonDocument&)> done);
    void stop(SignInProblem problem);

    Setup m_setup;
    QNetworkAccessManager* m_network;
    AuthServer* m_server;
    SignInCallback* m_callback;
    QByteArray m_state;
    QByteArray m_verifier;
    Tokens m_tokens;
    QList<Account> m_sites;
    Account m_account;
    bool m_isOver = false;
};
