#include "fake_atlassian.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QTcpSocket>
#include <QTimer>

using namespace Qt::StringLiterals;

FakeAtlassian::FakeAtlassian(QObject* parent) : FakeJira(parent), m_sites{site(u"example-one"_s)} {}

QJsonObject FakeAtlassian::site(const QString& name, const QString& scope)
{
    return {{u"id"_s, name + u"-id"_s},
            {u"name"_s, name},
            {u"url"_s, u"https://%1.atlassian.net"_s.arg(name)},
            {u"scopes"_s, QJsonArray{scope.isEmpty() ? u"read:jira-work"_s : scope}}};
}

void FakeAtlassian::fail(const QByteArray& path, const Problem& problem, int times)
{
    for (int i = 0; i < times; ++i)
        m_problems[path].append(problem);
}

void FakeAtlassian::expire()
{
    m_isExpired = true;
}

void FakeAtlassian::revoke()
{
    m_isRevoked = true;
}

QByteArray FakeAtlassian::access() const
{
    return "fake-access-" + QByteArray::number(m_number);
}

QByteArray FakeAtlassian::refreshToken() const
{
    return "fake-refresh-" + QByteArray::number(m_number);
}

int FakeAtlassian::count(const QByteArray& path) const
{
    return int(std::ranges::count_if(requests(),
                                     [&](const Request& request) { return request.path == path; }));
}

QByteArray FakeAtlassian::newTokens()
{
    ++m_number;
    m_isExpired = false;
    return QJsonDocument(QJsonObject{{u"access_token"_s, QString::fromLatin1(access())},
                                     {u"refresh_token"_s, QString::fromLatin1(refreshToken())},
                                     {u"expires_in"_s, m_lifetime}})
        .toJson();
}

bool FakeAtlassian::answerFirst(QTcpSocket* socket, Request& request)
{
    Problem problem;
    if (QList<Problem>& problems = m_problems[request.path]; !problems.isEmpty())
        problem = problems.takeFirst();
    if (problem.dropConnection) {
        socket->abort();
        return true;
    }
    if (problem.status) {
        send(socket, problem.status, problem.body);
        return true;
    }
    const auto answer = [&](int status, const QByteArray& body) {
        if (problem.loseAnswer)
            socket->abort();
        else
            send(socket, status, body);
        return true;
    };
    if (request.path == "/token") {
        const bool isWhole = request.body["code"_L1].toString() == u"fake-code"_s &&
                             request.body["verifier"_L1].toString().size() >= 43;
        m_isRevoked &= !isWhole;
        return isWhole ? answer(200, newTokens()) : answer(401, R"({"error":"sign_in_again"})");
    }
    if (request.path == "/refresh") {
        // The token before this one works too, as in the first minutes after a swap.
        const QByteArray token = request.body["refresh_token"_L1].toString().toLatin1();
        const bool isKnown =
            token == refreshToken() || token == "fake-refresh-" + QByteArray::number(m_number - 1);
        if (m_isRevoked || !isKnown)
            return answer(401, R"({"error":"sign_in_again"})");
        const QByteArray body = newTokens();
        if (m_refreshTime.count() == 0)
            return answer(200, body);
        QTimer::singleShot(m_refreshTime, socket, [socket, body] { send(socket, 200, body); });
        return true;
    }
    const QByteArray authorization = request.headers.value("authorization");
    const bool isAllowed = !m_isExpired && !m_isRevoked && authorization == "Bearer " + access();
    if (request.path == "/oauth/token/accessible-resources")
        return isAllowed ? answer(200, QJsonDocument(m_sites).toJson()) : answer(401, "{}");
    if (!request.path.startsWith("/ex/jira/"))
        return answer(404, "{}");
    emit jiraAsked(authorization);
    if (!isAllowed)
        return answer(401, R"({"code":401,"message":"Unauthorized"})");
    // The rest is Jira itself.
    request.path = request.path.sliced(request.path.indexOf("/rest/"));
    return false;
}
