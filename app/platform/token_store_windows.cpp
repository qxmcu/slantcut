#include "platform/token_store.h"

#include <QList>
#include <qt_windows.h>
#include <wincred.h>

using namespace Qt::StringLiterals;

namespace
{
// Windows limits the size of one entry, and two tokens can be longer. The secret is cut into
// parts, and a main entry says which parts belong together. Writing the main entry is what
// replaces the old secret, so a crash in the middle leaves the old one complete.
class CredentialManager : public TokenStore
{
public:
    explicit CredentialManager(const QString& name) : m_name(u"Slantcut/"_s + name) {}

    Reading read() override
    {
        // Another copy of the app can replace the parts between two reads.
        Reading found = readOnce();
        return found.status == Status::Missing ? readOnce() : found;
    }

    Status save(const QByteArray& secret) override
    {
        const Reading before = readEntry(m_name);
        if (before.status == Status::Refused)
            return before.status;
        const int set = before.secret.split(' ').value(0).toInt() + 1;
        const qsizetype count = (secret.size() + partSize - 1) / partSize;
        for (qsizetype i = 0; i < count; ++i) {
            const Status status =
                writeEntry(partName(set, i), secret.sliced(i * partSize).left(partSize));
            if (status != Status::Done)
                return status;
        }
        const Status status =
            writeEntry(m_name, QByteArray::number(set) + ' ' + QByteArray::number(count));
        if (status == Status::Done)
            removeParts(set);
        return status;
    }

    Status remove() override
    {
        // The main entry goes last, so that a failure can be noticed and tried again.
        if (!removeParts(0))
            return Status::Refused;
        if (CredDeleteW(wide(m_name), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND)
            return Status::Done;
        return failed();
    }

private:
    static constexpr qsizetype partSize = CRED_MAX_CREDENTIAL_BLOB_SIZE;

    static const wchar_t* wide(const QString& words)
    {
        return reinterpret_cast<const wchar_t*>(words.utf16());
    }

    static Status failed()
    {
        const DWORD error = GetLastError();
        if (error == ERROR_NOT_FOUND)
            return Status::Missing;
        qWarning("Credential Manager answered with error %lu", error);
        // There is no logon session that could hold credentials.
        return error == ERROR_NO_SUCH_LOGON_SESSION ? Status::NoStore : Status::Refused;
    }

    QString partName(int set, qsizetype part) const
    {
        return u"%1/%2/%3"_s.arg(m_name).arg(set).arg(part);
    }

    static Reading readEntry(const QString& name)
    {
        PCREDENTIALW entry = nullptr;
        if (!CredReadW(wide(name), CRED_TYPE_GENERIC, 0, &entry))
            return {failed()};
        const QByteArray secret(reinterpret_cast<const char*>(entry->CredentialBlob),
                                qsizetype(entry->CredentialBlobSize));
        CredFree(entry);
        return {Status::Done, secret};
    }

    static Status writeEntry(const QString& name, QByteArray secret)
    {
        QString target = name;
        QString user = u"Slantcut"_s;
        CREDENTIALW entry{};
        entry.Type = CRED_TYPE_GENERIC;
        entry.TargetName = reinterpret_cast<wchar_t*>(target.data());
        entry.UserName = reinterpret_cast<wchar_t*>(user.data());
        entry.CredentialBlob = reinterpret_cast<BYTE*>(secret.data());
        entry.CredentialBlobSize = DWORD(secret.size());
        // Stays on this computer instead of following the user to others.
        entry.Persist = CRED_PERSIST_LOCAL_MACHINE;
        return CredWriteW(&entry, 0) ? Status::Done : failed();
    }

    Reading readOnce() const
    {
        const Reading main = readEntry(m_name);
        if (main.status != Status::Done)
            return main;
        const QList<QByteArray> words = main.secret.split(' ');
        QByteArray secret;
        for (int i = 0; i < words.value(1).toInt(); ++i) {
            const Reading part = readEntry(partName(words.value(0).toInt(), i));
            if (part.status != Status::Done)
                return part;
            secret += part.secret;
        }
        return {Status::Done, secret};
    }

    // Removes all parts except those of one set. This includes parts left by a crash.
    bool removeParts(int kept) const
    {
        const QString filter = m_name + u"/*"_s;
        const QString start = u"%1/%2/"_s.arg(m_name).arg(kept);
        DWORD count = 0;
        PCREDENTIALW* entries = nullptr;
        if (!CredEnumerateW(wide(filter), 0, &count, &entries))
            return GetLastError() == ERROR_NOT_FOUND;
        bool isDone = true;
        for (DWORD i = 0; i < count; ++i) {
            if (!QString::fromWCharArray(entries[i]->TargetName).startsWith(start))
                isDone &= CredDeleteW(entries[i]->TargetName, CRED_TYPE_GENERIC, 0) != 0;
        }
        CredFree(entries);
        return isDone;
    }

    QString m_name;
};
} // namespace

std::unique_ptr<TokenStore> TokenStore::open(const QString& name)
{
    return std::make_unique<CredentialManager>(name);
}
