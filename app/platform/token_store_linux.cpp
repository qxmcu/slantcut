#include "platform/token_store.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QMap>
#include <QSemaphore>
#include <QThread>

using namespace Qt::StringLiterals;

// The Secret Service API of freedesktop.org, which GNOME Keyring and KWallet offer over D-Bus:
// https://specifications.freedesktop.org/secret-service-spec/latest/

using Attributes = QMap<QString, QString>;

struct WireSecret {
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType;
};
Q_DECLARE_METATYPE(WireSecret)

QDBusArgument& operator<<(QDBusArgument& argument, const WireSecret& secret)
{
    argument.beginStructure();
    argument << secret.session << secret.parameters << secret.value << secret.contentType;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, WireSecret& secret)
{
    argument.beginStructure();
    argument >> secret.session >> secret.parameters >> secret.value >> secret.contentType;
    argument.endStructure();
    return argument;
}

// Waits for the user's answer to a question of the keyring, such as its password. It lives on a
// thread of its own, because the calling thread is blocked.
class KeyringAnswer : public QObject
{
    Q_OBJECT

public:
    QSemaphore arrived;
    bool isDismissed = true;

public slots:
    void completed(bool dismissed, const QDBusVariant&)
    {
        isDismissed = dismissed;
        arrived.release();
    }
};

namespace
{
const QString service = u"org.freedesktop.secrets"_s;
const QString servicePath = u"/org/freedesktop/secrets"_s;
const QString serviceApi = u"org.freedesktop.Secret.Service"_s;
const QString collectionApi = u"org.freedesktop.Secret.Collection"_s;
const QString itemApi = u"org.freedesktop.Secret.Item"_s;
const QString promptApi = u"org.freedesktop.Secret.Prompt"_s;
constexpr int longestAnswer = 180;

bool isNothing(const QDBusObjectPath& path)
{
    return path.path().isEmpty() || path.path() == u"/"_s;
}

class SecretService : public TokenStore
{
public:
    explicit SecretService(const QString& name)
        : m_attributes{{u"application"_s, u"io.github.qxmcu.slantcut"_s}, {u"name"_s, name}}
    {
        qDBusRegisterMetaType<Attributes>();
        qDBusRegisterMetaType<WireSecret>();
    }

    Reading read() override
    {
        QDBusObjectPath item;
        if (const Status status = findItem(item); status != Status::Done)
            return {status};
        QDBusObjectPath session;
        if (const Status status = openSession(session); status != Status::Done)
            return {status};
        const QDBusMessage reply =
            call(item.path(), itemApi, u"GetSecret"_s, {QVariant::fromValue(session)});
        closeSession(session);
        if (const Status status = statusOf(reply); status != Status::Done)
            return {status};
        return {Status::Done,
                qdbus_cast<WireSecret>(reply.arguments().value(0).value<QDBusArgument>()).value};
    }

    Status save(const QByteArray& secret) override
    {
        QDBusObjectPath collection;
        if (const Status status = defaultCollection(collection); status != Status::Done)
            return status;
        QDBusObjectPath session;
        if (const Status status = openSession(session); status != Status::Done)
            return status;
        const QVariantMap properties{
            {itemApi + u".Label"_s, u"Slantcut"_s},
            {itemApi + u".Attributes"_s, QVariant::fromValue(m_attributes)},
        };
        const WireSecret wire{session, {}, secret, u"text/plain"_s};
        const QDBusMessage reply = call(collection.path(), collectionApi, u"CreateItem"_s,
                                        {properties, QVariant::fromValue(wire), true});
        Status status = statusOf(reply);
        if (status == Status::Done)
            status = answer(reply.arguments().value(1).value<QDBusObjectPath>());
        closeSession(session);
        return status;
    }

    Status remove() override
    {
        QDBusObjectPath item;
        const Status found = findItem(item);
        if (found != Status::Done)
            return found == Status::Missing ? Status::Done : found;
        const QDBusMessage reply = call(item.path(), itemApi, u"Delete"_s);
        const Status status = statusOf(reply);
        return status == Status::Done ? answer(reply.arguments().value(0).value<QDBusObjectPath>())
                                      : status;
    }

private:
    static QDBusMessage call(const QString& path, const QString& api, const QString& method,
                             const QVariantList& arguments = {})
    {
        QDBusMessage message = QDBusMessage::createMethodCall(service, path, api, method);
        message.setArguments(arguments);
        return QDBusConnection::sessionBus().call(message);
    }

