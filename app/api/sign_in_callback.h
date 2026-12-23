#pragma once

#include <QObject>
#include <QPointer>

class QTcpServer;
class QTcpSocket;

// What the browser shows when Atlassian sends the user back.
struct BrowserPages {
    QByteArray signedIn = {};
    QByteArray cancelled = {};
    QByteArray failed = {};
};

// Waits on this computer for the browser to come back from Atlassian. Other computers cannot
// reach it, and it accepts one answer with the right "state".
class SignInCallback : public QObject
{
    Q_OBJECT

public:
    enum class Page { SignedIn, Cancelled, Failed };

    SignInCallback(const QByteArray& state, const BrowserPages& pages, QObject* parent);

    // False when another program uses the port.
    bool listen(quint16 port);
    // Answers the browser that is still waiting, then stops listening.
    void finish(Page page);

signals:
    void codeArrived(const QByteArray& code);
    // Atlassian sent the user back without a code.
    void refused(const QString& error, const QString& description);

private:
    void accept(QTcpServer* server);
    void read(QTcpSocket* socket);
    void send(QTcpSocket* socket, const QByteArray& status, const QByteArray& headers,
              const QByteArray& body = {});

    QByteArray m_state;
    BrowserPages m_pages;
    QList<QTcpServer*> m_servers;
    QPointer<QTcpSocket> m_browser;
    bool m_hasAnswer = false;
};
