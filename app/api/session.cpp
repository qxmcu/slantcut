#include "api/session.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace
{
// Longer than one renewal can take, with its second try.
constexpr std::chrono::seconds lockTime(70);
// Renews a little early, so that a request does not have to fail first.
constexpr std::chrono::seconds margin(60);
constexpr std::chrono::seconds closingTime(5);
} // namespace

Session::Session(Setup setup, QObject* parent)
    : QObject(parent), m_setup(std::move(setup)), m_worker(std::make_unique<QObject>()),
      m_storeWorker(std::make_unique<QObject>())
{
    m_thread.setObjectName(u"Sign-in network"_s);
    m_storeThread.setObjectName(u"Password store"_s);
    m_worker->moveToThread(&m_thread);
    m_storeWorker->moveToThread(&m_storeThread);
    m_thread.start();
    m_storeThread.start();
    QMetaObject::invokeMethod(m_worker.get(), [this] {
        m_network = new QNetworkAccessManager(m_worker.get());
        m_server = new AuthServer(m_setup.signIn.server, m_network, m_worker.get());
        m_server->setTimeout(m_setup.serverTimeout);
    });
    QMetaObject::invokeMethod(m_storeWorker.get(), [this] {
        m_store = m_setup.openStore();
        QDir().mkpath(m_setup.folder);
        m_lock = std::make_unique<QLockFile>(m_setup.folder + u"/sign-in.lock"_s);
        // A copy of the app that crashed is noticed by its process, not by the time.
        m_lock->setStaleLockTime(lockTime * 2);
    });
}

Session::~Session()
{
    // The old refresh token stops working soon after a swap, so a new one on its way is worth a
    // short wait. The window is already gone by now.
    QDeadlineTimer patience(closingTime);
    while (m_isSwapping && !patience.hasExpired())
        QThread::msleep(10);
    QMetaObject::invokeMethod(
        m_worker.get(),
        [this] {
            ++m_round;
            m_waiting.clear();
            qDeleteAll(m_worker->children());
        },
        Qt::BlockingQueuedConnection);
    // Ends a question of the system that is still open. Saving goes on.
    m_storeThread.requestInterruption();
    QMetaObject::invokeMethod(m_storeWorker.get(), [this] {
        m_lock.reset();
        m_store.reset();
        m_storeThread.quit();
    });
    m_storeThread.wait();
    m_thread.quit();
    m_thread.wait();
}

QUrl Session::api(const Account& account) const
{
    QUrl address = m_setup.signIn.api;
    address.setPath(u"/ex/jira/"_s + account.siteId);
    return address;
}

QByteArray Session::write(const Record& record)
{
    return QJsonDocument(QJsonObject{
                             {u"access"_s, QString::fromLatin1(record.tokens.access)},
                             {u"refresh"_s, QString::fromLatin1(record.tokens.refresh)},
                             {u"lifetime"_s, qint64(record.tokens.lifetime.count())},
                             {u"expires"_s, record.expires.toString(Qt::ISODate)},
                             {u"personId"_s, record.account.personId},
                             {u"personName"_s, record.account.personName},
                             {u"siteId"_s, record.account.siteId},
                             {u"site"_s, record.account.site.toString()},
                         })
        .toJson(QJsonDocument::Compact);
}

std::optional<Session::Record> Session::parse(const QByteArray& secret)
{
    const QJsonObject json = QJsonDocument::fromJson(secret).object();
    const auto text = [&](QLatin1StringView name) { return json[name].toString(); };
    const Record record{
        {text("personId"_L1), text("personName"_L1), text("siteId"_L1), QUrl(text("site"_L1))},
        {text("access"_L1).toLatin1(), text("refresh"_L1).toLatin1(),
         std::chrono::seconds(json["lifetime"_L1].toInteger())},
        QDateTime::fromString(text("expires"_L1), Qt::ISODate)};
    if (record.tokens.refresh.isEmpty() || record.account.siteId.isEmpty())
        return {};
    return record;
}

template <typename Value>
void Session::onStore(std::function<Value()> job, std::function<void(const Value&)> done)
{
    QMetaObject::invokeMethod(
        m_storeWorker.get(), [this, round = m_round, job = std::move(job), done = std::move(done)] {
            const Value value = job();
            QMetaObject::invokeMethod(m_worker.get(), [this, round, value, done] {
                if (round == m_round)
                    done(value);
            });
        });
}

Session::Lock Session::lock()
{
    if (m_lock->isLocked() || m_lock->tryLock(lockTime))
        return Lock::Held;
    // Without a place for the lock there is also no other copy that could use it.
    return m_lock->error() == QLockFile::LockFailedError ? Lock::Busy : Lock::Held;
}

