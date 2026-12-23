#pragma once

#include <QObject>
#include <QUrl>
#include <chrono>
#include <functional>

class QNetworkAccessManager;

struct Tokens {
    QByteArray access = {};
    QByteArray refresh = {};
    std::chrono::seconds lifetime{0};
};

// Slantcut's own server. It adds the client secret, which the app does not have, and swaps a
// sign-in code or a refresh token for new tokens. Used from one thread.
class AuthServer : public QObject
{
    Q_OBJECT

public:
    enum class Result {
        Done,
        // Atlassian said that the code or the refresh token is no longer valid.
        SignInAgain,
        // Too many requests from this network. A later try works.
        Limited,
        Offline,
        // No answer, so the request may have arrived.
        NoAnswer,
        WrongClock,
        Down,
    };
    struct Reply {
        Result result = Result::Down;
        Tokens tokens = {};
    };
    using Done = std::function<void(const Reply&)>;

    // The only place that holds the address of the server.
    static QUrl address();

    AuthServer(const QUrl& address, QNetworkAccessManager* network, QObject* parent);

    void swapCode(const QByteArray& code, const QByteArray& verifier, Done done);
    void refresh(const QByteArray& token, Done done);
    void setTimeout(std::chrono::milliseconds timeout)
    {
        m_timeout = timeout;
    }

private:
    void ask(const QString& path, const QJsonObject& body, Done done);

    QUrl m_address;
    QNetworkAccessManager* m_network;
    std::chrono::milliseconds m_timeout{25000};
};
