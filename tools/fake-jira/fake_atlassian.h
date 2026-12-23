#pragma once

#include "fake_jira.h"

#include <QJsonArray>

// Copies the Slantcut server, Atlassian's list of sites and Jira behind a sign-in, all at one
// address. Like the real ones, it gives out a new refresh token for each old one.
class FakeAtlassian : public FakeJira
{
    Q_OBJECT

public:
    struct Problem {
        int status = 0;
        QByteArray body = {};
        bool dropConnection = false;
        // Does what was asked, but the answer never arrives.
        bool loseAnswer = false;
    };

    explicit FakeAtlassian(QObject* parent = nullptr);

    // The next requests to this path fail.
    void fail(const QByteArray& path, const Problem& problem, int times = 1);
    // Ends all problems.
    void work()
    {
        m_problems.clear();
    }
    // Waits before it answers a refresh.
    void setRefreshTime(std::chrono::milliseconds time)
    {
        m_refreshTime = time;
    }
    // Jira no longer accepts the access token. A refresh still works.
    void expire();
    // Neither token works any more.
    void revoke();
    void setLifetime(int seconds)
    {
        m_lifetime = seconds;
    }
    void setSites(const QJsonArray& sites)
    {
        m_sites = sites;
    }
    static QJsonObject site(const QString& name, const QString& scope = {});

    // Tokens as if the user had signed in before.
    QByteArray access() const;
    QByteArray refreshToken() const;
    // How many requests this path had.
    int count(const QByteArray& path) const;

signals:
    void jiraAsked(const QByteArray& authorization);

protected:
    bool answerFirst(QTcpSocket* socket, Request& request) override;

private:
    QByteArray newTokens();

    QHash<QByteArray, QList<Problem>> m_problems;
    QJsonArray m_sites;
    QByteArray m_verifier;
    std::chrono::milliseconds m_refreshTime{0};
    int m_lifetime = 3600;
    int m_number = 1;
    bool m_isExpired = false;
    bool m_isRevoked = false;
};