void Session::unlock()
{
    QMetaObject::invokeMethod(m_storeWorker.get(), [this] { m_lock->unlock(); });
}

void Session::restore(const Account& account)
{
    QMetaObject::invokeMethod(m_worker.get(), [this, account] {
        forget();
        m_account = account;
    });
}

void Session::signIn(const BrowserPages& pages)
{
    QMetaObject::invokeMethod(m_worker.get(), [this, pages] {
        // Also frees the port of an earlier try.
        delete m_signIn;
        m_signIn = new SignIn(m_setup.signIn, pages, m_network, m_worker.get());
        connect(m_signIn, &SignIn::pageReady, this, &Session::browserNeeded);
        connect(m_signIn, &SignIn::returned, this, &Session::browserReturned);
        connect(m_signIn, &SignIn::sitesFound, this, &Session::sitesFound);
        connect(m_signIn, &SignIn::failed, this, &Session::signInFailed);
        connect(m_signIn, &SignIn::finished, m_worker.get(),
                [this](const Account& account, const Tokens& tokens) {
                    finishSignIn(account, tokens);
                });
        m_signIn->start();
    });
}

void Session::cancelSignIn()
{
    QMetaObject::invokeMethod(m_worker.get(), [this] { delete std::exchange(m_signIn, nullptr); });
}

void Session::chooseSite(int index)
{
    QMetaObject::invokeMethod(m_worker.get(), [this, index] {
        if (m_signIn)
            m_signIn->chooseSite(index);
    });
}

void Session::finishSignIn(const Account& account, const Tokens& tokens)
{
    using Status = TokenStore::Status;
    forget();
    const Record record{account, tokens,
                        QDateTime::currentDateTimeUtc().addSecs(tokens.lifetime.count())};
    onStore<Status>(
        [this, secret = write(record)] {
            // Another copy that is renewing the earlier sign-in must not write over this one.
            lock();
            const Status status = m_store->save(secret);
            m_lock->unlock();
            return status;
        },
        [this, record](const Status& status) {
            use(record);
            if (status != Status::Done)
                m_stored.clear();
            emit signedIn(record.account, status == Status::Done      ? Kept::Yes
                                          : status == Status::NoStore ? Kept::NoStore
                                                                      : Kept::Refused);
        });
}

void Session::signOut()
{
    QMetaObject::invokeMethod(m_worker.get(), [this] {
        delete std::exchange(m_signIn, nullptr);
        forget();
        onStore<bool>(
            [this] {
                lock();
                const TokenStore::Status status = m_store->remove();
                m_lock->unlock();
                bool isClean =
                    status == TokenStore::Status::Done || status == TokenStore::Status::NoStore;
                for (const QString& file : std::as_const(m_setup.savedFiles))
                    isClean &= !QFile::exists(file) || QFile::remove(file);
                return isClean;
            },
            [this](const bool& isClean) { emit signedOut(isClean); });
    });
}

void Session::authorize(const QByteArray& refused, QObject* receiver,
                        std::function<void(const Permit&)> done)
{
    auto deliver = [target = QPointer<QObject>(receiver),
                    done = std::move(done)](const Permit& permit) {
        if (target)
            QMetaObject::invokeMethod(
                target, [done, permit] { done(permit); }, Qt::QueuedConnection);
    };
    QMetaObject::invokeMethod(m_worker.get(), [this, refused, deliver = std::move(deliver)] {
        if (!m_account) {
            deliver({JiraError::signedOut(), {}});
        } else if (isUsable(refused)) {
            deliver({{}, authorization()});
        } else {
            m_waiting.append({refused, deliver});
            renew();
        }
    });
}

QByteArray Session::authorization() const
{
    return "Bearer " + m_tokens.access;
}

bool Session::isUsable(const QByteArray& refused) const
{
    return !m_tokens.access.isEmpty() && !m_isFresh.hasExpired() && authorization() != refused;
}

void Session::use(const Record& record)
{
    m_account = record.account;
    m_tokens = record.tokens;
    m_stored = record.tokens.refresh;
    // The clock of the computer can be wrong or can have been changed. A token that is used too
    // long is refused by Jira and then renewed.
    const auto left = std::chrono::seconds(QDateTime::currentDateTimeUtc().secsTo(record.expires));
    // A negative time would mean forever.
    m_isFresh.setRemainingTime(
        std::max(std::chrono::seconds(0), std::min(left, record.tokens.lifetime) - margin));
}

void Session::renew()
{
    if (std::exchange(m_isRenewing, true))
        return;
    using Found = std::pair<Lock, TokenStore::Reading>;
    onStore<Found>(
        [this]() -> Found {
            const Lock held = lock();
            return {held, held == Lock::Held ? m_store->read() : TokenStore::Reading()};
        },
        [this](const Found& found) { renewFrom(found.first, found.second); });
}

