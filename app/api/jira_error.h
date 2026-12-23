#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QString>

// What went wrong with a request to Jira, with a message that says what to do next.
struct JiraError {
    Q_DECLARE_TR_FUNCTIONS(JiraError)

public:
    enum class Kind {
        None,
        Offline,
        Timeout,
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
};