    static Status statusOf(const QDBusMessage& reply)
    {
        if (reply.type() == QDBusMessage::ReplyMessage)
            return Status::Done;
        const QString error = reply.errorName();
        qWarning("The Secret Service answered with %s", qPrintable(error));
        // Nothing offers the service, or nothing could start it.
        static const QStringList absent{
            u"org.freedesktop.DBus.Error.ServiceUnknown"_s,
            u"org.freedesktop.DBus.Error.NameHasNoOwner"_s,
            u"org.freedesktop.DBus.Error.Disconnected"_s,
            u"org.freedesktop.DBus.Error.NoServer"_s,
        };
        const bool isAbsent = absent.contains(error) || error.isEmpty() ||
                              error.startsWith(u"org.freedesktop.DBus.Error.Spawn"_s);
        return isAbsent || !QDBusConnection::sessionBus().isConnected() ? Status::NoStore
                                                                        : Status::Refused;
    }

    // Shows the keyring's question, if it has one, and waits for the user.
    static Status answer(const QDBusObjectPath& prompt)
    {
        if (isNothing(prompt))
            return Status::Done;
        QThread thread;
        KeyringAnswer waiting;
        waiting.moveToThread(&thread);
        thread.start();
        QDBusConnection bus = QDBusConnection::sessionBus();
        const QString signal = u"Completed"_s;
        bus.connect(service, prompt.path(), promptApi, signal, &waiting,
                    SLOT(completed(bool, QDBusVariant)));
        const Status shown = statusOf(call(prompt.path(), promptApi, u"Prompt"_s, {QString()}));
        bool isAnswered = false;
        if (shown == Status::Done) {
            // In short steps, so that the app can close while the question is open.
            for (int i = 0; i < longestAnswer * 5 && !isAnswered; ++i) {
                isAnswered = waiting.arrived.tryAcquire(1, 200);
                if (QThread::currentThread()->isInterruptionRequested())
                    break;
            }
        }
        bus.disconnect(service, prompt.path(), promptApi, signal, &waiting,
                       SLOT(completed(bool, QDBusVariant)));
        thread.quit();
        thread.wait();
        if (shown != Status::Done)
            return shown;
        return isAnswered && !waiting.isDismissed ? Status::Done : Status::Refused;
    }

    // The bus only connects programs of the same user, so the secret needs no extra encryption.
    static Status openSession(QDBusObjectPath& session)
    {
        const QDBusMessage reply = call(servicePath, serviceApi, u"OpenSession"_s,
                                        {u"plain"_s, QVariant::fromValue(QDBusVariant(QString()))});
        session = reply.arguments().value(1).value<QDBusObjectPath>();
        return statusOf(reply);
    }

    static void closeSession(const QDBusObjectPath& session)
    {
        call(session.path(), u"org.freedesktop.Secret.Session"_s, u"Close"_s);
    }

    static Status unlock(const QDBusObjectPath& path)
    {
        const QDBusMessage reply = call(servicePath, serviceApi, u"Unlock"_s,
                                        {QVariant::fromValue(QList<QDBusObjectPath>{path})});
        const Status status = statusOf(reply);
        return status == Status::Done ? answer(reply.arguments().value(1).value<QDBusObjectPath>())
                                      : status;
    }

    Status findItem(QDBusObjectPath& item) const
    {
        const QDBusMessage reply =
            call(servicePath, serviceApi, u"SearchItems"_s, {QVariant::fromValue(m_attributes)});
        if (const Status status = statusOf(reply); status != Status::Done)
            return status;
        const auto paths = [&](int i) {
            return qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().value(i));
        };
        if (const QList<QDBusObjectPath> open = paths(0); !open.isEmpty()) {
            item = open.first();
            return Status::Done;
        }
        const QList<QDBusObjectPath> locked = paths(1);
        if (locked.isEmpty())
            return Status::Missing;
        item = locked.first();
        return unlock(item);
    }

    static Status defaultCollection(QDBusObjectPath& collection)
    {
        const QDBusMessage reply = call(servicePath, serviceApi, u"ReadAlias"_s, {u"default"_s});
        if (const Status status = statusOf(reply); status != Status::Done)
            return status;
        collection = reply.arguments().value(0).value<QDBusObjectPath>();
        return isNothing(collection) ? newCollection(collection) : unlock(collection);
    }

    // A new user has no keyring yet. The service asks for a password for it.
    static Status newCollection(QDBusObjectPath& collection)
    {
        const QVariantMap properties{{collectionApi + u".Label"_s, u"Default keyring"_s}};
        const QDBusMessage reply =
            call(servicePath, serviceApi, u"CreateCollection"_s, {properties, u"default"_s});
        if (const Status status = statusOf(reply); status != Status::Done)
            return status;
        const Status status = answer(reply.arguments().value(1).value<QDBusObjectPath>());
        if (status != Status::Done)
            return status;
        const QDBusMessage now = call(servicePath, serviceApi, u"ReadAlias"_s, {u"default"_s});
        collection = now.arguments().value(0).value<QDBusObjectPath>();
        return isNothing(collection) ? Status::Refused : statusOf(now);
    }

    Attributes m_attributes;
};
} // namespace

std::unique_ptr<TokenStore> TokenStore::open(const QString& name)
{
    return std::make_unique<SecretService>(name);
}

#include "token_store_linux.moc"
