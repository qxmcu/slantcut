#pragma once

#include <QByteArray>
#include <QString>
#include <memory>

// Keeps one secret in the system's own store for passwords: the Keychain, Windows Credential
// Manager or the Linux Secret Service. The system can ask the user something first, so a call can
// take long. Never call it from the UI thread.
class TokenStore
{
public:
    enum class Status {
        Done,
        // The store works and holds nothing under this name.
        Missing,
        // The store exists but did not allow it, for example because it is locked.
        Refused,
        // This computer has no such store.
        NoStore,
    };
    struct Reading {
        Status status = Status::Missing;
        QByteArray secret = {};
    };

    virtual ~TokenStore() = default;
    virtual Reading read() = 0;
    // Replaces what was saved before. When it fails, the old secret is still there.
    virtual Status save(const QByteArray& secret) = 0;
    // Done as well when there was nothing to remove.
    virtual Status remove() = 0;

    static std::unique_ptr<TokenStore> open(const QString& name);
};
