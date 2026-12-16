#include "platform/pc/PcDiscord.hpp"

#include <cerrno>
#include <array>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <memory>
#include <thread>
#include <vector>

#include "platform/pc/Log.hpp"
#include "platform/pc/PcAvatar.hpp"
#include "platform/pc/PcPlayerProfiles.hpp"
#include "game/core/BufferedImage.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace
{
const Logger sLog("Discord");
const unsigned int kOpHandshake = 0;
const unsigned int kOpFrame = 1;
const size_t kMaxDetailsLength = 127;
const int kRetrySeconds = 15;

struct DiscordState
{
    std::mutex mutex;
    std::condition_variable changed;
    std::string applicationId;
    std::string details;
    std::string headUrl;
    unsigned int revision = 0;
    long long startTime = 0;
};

DiscordState* sState = NULL;

class Pipe
{
public:
    ~Pipe() { Close(); }

    bool Open()
    {
        for (int index = 0; index < 10; ++index)
        {
#if defined(_WIN32)
            const std::string name = "\\\\?\\pipe\\discord-ipc-" + std::to_string(index);
            mHandle = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            if (mHandle != INVALID_HANDLE_VALUE)
                return true;
#else
            static const char* const kVariables[] = {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"};
            std::vector<std::string> folders;
            for (const char* variable : kVariables)
            {
                const char* value = std::getenv(variable);
                if (value != NULL && value[0] != '\0')
                    folders.push_back(value);
            }
            folders.push_back("/tmp");
            for (const std::string& folder : folders)
            {
                const std::string path = folder + "/discord-ipc-" + std::to_string(index);
                sockaddr_un address;
                std::memset(&address, 0, sizeof(address));
                if (path.size() >= sizeof(address.sun_path))
                    continue;
                address.sun_family = AF_UNIX;
                std::memcpy(address.sun_path, path.c_str(), path.size());
                mSocket = socket(AF_UNIX, SOCK_STREAM, 0);
                if (mSocket < 0)
                    return false;
#ifdef SO_NOSIGPIPE
                const int noSigPipe = 1;
                if (setsockopt(mSocket, SOL_SOCKET, SO_NOSIGPIPE, &noSigPipe, sizeof(noSigPipe)) != 0)
                {
                    close(mSocket);
                    mSocket = -1;
                    continue;
                }
#endif
                if (connect(mSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0)
                    return true;
                close(mSocket);
                mSocket = -1;
            }
#endif
        }
        return false;
    }

    void Close()
    {
#if defined(_WIN32)
        if (mHandle != INVALID_HANDLE_VALUE)
            CloseHandle(mHandle);
        mHandle = INVALID_HANDLE_VALUE;
#else
        if (mSocket >= 0)
            close(mSocket);
        mSocket = -1;
#endif
    }

    bool Send(unsigned int opcode, const std::string& json)
    {
        std::vector<unsigned char> message(8 + json.size());
        const uint32_t header[2] = {opcode, static_cast<uint32_t>(json.size())};
        for (int word = 0; word < 2; ++word)
            for (int byte = 0; byte < 4; ++byte)
                message[word * 4 + byte] = static_cast<unsigned char>(header[word] >> (byte * 8));
        std::memcpy(message.data() + 8, json.data(), json.size());
#if defined(_WIN32)
        DWORD written = 0;
        return WriteFile(mHandle, message.data(), static_cast<DWORD>(message.size()), &written, NULL)
               && written == message.size();
#else
        size_t sent = 0;
        while (sent < message.size())
        {
#ifdef MSG_NOSIGNAL
            const int flags = MSG_NOSIGNAL;
#else
            const int flags = 0;
#endif
            const ssize_t result = send(mSocket, message.data() + sent, message.size() - sent, flags);
            if (result <= 0)
                return false;
            sent += static_cast<size_t>(result);
        }
        return true;
#endif
    }

    bool Drain()
    {
        unsigned char buffer[4096];
#if defined(_WIN32)
        DWORD available = 0;
        while (PeekNamedPipe(mHandle, NULL, 0, NULL, &available, NULL))
        {
            if (available == 0)
                return true;
            DWORD read = 0;
            if (!ReadFile(mHandle, buffer, available < sizeof(buffer) ? available : sizeof(buffer), &read, NULL)
                || read == 0)
                return false;
        }
        return false;
#else
        for (;;)
        {
            const ssize_t result = recv(mSocket, buffer, sizeof(buffer), MSG_DONTWAIT);
            if (result > 0)
                continue;
            if (result == 0)
                return false;
            return errno == EAGAIN || errno == EWOULDBLOCK;
        }
#endif
    }

private:
#if defined(_WIN32)
    HANDLE mHandle = INVALID_HANDLE_VALUE;
#else
    int mSocket = -1;
#endif
};

std::string Utf8(const std::wstring& text)
{
    std::string result;
    for (size_t index = 0; index < text.size(); ++index)
    {
        uint32_t codepoint = static_cast<uint32_t>(text[index]);
        if (codepoint >= 0xd800 && codepoint < 0xdc00 && index + 1 < text.size())
        {
            const uint32_t low = static_cast<uint32_t>(text[index + 1]);
            if (low >= 0xdc00 && low < 0xe000)
            {
                codepoint = 0x10000 + ((codepoint - 0xd800) << 10) + (low - 0xdc00);
                ++index;
            }
        }
        if (codepoint < 0x80)
            result += static_cast<char>(codepoint);
        else if (codepoint < 0x800)
        {
            result += static_cast<char>(0xc0 | (codepoint >> 6));
            result += static_cast<char>(0x80 | (codepoint & 0x3f));
        }
        else if (codepoint < 0x10000)
        {
            result += static_cast<char>(0xe0 | (codepoint >> 12));
            result += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
            result += static_cast<char>(0x80 | (codepoint & 0x3f));
        }
        else
        {
            result += static_cast<char>(0xf0 | (codepoint >> 18));
            result += static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f));
            result += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
            result += static_cast<char>(0x80 | (codepoint & 0x3f));
        }
    }
    return result;
}

std::string JsonString(const std::string& text)
{
    std::string result = "\"";
    for (unsigned char character : text)
    {
        if (character == '"' || character == '\\')
        {
            result += '\\';
            result += static_cast<char>(character);
        }
        else if (character < 0x20)
        {
            char escaped[8];
            std::snprintf(escaped, sizeof(escaped), "\\u%04x", character);
            result += escaped;
        }
        else
            result += static_cast<char>(character);
    }
    return result + "\"";
}

int ProcessId()
{
#if defined(_WIN32)
    return static_cast<int>(GetCurrentProcessId());
#else
    return static_cast<int>(getpid());
#endif
}

std::string ActivityJson(const std::string& details, const std::string& headUrl, long long startTime, unsigned int nonce)
{
    const std::string image = headUrl.empty()
        ? "https://raw.githubusercontent.com/LCEReborn-Live/LCEReborn/main/resources/pc/icon.png" : headUrl;
    std::string activity = "{\"timestamps\":{\"start\":" + std::to_string(startTime) + "}";
    if (!details.empty())
        activity += ",\"details\":" + JsonString(details);
    activity += ",\"assets\":{\"large_image\":" + JsonString(image) + "}";
    activity += R"(,"buttons":[{"label":"lcereborn.xyz","url":"https://lcereborn.xyz"}]})";
    return "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(ProcessId()) + ",\"activity\":" + activity
           + "},\"nonce\":\"" + std::to_string(nonce) + "\"}";
}

void Run(DiscordState* state)
{
    Pipe pipe;
    bool connected = false;
    bool announced = false;
    unsigned int sentRevision = 0;
    unsigned int nonce = 0;
    bool first = true;
    for (;;)
    {
        std::string details;
        std::string headUrl;
        unsigned int revision;
        {
            std::unique_lock<std::mutex> lock(state->mutex);
            if (!first)
                state->changed.wait_for(lock, std::chrono::seconds(connected ? 2 : kRetrySeconds),
                                        [&] { return connected && state->revision != sentRevision; });
            first = false;
            details = state->details;
            headUrl = state->headUrl;
            revision = state->revision;
        }

        if (!connected)
        {
            if (!pipe.Open())
                continue;
            if (!pipe.Send(kOpHandshake, "{\"v\":1,\"client_id\":" + JsonString(state->applicationId) + "}"))
            {
                pipe.Close();
                continue;
            }
            connected = true;
            sentRevision = revision - 1;
            if (!announced)
                LOG_INFO(sLog, "Connected to Discord");
            announced = true;
        }

        if (!pipe.Drain())
        {
            pipe.Close();
            connected = false;
            continue;
        }
        if (revision != sentRevision)
        {
            if (!pipe.Send(kOpFrame, ActivityJson(details, headUrl, state->startTime, ++nonce)))
            {
                pipe.Close();
                connected = false;
                continue;
            }
            sentRevision = revision;
        }
    }
}
}

