#include "api/auth_server.h"

#include "api/jira_error.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>

using namespace Qt::StringLiterals;

QUrl AuthServer::address()
{
    return QUrl(u"https://slantcut-auth.invalid"_s);
}

AuthServer::AuthServer(const QUrl& address, QNetworkAccessManager* network, QObject* parent)
    : QObject(parent), m_address(address), m_network(network)
{
}

void AuthServer::swapCode(const QByteArray& code, const QByteArray& verifier, Done done)
{
    ask(u"/token"_s,
        {{u"code"_s, QString::fromLatin1(code)}, {u"verifier"_s, QString::fromLatin1(verifier)}},
        std::move(done));
}

void AuthServer::refresh(const QByteArray& token, Done done)
{
    ask(u"/refresh"_s, {{u"refresh_token"_s, QString::fromLatin1(token)}}, std::move(done));
}

void AuthServer::ask(const QString& path, const QJsonObject& body, Done done)
{
    QUrl address = m_address;
    address.setPath(path);
    QNetworkRequest request(address);
    request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    // Cloudflare refuses programs that do not say what they are.
    request.setHeader(QNetworkRequest::UserAgentHeader, JiraError::userAgent());
    request.setTransferTimeout(m_timeout);
    // Following a redirect could send the tokens to another server.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply* reply =
        m_network->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    const auto clock = JiraError::watchClock(reply);
    connect(reply, &QNetworkReply::finished, this, [reply, clock, done = std::move(done)] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject json = QJsonDocument::fromJson(reply->readAll()).object();
        const QString error = json["error"_L1].toString();
        if (*clock) {
            done({Result::WrongClock});
        } else if (reply->error() == QNetworkReply::OperationCanceledError ||
                   reply->error() == QNetworkReply::TimeoutError ||
                   reply->error() == QNetworkReply::RemoteHostClosedError) {
            done({Result::NoAnswer});
        } else if (status == 0) {
            done({Result::Offline});
        } else if (status == 200) {
            const Tokens tokens{json["access_token"_L1].toString().toLatin1(),
                                json["refresh_token"_L1].toString().toLatin1(),
                                std::chrono::seconds(json["expires_in"_L1].toInt())};
            const bool isWhole = !tokens.access.isEmpty() && !tokens.refresh.isEmpty();
            // Half of a reply can still have changed the tokens.
            done(isWhole ? Reply{Result::Done, tokens} : Reply{Result::NoAnswer});
        } else if (status == 401 && error == u"sign_in_again") {
            // Only these exact words count. A page of a proxy or of Cloudflare must not sign
            // anyone out.
            done({Result::SignInAgain});
        } else if (status == 429 && error == u"too_many_requests") {
            done({Result::Limited});
        } else {
            done({Result::Down});
        }
    });
}
