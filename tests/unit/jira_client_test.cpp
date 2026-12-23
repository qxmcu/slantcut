#include "api/jira_client.h"
#include "core/adf_document.h"
#include "fake_jira.h"

#include <QNetworkReply>
#include <QSslError>
#include <QTest>

using namespace Qt::StringLiterals;
using Kind = JiraError::Kind;
using Result = SaveCommentReply::Result;

namespace
{
QJsonObject body(const QString& words)
{
    return adf::document(
        {QJsonObject{{u"type"_s, u"paragraph"_s}, {u"content"_s, QJsonArray{adf::text(words)}}}});
}

QJsonObject comment(const QString& words)
{
    return {{u"id"_s, u"10001"_s},
            {u"author"_s, QJsonObject{{u"displayName"_s, u"Sample Person"_s}}},
            {u"updated"_s, u"2026-12-22T11:00:00.000+0000"_s},
            {u"body"_s, body(words)}};
}

// A secure connection that did not come about.
class RefusedReply : public QNetworkReply
{
public:
    void abort() override {}

protected:
    qint64 readData(char*, qint64) override
    {
        return -1;
    }
};
} // namespace

class JiraClientTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void savesAComment();
    void doesNotOverwriteAChange();
    void keepsTheAudience();
    void aRenamedPersonIsNotAConflict();
    void explainsErrors_data();
    void explainsErrors();
    void saysWhenThereIsNoConnection();
    void saysWhenJiraIsTooSlow();
    void noticesASaveWhoseAnswerWasLost();
    void refusesARedirect();
    void dropsRepliesForDeletedReceivers();
    void noticesAWrongClock_data();
    void noticesAWrongClock();

private:
    SaveCommentReply save(const QString& words);

    std::unique_ptr<FakeJira> m_jira;
    std::unique_ptr<JiraClient> m_client;
    Comment m_base;
};

void JiraClientTest::init()
{
    m_client.reset();
    m_jira = std::make_unique<FakeJira>();
    QVERIFY(m_jira->listen(QHostAddress::LocalHost));
    m_jira->setComment(u"SLT-1"_s, comment(u"First"_s));
    m_client = std::make_unique<JiraClient>(m_jira->address(), "Basic dGVzdA==");
    m_base = {u"10001"_s, {}, {}, body(u"First"_s)};
}

SaveCommentReply JiraClientTest::save(const QString& words)
{
    SaveCommentReply answer;
    bool finished = false;
    m_client->saveComment(u"SLT-1"_s, m_base, body(words), this,
                          [&](const SaveCommentReply& reply) {
                              answer = reply;
                              finished = true;
                          });
    if (!QTest::qWaitFor([&] { return finished; }, 5000))
        qWarning("No answer arrived");
    return answer;
}

void JiraClientTest::savesAComment()
{
    const SaveCommentReply reply = save(u"Second"_s);
    QCOMPARE(reply.result, Result::Saved);
    QCOMPARE(reply.comment.body, body(u"Second"_s));
    QCOMPARE(m_jira->comment(u"SLT-1"_s, u"10001"_s)["body"_L1].toObject(), body(u"Second"_s));
    QCOMPARE(m_jira->requests().last().headers["authorization"], "Basic dGVzdA==");
}

void JiraClientTest::doesNotOverwriteAChange()
{
    m_jira->setComment(u"SLT-1"_s, comment(u"Changed by someone"_s));
    const SaveCommentReply reply = save(u"Mine"_s);
    QCOMPARE(reply.result, Result::ChangedInJira);
    QCOMPARE(reply.comment.body, body(u"Changed by someone"_s));
    QCOMPARE(reply.comment.author, u"Sample Person"_s);
    for (const FakeJira::Request& request : m_jira->requests())
        QCOMPARE(request.method, "GET");
}

void JiraClientTest::keepsTheAudience()
{
    QJsonObject limited = comment(u"First"_s);
    const QJsonObject audience{{u"type"_s, u"group"_s},
                               {u"value"_s, u"sample-group"_s},
                               {u"identifier"_s, u"sample-group-id"_s}};
    limited["visibility"_L1] = audience;
    m_jira->setComment(u"SLT-1"_s, limited);
    QCOMPARE(save(u"Second"_s).result, Result::Saved);
    QCOMPARE(m_jira->comment(u"SLT-1"_s, u"10001"_s)["visibility"_L1].toObject(),
             QJsonObject({{u"type"_s, u"group"_s}, {u"identifier"_s, u"sample-group-id"_s}}));
}

void JiraClientTest::aRenamedPersonIsNotAConflict()
{
    const auto mention = [](const QString& id, const QString& name) {
        return adf::document({QJsonObject{
            {u"type"_s, u"paragraph"_s},
            {u"content"_s, QJsonArray{QJsonObject{
                               {u"type"_s, u"mention"_s},
                               {u"attrs"_s, QJsonObject{{u"id"_s, id}, {u"text"_s, name}}}}}}}});
    };
    m_base.body = mention(u"1"_s, u"@Old Name"_s);
    QJsonObject renamed = comment({});
    renamed["body"_L1] = mention(u"1"_s, u"@New Name"_s);
    m_jira->setComment(u"SLT-1"_s, renamed);
    QCOMPARE(save(u"Second"_s).result, Result::Saved);

    renamed["body"_L1] = mention(u"2"_s, u"@Old Name"_s);
    m_jira->setComment(u"SLT-1"_s, renamed);
    QCOMPARE(save(u"Third"_s).result, Result::ChangedInJira);
}

