#pragma once

#include <QRandomGenerator>
#include <QTcpServer>

// A port that nothing uses, or 0. It is lower than the ports that Windows, macOS and Linux give to
// other programs on their own, so none of them can get it before the test does.
inline quint16 freePort()
{
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto port = quint16(QRandomGenerator::global()->bounded(20000, 32000));
        QTcpServer server;
        if (server.listen(QHostAddress::LocalHost, port))
            return port;
    }
    return 0;
}
