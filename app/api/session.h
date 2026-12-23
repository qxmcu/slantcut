#pragma once

#include "api/jira_error.h"
#include "api/sign_in.h"
#include "platform/token_store.h"

#include <QDateTime>
#include <QDeadlineTimer>
#include <QThread>
#include <atomic>
#include <memory>

class QLockFile;

// Keeps the user signed in. It holds the tokens, renews them and is the only part of the app that
// sees them. The work happens on two threads of its own, one for the network and one for the
// password store of the system, which can wait for the user.
class Session : public QObject
{
    Q_OBJECT

public:
    struct Setup {
        SignIn::Setup signIn = {};
        std::function<std::unique_ptr<TokenStore>()> openStore;
        // Holds the lock that copies of the app share, and the saved tickets.
        QString folder;
        // Everything here is deleted when the user signs out.
        QStringList savedFiles;
        std::chrono::milliseconds serverTimeout{25000};
    };
    enum class Kept {
        Yes,
        // This computer has nowhere safe to keep the sign-in, so it ends with the app.
        NoStore,
        Refused,
    };
    // Either the value for the Authorization header or the reason why there is none.
    struct Permit {
        JiraError error = {};
        QByteArray authorization = {};
    };

    explicit Session(Setup setup, QObject* parent = nullptr);
    ~Session() override;

    // Goes on with the account from the last time. The tokens are read when they are needed.
    void restore(const Account& account);
    void signIn(const BrowserPages& pages);
    void cancelSignIn();
    void chooseSite(int index);
    void signOut();

    // "refused" is the header that Jira did not accept, or empty for a first try. Calls back on
    // the thread of the receiver.
    void authorize(const QByteArray& refused, QObject* receiver,
                   std::function<void(const Permit&)> done);

    // Where the requests to Jira of an account go.
    QUrl api(const Account& account) const;

signals:
    void browserNeeded(const QUrl& page);
    void browserReturned();
    void sitesFound(const QStringList& sites);
    void signInFailed(SignInProblem problem);
    // Also when another copy of the app signed in with a different account.
    void signedIn(const Account& account, Session::Kept kept);
    // The renewed sign-in could not be saved and ends with the app.
    void notKept();
    // Atlassian no longer accepts the sign-in, or another copy of the app signed out.
    void ended();
    // False when something could not be deleted from this computer.
    void signedOut(bool isClean);

private:
    struct Record {
        Account account;
        Tokens tokens;
        QDateTime expires;
    };
    struct Waiting {
        QByteArray refused;
        std::function<void(const Permit&)> done;
    };
    enum class Lock { Held, Busy };

    static QByteArray write(const Record& record);
    static std::optional<Record> parse(const QByteArray& secret);

    // Runs a job on the thread of the store and brings its result back to the network thread. The
    // result is dropped when the user signed in or out in the meantime.
    template <typename Value>
    void onStore(std::function<Value()> job, std::function<void(const Value&)> done);
    Lock lock();
    void unlock();

    // These run on the network thread.
    QByteArray authorization() const;
    bool isUsable(const QByteArray& refused) const;
    void use(const Record& record);
    void renew();
    void renewFrom(Lock lock, const TokenStore::Reading& reading);
    void askServer(bool isSecondTry);
    void keep(const Tokens& tokens);
    void answerAll();
    void answerAll(const JiraError& error);
    void end();
    void finishSignIn(const Account& account, const Tokens& tokens);
    void forget();

    Setup m_setup;
    QThread m_thread;
    QThread m_storeThread;
    std::unique_ptr<QObject> m_worker;
    std::unique_ptr<QObject> m_storeWorker;

    // Used on the thread of the store only.
    std::unique_ptr<TokenStore> m_store;
    std::unique_ptr<QLockFile> m_lock;

    // Used on the network thread only.
    QNetworkAccessManager* m_network = nullptr;
    AuthServer* m_server = nullptr;
    SignIn* m_signIn = nullptr;
    std::optional<Account> m_account;
    Tokens m_tokens;
    QDeadlineTimer m_isFresh;
    // The refresh token this copy of the app last saw in the store. Another one there means that
    // another copy renewed the sign-in.
    QByteArray m_stored;
    QList<Waiting> m_waiting;
    bool m_isRenewing = false;
    int m_limited = 0;
    int m_round = 0;
    std::atomic<bool> m_isSwapping = false;
};