void JiraClientTest::explainsErrors_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<QByteArray>("reply");
    QTest::addColumn<JiraError::Kind>("kind");
    QTest::addColumn<QString>("part");
    QTest::newRow("400") << 400 << QByteArray(R"({"errorMessages":["Too long."],"errors":{}})")
                         << Kind::Refused << u"Too long."_s;
    QTest::newRow("401") << 401 << QByteArray() << Kind::SignedOut << u"Sign in again"_s;
    QTest::newRow("403") << 403 << QByteArray() << Kind::NotAllowed << u"permission"_s;
    QTest::newRow("404") << 404 << QByteArray() << Kind::NotFound << u"deleted"_s;
    QTest::newRow("409") << 409 << QByteArray() << Kind::Conflict << u"same time"_s;
    QTest::newRow("429") << 429 << QByteArray() << Kind::Busy << u"7 second"_s;
    QTest::newRow("500") << 500 << QByteArray("<html>") << Kind::JiraDown << u"few minutes"_s;
    QTest::newRow("503") << 503 << QByteArray() << Kind::JiraDown << u"few minutes"_s;
    QTest::newRow("not JSON") << 200 << QByteArray("<html>") << Kind::BadReply << u"understand"_s;
}

void JiraClientTest::explainsErrors()
{
    QFETCH(int, status);
    QFETCH(QByteArray, reply);
    QFETCH(JiraError::Kind, kind);
    QFETCH(QString, part);
    for (const QByteArray method : {"GET", "PUT"}) {
        m_jira->failNext(method, {.status = status, .body = reply, .retryAfter = "7"});
        const SaveCommentReply answer = save(u"Second"_s);
        QCOMPARE(answer.result, Result::Failed);
        QCOMPARE(answer.error.kind, kind);
        QVERIFY2(answer.error.message.contains(part), qPrintable(answer.error.message));
        QCOMPARE(m_jira->comment(u"SLT-1"_s, u"10001"_s)["body"_L1].toObject(), body(u"First"_s));
    }
    if (kind == Kind::Busy)
        QCOMPARE(JiraError::fromStatus(429, {}, 7).retryAfterSeconds, 7);
}

void JiraClientTest::saysWhenThereIsNoConnection()
{
    m_jira->close();
    QCOMPARE(save(u"Second"_s).error.kind, Kind::Offline);
}

void JiraClientTest::saysWhenJiraIsTooSlow()
{
    m_client->setTimeout(std::chrono::milliseconds(200));
    m_jira->failNext("GET", {.neverAnswer = true});
    QCOMPARE(save(u"Second"_s).error.kind, Kind::Timeout);
}

void JiraClientTest::noticesASaveWhoseAnswerWasLost()
{
    m_client->setTimeout(std::chrono::milliseconds(300));
    m_jira->failNext("PUT", {.neverAnswer = true});
    const SaveCommentReply reply = save(u"Second"_s);
    QCOMPARE(reply.result, Result::Saved);
    int writes = 0;
    for (const FakeJira::Request& request : m_jira->requests())
        writes += request.method == "PUT";
    QCOMPARE(writes, 1);
}

void JiraClientTest::refusesARedirect()
{
    m_jira->failNext("GET", {.status = 302});
    QCOMPARE(save(u"Second"_s).error.kind, Kind::BadReply);
    QCOMPARE(m_jira->requests().size(), 1);
}

void JiraClientTest::dropsRepliesForDeletedReceivers()
{
    bool called = false;
    auto receiver = std::make_unique<QObject>();
    m_client->fetchComment(u"SLT-1"_s, u"10001"_s, receiver.get(),
                           [&](const CommentReply&) { called = true; });
    receiver.reset();
    QVERIFY(QTest::qWaitFor([&] { return !m_jira->requests().isEmpty(); }));
    QTest::qWait(100);
    QVERIFY(!called);
}

void JiraClientTest::noticesAWrongClock_data()
{
    QTest::addColumn<QSslError::SslError>("reason");
    QTest::addColumn<bool>("isClock");
    QTest::newRow("clock ahead") << QSslError::CertificateExpired << true;
    QTest::newRow("clock behind") << QSslError::CertificateNotYetValid << true;
    // These are not the fault of the clock, and must not send anyone to the date settings.
    QTest::newRow("other site") << QSslError::HostNameMismatch << false;
    QTest::newRow("unknown issuer") << QSslError::SelfSignedCertificateInChain << false;
}

void JiraClientTest::noticesAWrongClock()
{
    QFETCH(QSslError::SslError, reason);
    QFETCH(bool, isClock);
    RefusedReply reply;
    const std::shared_ptr<bool> clock = JiraError::watchClock(&reply);
    QVERIFY(!*clock);
    emit reply.sslErrors({QSslError(reason)});
    QCOMPARE(*clock, isClock);
}

QTEST_GUILESS_MAIN(JiraClientTest)
#include "jira_client_test.moc"