void PcDiscordStart(const std::string& applicationId)
{
    if (sState != NULL || applicationId.empty())
        return;
    sState = new DiscordState;
    sState->applicationId = applicationId;
    sState->startTime = static_cast<long long>(std::time(NULL));
    std::thread(Run, sState).detach();
}

void PcDiscordSetPresence(const std::wstring& details)
{
    if (sState == NULL)
        return;
    std::string text = Utf8(details);
    if (text.size() > kMaxDetailsLength)
    {
        size_t length = kMaxDetailsLength;
        while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xc0) == 0x80)
            --length;
        text.resize(length);
    }
    std::lock_guard<std::mutex> lock(sState->mutex);
    if (text == sState->details)
        return;
    sState->details = text;
    ++sState->revision;
    sState->changed.notify_one();
}

static std::string PlayerHeadUrl(int player)
{
    const auto* profile = PcAssignedProfile(player);
    const char* directory = std::getenv("LCE_LIVE_DIR");
    if (profile && profile->live && directory && !profile->accountId.empty() &&
        profile->accountId.find_first_not_of("0123456789") == std::string::npos)
    {
        const auto skin = std::filesystem::u8path(directory) / "accounts" / profile->uuid / "skin.png";
        std::error_code error;
        const auto modified = std::filesystem::last_write_time(skin, error);
        if (!error)
            return "https://api.lcereborn.xyz/v1/users/" + profile->accountId + "/head?v=" +
                   std::to_string(static_cast<long long>(modified.time_since_epoch().count()));
    }
    static const char colors[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::array<uint32_t, 192> pixels;
    size_t offset = 0;
    for (HeadView angle : {HeadView::Front, HeadView::Right, HeadView::Top})
    {
        std::unique_ptr<BufferedImage> face(PcRenderAvatarHead(player, 8, angle));
        if (!face || !face->getData()) return {};
        std::copy_n(face->getData(), 64, pixels.begin() + offset);
        offset += 64;
    }

    // Leave room for Discord's image proxy prefix. Each texel uses one palette nibble.
    std::array<unsigned char, 192> indices = {};
    std::array<int, 192> error;
    error.fill(256 * 256 * 3);
    std::string url = "https://api.lcereborn.xyz/v1/discord/head/";
    for (int index = 1; index < 16; ++index)
    {
        const size_t next = std::max_element(error.begin(), error.end()) - error.begin();
        const uint32_t color = pixels[next];
        const int red = (color >> 16) & 255, green = (color >> 8) & 255, blue = color & 255;
        url += colors[red >> 2];
        url += colors[green >> 2];
        url += colors[blue >> 2];
        for (size_t i = 0; i < pixels.size(); ++i)
        {
            const uint32_t pixel = pixels[i];
            if ((pixel >> 24) < 128) { error[i] = 0; continue; }
            const int dr = int((pixel >> 16) & 255) - red;
            const int dg = int((pixel >> 8) & 255) - green;
            const int db = int(pixel & 255) - blue;
            const int distance = dr * dr + dg * dg + db * db;
            if (distance < error[i]) { error[i] = distance; indices[i] = index; }
        }
    }
    unsigned bits = 0;
    int count = 0;
    for (unsigned index : indices)
    {
        bits = (bits << 4) | index;
        count += 4;
        if (count < 6) continue;
        count -= 6;
        url += colors[(bits >> count) & 63];
    }
    return url;
}

void PcDiscordUpdateHead(int player)
{
    if (!sState || player != 0) return;
    const std::string url = PlayerHeadUrl(player);
    std::lock_guard<std::mutex> lock(sState->mutex);
    if (url == sState->headUrl) return;
    sState->headUrl = url;
    ++sState->revision;
    sState->changed.notify_one();
}
