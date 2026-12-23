#include "api/sign_in.h"

#include "api/jira_error.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QTimer>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace
{
// Public. The secret that belongs to it is only on the server.
const QString clientId = u"lcdqgvl7SBraS7FeTFdCITOIUwTXOPx6"_s;
constexpr std::chrono::seconds requestTime(20);
constexpr int mostAttempts = 6;

QByteArray randomWord()
{
    QByteArray bytes(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(bytes.data()),
                                          bytes.size() / qsizetype(sizeof(quint32)));
    return bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}
} // namespace

SignIn::SignIn(const Setup& setup, const BrowserPages& pages, QNetworkAccessManager* network,
               QObject* parent)
    : QObject(parent), m_setup(setup), m_network(network),
      m_server(new AuthServer(setup.server, network, this)), m_state(randomWord()),
      m_verifier(randomWord())
{
    m_callback = new SignInCallback(m_state, pages, this);
}

// docs/scopes.md says what each one is for.
QStringList SignIn::scopes()
{
    return {u"offline_access"_s,
            u"read:jira-user"_s,
            u"read:jira-work"_s,
            u"write:jira-work"_s,
            u"read:board-scope:jira-software"_s,
            u"read:board-scope.admin:jira-software"_s,
            u"read:sprint:jira-software"_s,
            u"read:project:jira"_s,
            u"read:issue-details:jira"_s,
            u"read:jql:jira"_s};
}

std::chrono::milliseconds SignIn::pauseBefore(int attempt, std::chrono::milliseconds first)
{
    const auto longest = first * (1 << std::min(attempt, 3));
    return longest / 2 + longest * QRandomGenerator::global()->bounded(1000) / 2000;
}

void SignIn::start()
{
    if (!m_callback->listen(m_setup.port)) {
        stop(SignInProblem::PortBusy);
        return;
    }
    connect(m_callback, &SignInCallback::codeArrived, this, [this](const QByteArray& code) {
        emit returned();
        swapCode(code, 0);
    });
    connect(m_callback, &SignInCallback::refused, this,
            [this](const QString& error, const QString& description) {
                if (description.contains(u"admin"_s, Qt::CaseInsensitive))
                    stop(SignInProblem::NeedsApproval);
                else
                    stop(error == u"access_denied" ? SignInProblem::Cancelled
                                                   : SignInProblem::Failed);
            });
    auto* patience = new QTimer(this);
    patience->setSingleShot(true);
    connect(patience, &QTimer::timeout, this, [this] { stop(SignInProblem::TookTooLong); });
    connect(this, &SignIn::returned, patience, &QTimer::stop);
    patience->start(m_setup.patience);

    const QByteArray challenge =
        QCryptographicHash::hash(m_verifier, QCryptographicHash::Sha256)
            .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    QUrl page = m_setup.page;
    QByteArray query;
    for (const auto& [name, value] : std::initializer_list<std::pair<const char*, QString>>{
             {"audience", u"api.atlassian.com"_s},
             {"client_id", clientId},
             {"scope", scopes().join(u' ')},
             {"redirect_uri", u"http://localhost:%1/callback"_s.arg(m_setup.port)},
             {"state", QString::fromLatin1(m_state)},
             {"response_type", u"code"_s},
             {"prompt", u"consent"_s},
             {"code_challenge", QString::fromLatin1(challenge)},
             {"code_challenge_method", u"S256"_s}}) {
        query +=
            (query.isEmpty() ? "" : "&") + QByteArray(name) + '=' + QUrl::toPercentEncoding(value);
    }
    page.setQuery(QString::fromLatin1(query));
    emit pageReady(page);
}

