#include "api/jira_client.h"

#include "core/adf_document.h"

#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>

using namespace Qt::StringLiterals;

namespace
{
QString commentPath(const QString& ticket, const QString& id)
{
    return u"/rest/api/3/issue/%1/comment/%2"_s.arg(
        QString::fromLatin1(QUrl::toPercentEncoding(ticket)),
        QString::fromLatin1(QUrl::toPercentEncoding(id)));
}

Comment readComment(const QJsonObject& json)
{
    return {json["id"_L1].toString(), json["author"_L1].toObject()["displayName"_L1].toString(),
            json["updated"_L1].toString(), json["body"_L1].toObject()};
}

// Delivers a reply on the receiver's thread, unless the receiver has been deleted.
template <typename Value>
std::function<void(const Value&)> deliver(QObject* receiver, std::function<void(const Value&)> done)
{
    return [target = QPointer<QObject>(receiver), done = std::move(done)](const Value& value) {
        if (target)
            QMetaObject::invokeMethod(target, [done, value] { done(value); }, Qt::QueuedConnection);
    };
}
} // namespace

JiraClient::JiraClient(const QUrl& site, const QByteArray& authorization, QObject* parent)
    : QObject(parent), m_site(site), m_authorization(authorization), m_worker(new QObject)
{
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.setObjectName(u"Jira network"_s);
    m_thread.start();
}

JiraClient::~JiraClient()
{
    m_thread.quit();
    m_thread.wait();
}

void JiraClient::setTimeout(std::chrono::milliseconds timeout)
{
    QMetaObject::invokeMethod(m_worker, [this, timeout] { m_timeout = timeout; });
}

void JiraClient::send(const QByteArray& method, const QString& path, const QJsonObject& body,
                      Handler handler)
{
    if (!m_network)
        m_network = new QNetworkAccessManager(m_worker);

    QUrl address = m_site;
    address.setPath(path, QUrl::TolerantMode);
    QNetworkRequest request(address);
    request.setRawHeader("Authorization", m_authorization);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    request.setTransferTimeout(m_timeout);
    // Following a redirect could send the login to another server.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);

    const QByteArray data =
        body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = m_network->sendCustomRequest(request, method, data);
    connect(reply, &QNetworkReply::finished, m_worker, [reply, handler = std::move(handler)] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray content = reply->readAll();
        if (reply->error() == QNetworkReply::OperationCanceledError ||
            reply->error() == QNetworkReply::TimeoutError) {
            handler({JiraError::timeout(), {}});
        } else if (status == 0 || (status < 300 && reply->error() != QNetworkReply::NoError)) {
            handler({JiraError::offline(), {}});
        } else if (status >= 300) {
            handler(
                {JiraError::fromStatus(status, content, reply->rawHeader("Retry-After").toInt()),
                 {}});
        } else {
            const QJsonObject json = QJsonDocument::fromJson(content).object();
            if (json.isEmpty())
                handler({JiraError::badReply(), {}});
            else
                handler({{}, json});
        }
    });
}

void JiraClient::fetchComment(const QString& ticket, const QString& id, QObject* receiver,
                              std::function<void(const CommentReply&)> done)
{
    const QString path = commentPath(ticket, id);
    QMetaObject::invokeMethod(m_worker, [this, path, done = deliver(receiver, std::move(done))] {
        send("GET", path, {},
             [done](const Reply& reply) { done({reply.error, readComment(reply.json)}); });
    });
}

void JiraClient::saveComment(const QString& ticket, const Comment& base, const QJsonObject& body,
                             QObject* receiver, std::function<void(const SaveCommentReply&)> done)
{
    using Result = SaveCommentReply::Result;
    const QString path = commentPath(ticket, base.id);
    QMetaObject::invokeMethod(m_worker, [this, path, base, body,
                                         done = deliver(receiver, std::move(done))] {
        // Jira has no version check of its own for comments, so look just before writing.
        send("GET", path, {}, [this, path, base, body, done](const Reply& now) {
            if (now.error) {
                done({Result::Failed, now.error, {}});
                return;
            }
            const Comment theirs = readComment(now.json);
            if (!adf::sameContent(theirs.body, base.body)) {
                done({Result::ChangedInJira, {}, theirs});
                return;
            }
            QJsonObject update{{u"body"_s, body}};
            // Send the same audience back, so a limited comment stays limited. Jira returns both
            // "value" and "identifier" but accepts only one of them.
            if (QJsonObject audience = now.json["visibility"_L1].toObject(); !audience.isEmpty()) {
                if (audience.contains("identifier"_L1))
                    audience.remove("value"_L1);
                update["visibility"_L1] = audience;
            }
            write(path, update, done);
        });
    });
}

void JiraClient::write(const QString& path, const QJsonObject& body,
                       std::function<void(const SaveCommentReply&)> done)
{
    using Result = SaveCommentReply::Result;
    send("PUT", path, body, [this, path, body, done](const Reply& reply) {
        if (!reply.error) {
            done({Result::Saved, {}, readComment(reply.json)});
            return;
        }
        if (reply.error.kind != JiraError::Kind::Timeout &&
            reply.error.kind != JiraError::Kind::Offline) {
            done({Result::Failed, reply.error, {}});
            return;
        }
        // The change may have reached Jira before the connection failed.
        send("GET", path, {}, [body, done, error = reply.error](const Reply& now) {
            const Comment saved = readComment(now.json);
            if (!now.error && adf::sameContent(saved.body, body["body"_L1].toObject()))
                done({Result::Saved, {}, saved});
            else
                done({Result::Failed, error, {}});
        });
    });
}
