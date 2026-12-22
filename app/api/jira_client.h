#pragma once

#include "api/jira_error.h"

#include <QJsonObject>
#include <QObject>
#include <QThread>
#include <QUrl>
#include <chrono>
#include <functional>

class QNetworkAccessManager;

struct Comment {
    QString id;
    QString author;
    QString updated;
    QJsonObject body;
};

struct CommentReply {
    JiraError error;
    Comment comment;
};

struct SaveCommentReply {
    enum class Result {
        Saved,
        // Someone changed the comment first. Nothing was sent, and "comment" is their version.
        ChangedInJira,
        Failed,
    };
    Result result = Result::Failed;
    JiraError error;
    Comment comment;
};

// Talks to one Jira site. Network work and JSON parsing happen on the client's own thread.
// Each reply is delivered on the thread of its receiver, or dropped if the receiver is gone.
class JiraClient : public QObject
{
    Q_OBJECT

public:
    JiraClient(const QUrl& site, const QByteArray& authorization, QObject* parent = nullptr);
    ~JiraClient() override;

    void setTimeout(std::chrono::milliseconds timeout);

    void fetchComment(const QString& ticket, const QString& id, QObject* receiver,
                      std::function<void(const CommentReply&)> done);
    // "base" is the version the user started from.
    void saveComment(const QString& ticket, const Comment& base, const QJsonObject& body,
                     QObject* receiver, std::function<void(const SaveCommentReply&)> done);

private:
    struct Reply {
        JiraError error;
        QJsonObject json;
    };
    using Handler = std::function<void(const Reply&)>;

    // These run on the network thread.
    void send(const QByteArray& method, const QString& path, const QJsonObject& body,
              Handler handler);
    void write(const QString& path, const QJsonObject& body,
               std::function<void(const SaveCommentReply&)> done);

    QUrl m_site;
    QByteArray m_authorization;
    std::chrono::milliseconds m_timeout{20000};
    QThread m_thread;
    QObject* m_worker;
    QNetworkAccessManager* m_network = nullptr;
};
