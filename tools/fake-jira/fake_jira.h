#pragma once

#include <QHash>
#include <QJsonObject>
#include <QTcpServer>

// A local server that answers like the parts of Jira Cloud the app uses, including its errors.
class FakeJira : public QTcpServer
{
    Q_OBJECT

public:
    struct Request {
        QByteArray method;
        QByteArray path;
        QHash<QByteArray, QByteArray> headers;
        QJsonObject body;
    };
    struct Failure {
        int status = 0;
        QByteArray body = {};
        QByteArray retryAfter = {};
        bool dropConnection = false;
        // Applies the change but never answers, like a reply lost on the way back.
        bool neverAnswer = false;
        // How many requests still work before this one.
        int after = 0;
    };

    explicit FakeJira(QObject* parent = nullptr);

    QUrl address() const;
    void setComment(const QString& ticket, const QJsonObject& comment);
    QJsonObject comment(const QString& ticket, const QString& id) const;
    // "sample" holds "issues", "names", "schema" and "spaces" in the form Jira sends them. It can
    // also hold "boards", "columns", "sprints" and "filters" to replace the usual ones.
    void setTickets(const QJsonObject& sample);
    // The next request with this method fails in the given way.
    void failNext(const QByteArray& method, const Failure& failure);
    const QList<Request>& requests() const
    {
        return m_requests;
    }

protected:
    // Handles a request before the usual answers. It can also change the request and return false.
    virtual bool answerFirst(QTcpSocket*, Request&)
    {
        return false;
    }
    static void send(QTcpSocket* socket, int status, const QByteArray& body,
                     const QByteArray& headers = {});

private:
    void read(QTcpSocket* socket);
    void answer(QTcpSocket* socket, const Request& request);
    // Empty when the path is not one of these requests.
    QJsonDocument ticketAnswer(const Request& request) const;
    QJsonDocument boardAnswer(const QByteArray& path) const;
    QJsonArray part(QLatin1StringView name, const QByteArray& usual) const;

    QHash<QByteArray, QJsonObject> m_comments;
    QJsonObject m_sample;
    QHash<QByteArray, Failure> m_failures;
    QHash<QTcpSocket*, QByteArray> m_buffers;
    QList<Request> m_requests;
    int m_changes = 0;
};
