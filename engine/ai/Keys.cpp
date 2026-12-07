#include "ai/Keys.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <wincred.h>
 #pragma comment (lib, "Advapi32.lib")
#elif JUCE_MAC
 #include <Security/Security.h>
#endif

#include <map>
#include <mutex>

namespace label::ai::keys
{

namespace
{
    const juce::String service = "Label AI";
}

#if JUCE_WINDOWS

namespace
{
    juce::String targetFor (const juce::String& provider)    { return service + "/" + provider; }
}

bool persistent()    { return true; }

juce::String store (const juce::String& provider, const juce::String& key)
{
    const auto target = targetFor (provider);
    const auto secret = key.toStdString(); // UTF-8 bytes

    CREDENTIALW credential {};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR> (target.toWideCharPointer());
    credential.CredentialBlobSize = (DWORD) secret.size();
    credential.CredentialBlob = reinterpret_cast<LPBYTE> (const_cast<char*> (secret.data()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.UserName = const_cast<LPWSTR> (L"Label");

    if (! CredWriteW (&credential, 0))
        return "Windows didn't store the key (error " + juce::String ((int) GetLastError()) + ").";

    return {};
}

juce::String read (const juce::String& provider)
{
    const auto target = targetFor (provider);
    PCREDENTIALW credential = nullptr;

    if (! CredReadW (target.toWideCharPointer(), CRED_TYPE_GENERIC, 0, &credential))
        return {};

    const auto key = juce::String::fromUTF8 (reinterpret_cast<const char*> (credential->CredentialBlob), (int) credential->CredentialBlobSize);
    CredFree (credential);
    return key;
}

void forget (const juce::String& provider)
{
    CredDeleteW (targetFor (provider).toWideCharPointer(), CRED_TYPE_GENERIC, 0);
}

#elif JUCE_MAC

namespace
{
    struct Cf
    {
        explicit Cf (CFTypeRef r) : ref (r) {}
        ~Cf()    { if (ref != nullptr) CFRelease (ref); }
        Cf (const Cf&) = delete;
        Cf& operator= (const Cf&) = delete;
        CFTypeRef ref;
    };

    CFStringRef cfString (const juce::String& s)    { return s.toCFString(); }

    /** The query that names this provider's item in the login Keychain. */
    CFMutableDictionaryRef queryFor (const juce::String& provider)
    {
        auto* query = CFDictionaryCreateMutable (nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        Cf serviceName (cfString (service)), account (cfString (provider));
        CFDictionarySetValue (query, kSecClass, kSecClassGenericPassword);
        CFDictionarySetValue (query, kSecAttrService, serviceName.ref);
        CFDictionarySetValue (query, kSecAttrAccount, account.ref);
        return query;
    }
}

bool persistent()    { return true; }

juce::String store (const juce::String& provider, const juce::String& key)
{
    forget (provider);

    Cf query (queryFor (provider));
    const auto secret = key.toStdString();
    Cf data (CFDataCreate (nullptr, reinterpret_cast<const UInt8*> (secret.data()), (CFIndex) secret.size()));
    CFDictionarySetValue ((CFMutableDictionaryRef) query.ref, kSecValueData, data.ref);

    if (const auto status = SecItemAdd ((CFDictionaryRef) query.ref, nullptr); status != errSecSuccess)
        return "The Keychain didn't store the key (error " + juce::String ((int) status) + ").";

    return {};
}

juce::String read (const juce::String& provider)
{
    Cf query (queryFor (provider));
    CFDictionarySetValue ((CFMutableDictionaryRef) query.ref, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue ((CFMutableDictionaryRef) query.ref, kSecMatchLimit, kSecMatchLimitOne);

    CFTypeRef result = nullptr;
    if (SecItemCopyMatching ((CFDictionaryRef) query.ref, &result) != errSecSuccess || result == nullptr)
        return {};

    Cf data (result);
    return juce::String::fromUTF8 (reinterpret_cast<const char*> (CFDataGetBytePtr ((CFDataRef) data.ref)), (int) CFDataGetLength ((CFDataRef) data.ref));
}

void forget (const juce::String& provider)
{
    Cf query (queryFor (provider));
    SecItemDelete ((CFDictionaryRef) query.ref);
}

#else

// Linux for now: in memory only, until Label closes (persistent() is false and the settings say so).
namespace
{
    std::mutex lock;
    std::map<juce::String, juce::String>& memory()
    {
        static std::map<juce::String, juce::String> keys;
        return keys;
    }
}

bool persistent()    { return false; }

juce::String store (const juce::String& provider, const juce::String& key)
{
    const std::scoped_lock sl (lock);
    memory()[provider] = key;
    return {};
}

juce::String read (const juce::String& provider)
{
    const std::scoped_lock sl (lock);
    const auto found = memory().find (provider);
    return found != memory().end() ? found->second : juce::String();
}

void forget (const juce::String& provider)
{
    const std::scoped_lock sl (lock);
    memory().erase (provider);
}

#endif

} // namespace label::ai::keys
