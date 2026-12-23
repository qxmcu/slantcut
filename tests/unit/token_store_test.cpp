#include "platform/token_store.h"

#include <QTest>
#include <QUuid>

using namespace Qt::StringLiterals;
using Status = TokenStore::Status;

// Uses the real password store of the system, with entries of its own.
class TokenStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void savesReadsAndRemoves();
    void replacesTheOldSecret();
    void keepsALongSecret();
    void anotherCopySeesTheSameSecret();
    void namesAreSeparate();
    void saysWhenThereIsNoStore();

private:
    // Set by the CI step that starts Linux without a password store.
    const bool m_hasStore = qEnvironmentVariable("SLANTCUT_PASSWORD_STORE") != u"none";
    QString m_name;
    std::unique_ptr<TokenStore> m_store;
};

void TokenStoreTest::init()
{
    m_name = u"Test "_s + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_store = TokenStore::open(m_name);
    if (!m_hasStore &&
        QLatin1StringView(QTest::currentTestFunction()) != "saysWhenThereIsNoStore"_L1)
        QSKIP("This run has no password store on purpose");
}

void TokenStoreTest::cleanup()
{
    if (m_hasStore)
        QCOMPARE(m_store->remove(), Status::Done);
}

void TokenStoreTest::savesReadsAndRemoves()
{
    QCOMPARE(m_store->read().status, Status::Missing);
    QCOMPARE(m_store->save("fake-secret"), Status::Done);
    QCOMPARE(m_store->read().status, Status::Done);
    QCOMPARE(m_store->read().secret, "fake-secret");
    QCOMPARE(m_store->remove(), Status::Done);
    QCOMPARE(m_store->read().status, Status::Missing);
    QCOMPARE(m_store->remove(), Status::Done);
}

void TokenStoreTest::replacesTheOldSecret()
{
    // From long to short and back, because Windows keeps a long secret in parts.
    for (const QByteArray& secret :
         {QByteArray(7000, 'a'), QByteArray("short"), QByteArray(5120, 'b'), QByteArray("c")}) {
        QCOMPARE(m_store->save(secret), Status::Done);
        QCOMPARE(m_store->read().secret, secret);
    }
}

void TokenStoreTest::keepsALongSecret()
{
    // Two tokens of Atlassian take about 4,000 characters.
    QByteArray secret;
    for (int i = 0; secret.size() < 16000; ++i)
        secret += QByteArray::number(i) + ',';
    QCOMPARE(m_store->save(secret), Status::Done);
    QCOMPARE(m_store->read().secret, secret);
}

void TokenStoreTest::anotherCopySeesTheSameSecret()
{
    QCOMPARE(m_store->save("first"), Status::Done);
    const std::unique_ptr<TokenStore> other = TokenStore::open(m_name);
    QCOMPARE(other->read().secret, "first");
    QCOMPARE(other->save("second"), Status::Done);
    QCOMPARE(m_store->read().secret, "second");
}

void TokenStoreTest::namesAreSeparate()
{
    const std::unique_ptr<TokenStore> other = TokenStore::open(m_name + u" other"_s);
    QCOMPARE(m_store->save("mine"), Status::Done);
    QCOMPARE(other->read().status, Status::Missing);
    QCOMPARE(other->save("theirs"), Status::Done);
    QCOMPARE(m_store->read().secret, "mine");
    QCOMPARE(other->remove(), Status::Done);
    QCOMPARE(m_store->read().secret, "mine");
}

void TokenStoreTest::saysWhenThereIsNoStore()
{
    if (m_hasStore)
        QSKIP("This run has a password store");
    QCOMPARE(m_store->read().status, Status::NoStore);
    QCOMPARE(m_store->save("fake-secret"), Status::NoStore);
    QCOMPARE(m_store->remove(), Status::NoStore);
}

QTEST_GUILESS_MAIN(TokenStoreTest)
#include "token_store_test.moc"