void Session::renewFrom(Lock lock, const TokenStore::Reading& reading)
{
    using Status = TokenStore::Status;
    if (lock == Lock::Busy) {
        answerAll(JiraError::signInDown());
        return;
    }
    const std::optional<Record> record =
        reading.status == Status::Done ? parse(reading.secret) : std::nullopt;
    if (record && !record->account.isSameAs(*m_account)) {
        unlock();
        forget();
        use(*record);
        emit signedIn(record->account, Kept::Yes);
        return;
    }
    // Another copy of the app may have renewed the sign-in while this one waited for the lock.
    if (record && record->tokens.refresh != m_stored) {
        use(*record);
        if (std::ranges::all_of(m_waiting, [this](const auto& w) { return isUsable(w.refused); })) {
            unlock();
            answerAll();
            return;
        }
    }
    const bool isGone =
        reading.status == Status::Missing || (reading.status == Status::Done && !record);
    if (isGone && (m_tokens.refresh.isEmpty() || !m_stored.isEmpty())) {
        unlock();
        end();
        return;
    }
    if (m_tokens.refresh.isEmpty()) {
        unlock();
        answerAll(JiraError::signInLocked());
        return;
    }
    askServer(false);
}

void Session::askServer(bool isSecondTry)
{
    m_isSwapping = true;
    m_server->refresh(
        m_tokens.refresh, [this, isSecondTry, round = m_round](const AuthServer::Reply& reply) {
            using Result = AuthServer::Result;
            if (round != m_round) {
                m_isSwapping = false;
                return;
            }
            if (reply.result == Result::Done) {
                keep(reply.tokens);
                return;
            }
            // The answer can be lost after the tokens were swapped. Atlassian accepts the old one
            // again for a few minutes.
            if (reply.result == Result::NoAnswer && !isSecondTry) {
                askServer(true);
                return;
            }
            m_isSwapping = false;
            if (reply.result == Result::SignInAgain) {
                onStore<TokenStore::Status>(
                    [this] {
                        const TokenStore::Status status = m_store->remove();
                        m_lock->unlock();
                        return status;
                    },
                    [this](const TokenStore::Status&) { end(); });
                return;
            }
            unlock();
            if (reply.result == Result::Limited) {
                // Requests that can still use the current token do so. The others go on waiting.
                for (const Waiting& waiting : std::exchange(m_waiting, {})) {
                    if (m_tokens.access.isEmpty() || authorization() == waiting.refused)
                        m_waiting.append(waiting);
                    else
                        waiting.done({{}, authorization()});
                }
                QTimer::singleShot(SignIn::pauseBefore(m_limited++, m_setup.signIn.pause),
                                   m_worker.get(), [this, round] {
                                       if (round != m_round)
                                           return;
                                       m_isRenewing = false;
                                       renew();
                                   });
                return;
            }
            answerAll(reply.result == Result::Offline      ? JiraError::offline()
                      : reply.result == Result::WrongClock ? JiraError::wrongClock()
                                                           : JiraError::signInDown());
        });
}

// The new tokens are saved before anything uses them.
void Session::keep(const Tokens& tokens)
{
    using Status = TokenStore::Status;
    const Record record{*m_account, tokens,
                        QDateTime::currentDateTimeUtc().addSecs(tokens.lifetime.count())};
    onStore<Status>(
        [this, secret = write(record)] {
            const Status status = m_store->save(secret);
            m_lock->unlock();
            m_isSwapping = false;
            return status;
        },
        [this, record](const Status& status) {
            const QByteArray before = m_stored;
            use(record);
            if (status != Status::Done) {
                m_stored = before;
                // Known already when there was never a place to save it.
                if (!before.isEmpty())
                    emit notKept();
            }
            answerAll();
        });
}

void Session::answerAll()
{
    m_isRenewing = false;
    m_limited = 0;
    for (const Waiting& waiting : std::exchange(m_waiting, {}))
        waiting.done({{}, authorization()});
}

void Session::answerAll(const JiraError& error)
{
    m_isRenewing = false;
    for (const Waiting& waiting : std::exchange(m_waiting, {})) {
        // The current token may still work, even when it could not be renewed early.
        if (!m_tokens.access.isEmpty() && authorization() != waiting.refused)
            waiting.done({{}, authorization()});
        else
            waiting.done({error, {}});
    }
}

void Session::end()
{
    forget();
    emit ended();
}

void Session::forget()
{
    ++m_round;
    m_isRenewing = false;
    m_limited = 0;
    m_account.reset();
    m_tokens = {};
    m_stored.clear();
    for (const Waiting& waiting : std::exchange(m_waiting, {}))
        waiting.done({JiraError::signedOut(), {}});
}
