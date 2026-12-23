#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include <memory>

class QNetworkReply;

// What went wrong with a request to Jira, with a message that says what to do next.
struct JiraError {
    Q_DECLARE_TR_FUNCTIONS(JiraError)

public:
    enum class Kind {
        None,
        Offline,
        Timeout,
        // The secure connection failed because this computer has the wrong date.
        WrongClock,
        // The server that renews the sign-in does not answer as it should.
        SignInDown,
        // The system did not let the app read the saved sign-in.
        SignInLocked,
        Refused,
        SignedOut,
        NotAllowed,
        NotFound,
        Conflict,
        Busy,
        JiraDown,
        BadReply,
    };

    Kind kind = Kind::None;
    QString message;
    int retryAfterSeconds = 0;

    explicit operator bool() const
    {
        return kind != Kind::None;
    }

    // Builds an error from an HTTP status. The body is used for the reason Jira gives.
    static JiraError fromStatus(int status, const QByteArray& body, int retryAfterSeconds);
    static JiraError offline();
    static JiraError timeout();
    static JiraError badReply();
    static JiraError wrongClock();
    static JiraError signInDown();
    static JiraError signInLocked();
    static JiraError signedOut();
    // Jira refuses a sign-in that was renewed a moment ago, so signing in again would not help.
    static JiraError accessRefused();

    // The value turns true when the date of this computer is why the connection is not trusted.
    static std::shared_ptr<bool> watchClock(QNetworkReply* reply);
    // How the app names itself to servers.
    static QString userAgent();
};
