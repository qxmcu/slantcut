#include "platform/token_store.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

using namespace Qt::StringLiterals;

namespace
{
template <typename Type> class Owned
{
public:
    explicit Owned(Type value) : m_value(value) {}
    ~Owned()
    {
        if (m_value)
            CFRelease(m_value);
    }
    Q_DISABLE_COPY_MOVE(Owned)
    Type get() const
    {
        return m_value;
    }

private:
    Type m_value;
};

using Dictionary = Owned<CFMutableDictionaryRef>;

CFMutableDictionaryRef newDictionary()
{
    return CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                     &kCFTypeDictionaryValueCallBacks);
}

TokenStore::Status statusFrom(OSStatus result)
{
    switch (result) {
    case errSecSuccess:
        return TokenStore::Status::Done;
    case errSecItemNotFound:
        return TokenStore::Status::Missing;
    default:
        qWarning("The Keychain answered with error %d", int(result));
        return TokenStore::Status::Refused;
    }
}

// The newer data protection keychain needs a signed app, so this uses the login keychain.
class Keychain : public TokenStore
{
public:
    explicit Keychain(const QString& name) : m_name(name.toCFString()) {}

    Reading read() override
    {
        const Dictionary query(newQuery());
        CFDictionarySetValue(query.get(), kSecReturnData, kCFBooleanTrue);
        CFTypeRef found = nullptr;
        const Status status = statusFrom(SecItemCopyMatching(query.get(), &found));
        const Owned<CFTypeRef> data(found);
        if (status != Status::Done)
            return {status};
        return {status, QByteArray::fromCFData(static_cast<CFDataRef>(data.get()))};
    }

    Status save(const QByteArray& secret) override
    {
        const Owned<CFDataRef> data(secret.toCFData());
        const Dictionary query(newQuery());
        const Dictionary change(newDictionary());
        CFDictionarySetValue(change.get(), kSecValueData, data.get());
        const OSStatus updated = SecItemUpdate(query.get(), change.get());
        if (updated != errSecItemNotFound)
            return statusFrom(updated);
        CFDictionarySetValue(query.get(), kSecValueData, data.get());
        CFDictionarySetValue(query.get(), kSecAttrLabel, CFSTR("Slantcut"));
        return statusFrom(SecItemAdd(query.get(), nullptr));
    }

    Status remove() override
    {
        const Dictionary query(newQuery());
        const Status status = statusFrom(SecItemDelete(query.get()));
        return status == Status::Missing ? Status::Done : status;
    }

private:
    CFMutableDictionaryRef newQuery() const
    {
        const CFMutableDictionaryRef query = newDictionary();
        CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
        CFDictionarySetValue(query, kSecAttrService, CFSTR("Slantcut"));
        CFDictionarySetValue(query, kSecAttrAccount, m_name.get());
        return query;
    }

    Owned<CFStringRef> m_name;
};
} // namespace

std::unique_ptr<TokenStore> TokenStore::open(const QString& name)
{
    return std::make_unique<Keychain>(name);
}