void SignIn::swapCode(const QByteArray& code, int attempt)
{
    m_server->swapCode(code, m_verifier, [=, this](const AuthServer::Reply& reply) {
        using Result = AuthServer::Result;
        switch (reply.result) {
        case Result::Done:
            m_tokens = reply.tokens;
            fetchSites();
            break;
        case Result::Limited:
            // Nothing is wrong, so nothing is said. The screen still shows that it is working.
            if (attempt < mostAttempts)
                QTimer::singleShot(pauseBefore(attempt, m_setup.pause), this,
                                   [=, this] { swapCode(code, attempt + 1); });
            else
                stop(SignInProblem::ServerDown);
            break;
        case Result::Offline:
            stop(SignInProblem::Offline);
            break;
        case Result::WrongClock:
            stop(SignInProblem::WrongClock);
            break;
        case Result::SignInAgain:
            stop(SignInProblem::Failed);
            break;
        case Result::NoAnswer:
        case Result::Down:
            stop(SignInProblem::ServerDown);
            break;
        }
    });
}

void SignIn::get(const QString& path, std::function<void(int, const QJsonDocument&)> done)
{
    QUrl address = m_setup.api;
    address.setPath(path);
    QNetworkRequest request(address);
    request.setRawHeader("Authorization", "Bearer " + m_tokens.access);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, JiraError::userAgent());
    request.setTransferTimeout(requestTime);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply* reply = m_network->get(request);
    const auto clock = JiraError::watchClock(reply);
    connect(reply, &QNetworkReply::finished, this, [=, this, done = std::move(done)] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (*clock)
            stop(SignInProblem::WrongClock);
        else if (status == 0)
            stop(SignInProblem::Offline);
        else
            done(status, QJsonDocument::fromJson(reply->readAll()));
    });
}

void SignIn::fetchSites()
{
    get(u"/oauth/token/accessible-resources"_s, [this](int status, const QJsonDocument& reply) {
        if (status != 200 || !reply.isArray()) {
            stop(SignInProblem::Failed);
            return;
        }
        for (const QJsonValue& value : reply.array()) {
            const QUrl site(value["url"_L1].toString());
            // The list can also hold sites that only have Confluence. Links to a site open in the
            // browser, so nothing but a secure address is accepted.
            if (value["scopes"_L1].toArray().contains(u"read:jira-work"_s) && site.isValid() &&
                (site.scheme() == u"https" || m_setup.api.scheme() == u"http"))
                m_sites.append({.siteId = value["id"_L1].toString(), .site = site});
        }
        if (m_sites.isEmpty()) {
            stop(SignInProblem::NoAccess);
        } else if (m_sites.size() == 1) {
            chooseSite(0);
        } else {
            m_callback->finish(SignInCallback::Page::SignedIn);
            m_callback = nullptr;
            QStringList names;
            for (const Account& found : std::as_const(m_sites))
                names.append(found.site.host());
            emit sitesFound(names);
        }
    });
}

void SignIn::chooseSite(int index)
{
    if (m_isOver || index < 0 || index >= m_sites.size())
        return;
    m_account = m_sites[index];
    fetchPerson();
}

void SignIn::fetchPerson()
{
    const QString path = u"/ex/jira/%1/rest/api/3/myself"_s.arg(
        QString::fromLatin1(QUrl::toPercentEncoding(m_account.siteId)));
    get(path, [this](int status, const QJsonDocument& reply) {
        m_account.personId = reply["accountId"_L1].toString();
        m_account.personName = reply["displayName"_L1].toString();
        if (status == 401 || status == 403 || status == 404) {
            stop(SignInProblem::NoAccess);
        } else if (status != 200 || m_account.personId.isEmpty()) {
            stop(SignInProblem::Failed);
        } else if (!std::exchange(m_isOver, true)) {
            if (m_callback)
                m_callback->finish(SignInCallback::Page::SignedIn);
            emit finished(m_account, m_tokens);
        }
    });
}

void SignIn::stop(SignInProblem problem)
{
    if (std::exchange(m_isOver, true))
        return;
    if (m_callback)
        m_callback->finish(problem == SignInProblem::Cancelled ? SignInCallback::Page::Cancelled
                                                               : SignInCallback::Page::Failed);
    emit failed(problem);
}
