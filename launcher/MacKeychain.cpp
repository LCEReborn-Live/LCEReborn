#include "MacKeychain.hpp"

#include <Security/Security.h>

bool MacKeychain(const QString& operation, const QString& key, QByteArray& token)
{
    const QByteArray account = key.toUtf8();
    CFStringRef accountName = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(account.constData()), account.size(), kCFStringEncodingUTF8, false);
    if (!accountName) return false;
    CFMutableDictionaryRef query = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!query) { CFRelease(accountName); return false; }
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, CFSTR("xyz.lcereborn.live"));
    CFDictionarySetValue(query, kSecAttrAccount, accountName);
    OSStatus status = errSecParam;
    if (operation == "lookup")
    {
        CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
        CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
        CFTypeRef result = nullptr;
        status = SecItemCopyMatching(query, &result);
        if (status == errSecSuccess && result && CFGetTypeID(result) == CFDataGetTypeID())
        {
            const auto data = static_cast<CFDataRef>(result);
            token = QByteArray(reinterpret_cast<const char*>(CFDataGetBytePtr(data)), CFDataGetLength(data));
        }
        else if (status == errSecSuccess) status = errSecDecode;
        if (result) CFRelease(result);
    }
    else if (operation == "store")
    {
        CFDataRef data = CFDataCreate(kCFAllocatorDefault,
            reinterpret_cast<const UInt8*>(token.constData()), token.size());
        if (!data) { CFRelease(query); CFRelease(accountName); return false; }
        const void* keys[] = {kSecValueData};
        const void* values[] = {data};
        CFDictionaryRef attributes = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
            &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (!attributes) { CFRelease(data); CFRelease(query); CFRelease(accountName); return false; }
        status = SecItemUpdate(query, attributes);
        if (status == errSecItemNotFound)
        {
            CFDictionarySetValue(query, kSecValueData, data);
            CFDictionarySetValue(query, kSecAttrLabel, CFSTR("LCEReborn Live"));
            status = SecItemAdd(query, nullptr);
        }
        CFRelease(attributes);
        CFRelease(data);
    }
    else if (operation == "clear")
    {
        status = SecItemDelete(query);
        if (status == errSecItemNotFound) status = errSecSuccess;
    }
    CFRelease(query);
    CFRelease(accountName);
    return status == errSecSuccess;
}
