#include "platform/wiiu/CStorage.hpp"
#include <coreinit/memdefaultheap.h>
#include "game/client/render/Renderer.hpp"
#include "game/core/CConsoleMinecraftApp.hpp"
#include "game/world/generation/PlayerUID.hpp"
#include "platform/BuiltInPacks.hpp"
#include "platform/wiiu/CProfile.hpp"
#include "platform/wiiu/CInput.hpp"
#include "platform/wiiu/WiiU_Runtime.hpp"
#include "platform/wiiu/C4JThreadImpl.hpp"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <nn/act/client_cpp.h>

extern CProfile* gProfileInstance;

extern "C"
{
void OSFastMutex_Init(OSFastMutex*, const char*);
void OSFastMutex_Lock(OSFastMutex*);
void OSFastMutex_Unlock(OSFastMutex*);
int strcasecmp(const char*, const char*);
void* memalign(unsigned int, unsigned int);

extern "C" int SAVEGetStatEvidence(FSClient*, FSCmdBlock*, unsigned char, const char*, FSStat*,
                                   FSErrorFlag) asm("SAVEGetStat");
}

void stateChangeCallback(FSClient*, FSVolumeState, void*);
extern "C"
{
int MCP_Open();
int MCP_GetSysProdSettings(int, void*);
}
extern "C" void MCP_Close(int);
extern "C" void OSReport(const char*, ...);
extern void altMain();
extern void altMainStop();

static CStorage* s_storage;
static const unsigned int STORAGE_THREAD_STACK_SIZE = 64 * 1024;
static const int STORAGE_THREAD_PRIORITY = 16;
C4JStorage* gStorage = new CStorage();
static char s_wideStringBuffer[1024];
static FSClient s_sciClient;
static FSCmdBlock s_sciCommandBlock;
static unsigned char s_sciBuffer[0x800];
static char s_sciPath[1024];

static inline unsigned int ReadPngChunkWord(const unsigned char* data)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return *(const unsigned int*)data;
#else
    return ((unsigned int)data[0] << 24) | ((unsigned int)data[1] << 16) | ((unsigned int)data[2] << 8) | data[3];
#endif
}

static inline void WritePngChunkWord(unsigned char* data, unsigned int value)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    *(unsigned int*)data = value;
#else
    data[0] = (unsigned char)(value >> 24);
    data[1] = (unsigned char)(value >> 16);
    data[2] = (unsigned char)(value >> 8);
    data[3] = (unsigned char)value;
#endif
}

void stateChangeCallback(FSClient* client, FSVolumeState state, void*)
{
    if (state != static_cast<FSVolumeState>(1))
    {
        gRenderer->InitialiseContext();
        g_pInput->RequestErrorViewer(1, static_cast<unsigned int>(FSGetLastErrorCodeForViewer(client)), NULL, NULL);
        altMain();
        return;
    }
    g_pInput->DestroyErrorViewer();
    altMainStop();
}

int SCIGetContentPath(char* path, const char* content)
{
    FSDirectoryHandle directory;
    std::sprintf(path, "%s/%s", "vol/storage_mlc01", content);
    int result = FSOpenDir(&s_sciClient, &s_sciCommandBlock, path, &directory, FS_ERROR_FLAG_ALL);
    if (result != 0)
    {
        std::sprintf(path, "%s/%s", "vol/storage_hfiomlc01", content);
        int fallback = FSOpenDir(&s_sciClient, &s_sciCommandBlock, path, &directory, FS_ERROR_FLAG_ALL);
        if (fallback != 0)
        {
            OSReport("SCI ERROR %s(%d): FSOpenDir(%s) failed: %d\n", "SCIGetContentPath", 0x137, path, result);
            return -3;
        }
    }
    FSCloseDir(&s_sciClient, &s_sciCommandBlock, directory, FS_ERROR_FLAG_NONE);
    return 1;
}

int SCIGetISOResource(char* destination, unsigned int destinationSize, const char* resource)
{
    unsigned int length = 0;
    bool inComment = false;
    bool inValue = false;
    char* cursor = destination + 2;
    do
    {
        ++cursor;
    } while (*cursor != '\0');
    if (cursor != destination + 3)
        return 1;

    FSInitCmdBlock(&s_sciCommandBlock);
    FSAddClient(&s_sciClient, FS_ERROR_FLAG_NONE);
    FSStateChangeParams notification = {stateChangeCallback, NULL, NULL};
    FSSetStateChangeNotification(&s_sciClient, &notification);

    int result = SCIGetContentPath(s_sciPath, "sys_title_0005001b_1005c000_cont");
    if (result != 1)
    {
        FSDelClient(&s_sciClient, FS_ERROR_FLAG_ALL);
        return result;
    }
    std::sprintf(s_sciPath, "%s/%s", s_sciPath, resource);

    FSFileHandle file;
    result = FSOpenFile(&s_sciClient, &s_sciCommandBlock, s_sciPath, "r", &file, FS_ERROR_FLAG_ALL);
    if (result < 0)
    {
        OSReport("SCI ERROR %s(%d): FSReadFile(%s) failed\n", "SCIGetISOResource", 0x5a7, s_sciPath);
        FSDelClient(&s_sciClient, FS_ERROR_FLAG_ALL);
        return -3;
    }
    int bytesRead = FSReadFile(&s_sciClient, &s_sciCommandBlock, s_sciBuffer, 1, 0x800, file, 0, FS_ERROR_FLAG_NONE);
    if (bytesRead < 0)
    {
        OSReport("SCI ERROR %s(%d): FSReadFile(%s) failed\n", "SCIGetISOResource", 0x5b4, s_sciPath);
        FSCloseFile(&s_sciClient, &s_sciCommandBlock, file, FS_ERROR_FLAG_NONE);
        FSDelClient(&s_sciClient, FS_ERROR_FLAG_ALL);
        return -1;
    }
    if (bytesRead == 0)
    {
        FSCloseFile(&s_sciClient, &s_sciCommandBlock, file, FS_ERROR_FLAG_NONE);
        FSDelClient(&s_sciClient, FS_ERROR_FLAG_ALL);
        return 1;
    }

    unsigned int offset = 0;
    while (offset < bytesRead)
    {
        char value = s_sciBuffer[offset];
        if (value == '\r' || value == '\n')
        {
            inComment = false;
            ++offset;
            continue;
        }
        if (!inComment)
        {
            if (value == '/' && offset + 1 < bytesRead && s_sciBuffer[offset + 1] == '/')
            {
                inComment = true;
                offset += 2;
                continue;
            }
            if (value == '"' && offset + 3 < bytesRead && s_sciBuffer[offset + 3] == '"')
            {
                unsigned int index = length * 3;
                int remaining = 2;
                do
                {
                    char copied = s_sciBuffer[++offset];
                    destination[index++] = copied;
                    if (copied == '\0')
                        break;
                    --remaining;
                } while (remaining != 0);
                while (remaining-- > 0)
                    destination[index++] = '\0';
                destination[length * 3 + 2] = '\0';
                inValue = true;
                offset += 2;
                continue;
            }
            if (value == ',')
            {
                if (!inValue)
                    destination[length * 3] = '\0';
                ++length;
                inValue = false;
                if (destinationSize / 3 <= length)
                    break;
            }
        }
        ++offset;
    }
    FSCloseFile(&s_sciClient, &s_sciCommandBlock, file, FS_ERROR_FLAG_NONE);
    FSDelClient(&s_sciClient, FS_ERROR_FLAG_ALL);
    return 1;
}

int SCIGetSystemSettings(void* settings)
{
    unsigned char buffer[0x80] = {};
    int handle = MCP_Open();
    if (handle < 0)
    {
        OSReport("SCI ERROR %s(%d): Couldn't get mcp handle %d\n", "SCIGetSystemSettings", 0x83, handle);
        MCP_Close(handle);
        return 0;
    }
    if (MCP_GetSysProdSettings(handle, buffer) != 0)
    {
        OSReport("SCI ERROR %s(%d): MCP Error loading system settings\n", "SCIGetSystemSettings", 0x8c);
        MCP_Close(handle);
        return -1;
    }
    MCP_Close(handle);
    std::memcpy(settings, buffer, 0x46);
    return 1;
}

void SCIGetSystemProdArea(unsigned int* area)
{
    unsigned char settings[0x46] = {};
    SCIGetSystemSettings(settings);
    *area = settings[3];
}

CStorage::DriveMapping::DriveMapping()
{
}

CStorage::DriveMapping::DriveMapping(const std::string& driveName, const std::string& mountedPath)
    : drive(driveName),
      path(mountedPath)
{
}

CStorage::CStorage()
{
    s_storage = this;
    m_crcReady = false;
    m_savingMessageCallback = NULL;
    m_savingMessageContext = NULL;
    DLCOnCreate();
    OSFastMutex_Init(&m_storageMutex, "");
}
void CStorage::DisplaySavingMessages()
{
    C4JStorage::ESaveGameState saveState = GetSaveState();
    int optionsWriting = IsOptionsWriteInProgress();
    if (optionsWriting == 0 && saveState != C4JStorage::ESaveGame_Save)
    {
        if (m_savingMessageCallback != NULL)
            m_savingMessageCallback(m_savingMessageContext, C4JStorage::ESavingMessage_0, 0);
    }
    else if (m_savingMessageCallback != NULL)
        m_savingMessageCallback(m_savingMessageContext, C4JStorage::ESavingMessage_2, 0);
}
void CStorage::Tick()
{
    DisplaySavingMessages();
    TickSaveGame();
    TickDLC();
    TickOptions();
    FlushVideoSettings(false);
    GenericDataTick();
}
void CStorage::Init(SavingMessageCallback callback, void* context, const char*)
{
    m_savingMessageCallback = callback;
    m_savingMessageContext = context;
}
void CStorage::Init(unsigned int device, const wchar_t* title, const char* prefix, int maxSaves,
                    SavingMessageCallback callback, void* context, const char* extra, bool* exists)
{
    InitSaveGame(device, title, prefix, maxSaves, exists);
    Init(callback, context, extra);
}
void CStorage::SetDefaultImages(unsigned char* icon, unsigned int iconSize, unsigned char* image,
                                unsigned int imageSize, unsigned char* thumbnail, unsigned int thumbnailSize)
{
    SetOptionsIcon(icon, iconSize);
    SetDefaultImages(image, imageSize, thumbnail, thumbnailSize);
}
int CStorage::DoesSaveExist(bool* exists)
{
    *exists = true;
    return 0;
}
int CStorage::EnoughSpaceForAMinSaveGame()
{
    return 1;
}
void CStorage::MakeCRCTable()
{
    unsigned int value;
    int n;
    int k;
    for (n = 0; n < 256; n++)
    {
        value = (unsigned int)n;
        for (k = 0; k < 8; k++)
        {
            if (value & 1)
                value = 0xedb88320U ^ (value >> 1);
            else
                value = value >> 1;
        }
        m_crcTable[n] = value;
    }
    m_crcReady = true;
}
unsigned int CStorage::UpdateCRC(unsigned int crc, unsigned char* data, int length)
{
    unsigned int value = crc;
    int offset;
    if (!m_crcReady)
        MakeCRCTable();
    for (offset = 0; offset < length; offset++)
        value = m_crcTable[(value ^ data[offset]) & 0xff] ^ (value >> 8);
    return value;
}
unsigned int CStorage::CRC(unsigned char* data, int length)
{
    return ~UpdateCRC(FS_ERROR_FLAG_ALL, data, length);
}
void CStorage::DebugPrintf(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    va_end(args);
}
void CStorage::SetSaveDeviceSelected(unsigned int, bool)
{
}
int CStorage::GetSaveDeviceSelected(unsigned int)
{
    return 1;
}
int CStorage::ReadTMSFile(int, C4JStorage::eGlobalStorage, C4JStorage::eTMS_FileType, wchar_t*, unsigned char**,
                          unsigned int*, int (*)(void*, wchar_t*, int, bool, C4JStorage::eTMS_FileType), void*, int)
{
    return 0;
}
int CStorage::WriteTMSFile(int, C4JStorage::eGlobalStorage, wchar_t*, unsigned char*, unsigned int)
{
    return 1;
}
int CStorage::DeleteTMSFile(int, C4JStorage::eGlobalStorage, wchar_t*)
{
    return 1;
}
void CStorage::InitialiseProfileData(unsigned short version, unsigned int profileCount, unsigned int optionCount,
                                     unsigned int* defaults, int gameDataSize, unsigned int* gameDataSizes)
{
    m_profileVersion = version;
    m_optionDefaults = new unsigned int[optionCount];
    m_profileCount = profileCount;
    m_optionCount = optionCount;
    m_optionsDataCallback = NULL;
    m_optionsDataContext = NULL;
    m_oldProfileVersionCallback = NULL;
    std::memcpy(m_optionDefaults, defaults, optionCount * sizeof(unsigned int));

    for (int profile = 0; profile < 4; ++profile)
    {
        m_profileWriteState[profile].state = 0;
        m_profileWriteState[profile].timer = 0;
        m_profileReadState[profile].state = 0;
        m_profileReadState[profile].runningThread = false;
        m_profileWriteState[profile].runningThread = false;
        m_profileWriteState[profile].pending = false;
        m_profileReadBuffers[profile] = NULL;
        m_profileBuffers[profile] = NULL;
    }

    m_gameProfileData = (unsigned char*)std::calloc(gameDataSize, 1);
    m_gameProfileStride = gameDataSize / 4;
    *gameDataSizes = 0;
    m_gameProfileSizes = gameDataSizes;

    FSInitCmdBlock(&m_profileCommandBlock);
    m_profileStorageReady = FSAddClient(&m_profileClient, FS_ERROR_FLAG_ALL) == FS_STATUS_OK;
    StateChangeNotification notification = {stateChangeCallback, NULL, NULL};
    FSSetStateChangeNotification(&m_profileClient, &notification);

    m_profileInitialised = false;
    m_optionsIcon = NULL;
    m_optionsIconSize = 0;
    m_profileReserved = 0;
}
int CStorage::SetDefaultOptionsCallback(DefaultOptionsCallback callback, void* context)
{
    m_defaultOptionsCallback = callback;
    m_defaultOptionsContext = context;
    return 0;
}
void CStorage::SetOptionsDataCallback(OptionsDataCallback callback, void* context)
{
    m_optionsDataCallback = callback;
    m_optionsDataContext = context;
}
int CStorage::SetOldProfileVersionCallback(OldProfileVersionCallback callback, void* context)
{
    m_oldProfileVersionCallback = callback;
    m_oldProfileVersionContext = context;
    return 0;
}
C4JStorage::PROFILESETTINGS* CStorage::GetDashboardProfileSettings(int profile)
{
    return &m_dashboardProfileSettings[profile];
}
unsigned char* CStorage::GetGameDefinedProfileData(int profile)
{
    return m_gameProfileData + m_gameProfileStride * profile;
}
namespace
{
enum ProfileOperationState
{
    ProfileIdle,
    WriteQueued,
    Writing,
    WriteComplete,
    WriteFailed,
    ReadQueued,
    Reading,
    ReadComplete,
    ReadFailed
};

bool ValidProfile(int profile)
{
    return profile >= 0 && profile < 4;
}
}

void CStorage::ReadFromProfile(int profile, int value)
{
    if (!ValidProfile(profile) || m_profileReadState[profile].state != ProfileIdle)
        return;
    auto& read = m_profileReadState[profile];
    read.value = value;
    read.filename = GetOptionsFilename(profile);
    if (!m_profileStorageReady || read.filename.empty())
    {
        if (m_optionsDataCallback != NULL)
            m_optionsDataCallback(m_optionsDataContext, profile, 0, C4JStorage::eOptions_Callback_Read_Fail);
        return;
    }
    read.state = ReadQueued;
}

void CStorage::ClearProfileWriteTimer(int profile)
{
    if (ValidProfile(profile))
        m_profileWriteState[profile].timer = 0;
}

void CStorage::WriteToProfile(int profile, bool write, bool force)
{
    if (!m_profileStorageReady || !ValidProfile(profile) || !write)
        return;
    auto& state = m_profileWriteState[profile];
    if (state.state == ProfileIdle)
    {
        state.filename = GetOptionsFilename(profile);
        if (state.filename.empty())
            return;
        state.state = WriteQueued;
    }
    else if (state.state != WriteQueued)
        state.pending = true;
    if (force)
        ClearProfileWriteTimer(profile);
}

void CStorage::DeleteOptionsData(int)
{
}

void CStorage::ForceQueuedProfileWrites(int profile)
{
    if (profile == -1 || profile == 255)
    {
        for (int i = 0; i < 4; ++i)
            ClearProfileWriteTimer(i);
    }
    else
        ClearProfileWriteTimer(profile);
}

int CStorage::IsOptionsWriteInProgressOrPending(int profile)
{
    return ValidProfile(profile) && m_profileWriteState[profile].state != ProfileIdle;
}
void CStorage::SetOptionsIcon(unsigned char* data, unsigned int size)
{
    m_optionsIconSize = size;
    m_optionsIcon = (unsigned char*)std::malloc(size);
    std::memcpy(m_optionsIcon, data, size);
}
void CStorage::SetOptionDefaults(int profile)
{
    m_dashboardProfileSettings[profile].values[0] = 0;
    m_dashboardProfileSettings[profile].values[1] = 0;
    m_dashboardProfileSettings[profile].values[2] = 0;
    m_dashboardProfileSettings[profile].flags = 0;
    if (m_gameProfileStride > 0)
        std::memset(GetGameDefinedProfileData(profile), 0, m_gameProfileStride);
    if (m_defaultOptionsCallback != NULL)
        m_defaultOptionsCallback(m_defaultOptionsContext, &m_dashboardProfileSettings[profile], profile);
}
std::string CStorage::GetOptionsFilename(int profile)
{
    if (!gProfileInstance->IsSignedIn(profile) || gProfileInstance->IsGuest(profile))
        return {};
    const auto id = gProfileInstance->LocalOptionsXUID(profile).toString();
    return "options_" + std::string(id.begin(), id.end());
}

unsigned int CStorage::SaveOptionsThreadProc(int profile)
{
    auto& write = m_profileWriteState[profile];
    OSFastMutex_Lock(&m_storageMutex);
    gProfileInstance->EnterInitSaveDirCS();
    FSFileHandle handle;
    const unsigned char slot = nn::act::GetSlotNo();
    int result = SAVEOpenFile(&m_profileClient, &m_profileCommandBlock, slot, write.filename.c_str(), "w",
                              &handle, FS_ERROR_FLAG_ALL);
    if (result == FS_STATUS_OK)
    {
        const int size = m_gameProfileStride + 2;
        const int count = FSWriteFile(&m_profileClient, &m_profileCommandBlock, m_profileBuffers[profile], 1,
                                      size, handle, 0, FS_ERROR_FLAG_ALL);
        const int closeStatus = FSCloseFile(&m_profileClient, &m_profileCommandBlock, handle, FS_ERROR_FLAG_ALL);
        if (count != size || closeStatus != FS_STATUS_OK)
            result = count < 0 ? count : (closeStatus < 0 ? closeStatus : FS_STATUS_FATAL_ERROR);
        else
            result = SAVEFlushQuota(&m_profileClient, &m_profileCommandBlock, slot, FS_ERROR_FLAG_ALL);
        if (result != FS_STATUS_OK)
            SAVERollbackQuota(&m_profileClient, &m_profileCommandBlock, slot, FS_ERROR_FLAG_ALL);
    }
    gProfileInstance->LeaveInitSaveDirCS();
    OSFastMutex_Unlock(&m_storageMutex);
    write.result = result;
    write.state = result == FS_STATUS_OK ? WriteComplete : WriteFailed;
    return 0;
}

int CStorage::_SaveOptionsThreadProc(int slot, void*)
{
    return s_storage->SaveOptionsThreadProc(slot);
}

unsigned int CStorage::LoadOptionsThreadProc(int profile)
{
    auto& read = m_profileReadState[profile];
    bool loaded = false;
    OSFastMutex_Lock(&m_storageMutex);
    gProfileInstance->EnterInitSaveDirCS();
    FSFileHandle handle;
    const unsigned char slot = nn::act::GetSlotNo();
    int result = SAVEOpenFile(&m_profileClient, &m_profileCommandBlock, slot, read.filename.c_str(),
                              "r", &handle, FS_ERROR_FLAG_ALL);
    if (result == FS_STATUS_NOT_FOUND && !read.legacyFilename.empty() && read.legacyFilename != read.filename)
    {
        result = SAVEOpenFile(&m_profileClient, &m_profileCommandBlock, slot, read.legacyFilename.c_str(),
                              "r", &handle, FS_ERROR_FLAG_ALL);
        read.migrated = result == FS_STATUS_OK;
    }
    if (result == FS_STATUS_OK)
    {
        auto* buffer = static_cast<unsigned char*>(
            MEMAllocFromDefaultHeapEx((m_gameProfileStride + 0x3fU) & ~0x3fU, 64));
        m_profileReadBuffers[profile] = buffer;
        if (buffer != NULL)
        {
            const int header = FSReadFile(&m_profileClient, &m_profileCommandBlock, buffer, 1, 2, handle, 0,
                                          FS_ERROR_FLAG_ALL);
            if (header == 2)
            {
                std::memcpy(&read.version, buffer, sizeof(read.version));
                const bool oldVersion = read.version > 0 && read.version < m_profileVersion
                    && m_oldProfileVersionCallback != NULL;
                if (oldVersion || read.version == m_profileVersion)
                {
                    std::memset(buffer, 0, m_gameProfileStride);
                    const int count = FSReadFile(&m_profileClient, &m_profileCommandBlock, buffer, 1,
                                                 m_gameProfileStride, handle, 0, FS_ERROR_FLAG_ALL);
                    loaded = count == m_gameProfileStride || (oldVersion && count > 0);
                }
            }
            read.corrupt = !loaded;
        }
        FSCloseFile(&m_profileClient, &m_profileCommandBlock, handle, FS_ERROR_FLAG_ALL);
    }
    gProfileInstance->LeaveInitSaveDirCS();
    OSFastMutex_Unlock(&m_storageMutex);
    read.state = loaded ? ReadComplete : ReadFailed;
    return 0;
}

int CStorage::_LoadOptionsThreadProc(int slot, void*)
{
    return s_storage->LoadOptionsThreadProc(slot);
}

void CStorage::CheckForProfileUpdatesRequired()
{
    const unsigned int now = GetTickCount();
    for (int profile = 0; profile < 4; ++profile)
    {
        auto& read = m_profileReadState[profile];
        auto& write = m_profileWriteState[profile];
        if (read.state == ReadQueued && write.state != Writing)
        {
            read.legacyFilename = gProfileInstance->LegacyLiveOptionsFilename(profile);
            read.corrupt = false;
            read.migrated = false;
            read.state = Reading;
            auto* stack = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE));
            read.stack = stack;
            read.runningThread = stack != NULL
                && C4JThreadImpl::OSCreateThread4J(&m_profileLoadThreads[profile], _LoadOptionsThreadProc, profile,
                                                 this, stack + STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_STACK_SIZE,
                                                 STORAGE_THREAD_PRIORITY, OS_THREAD_ATTRIB_AFFINITY_ANY, false);
            if (read.runningThread)
                OSResumeThread(&m_profileLoadThreads[profile]);
            else
            {
                if (stack != NULL)
                    MEMFreeToDefaultHeap(stack);
                read.state = ReadFailed;
            }
        }
        if (write.timer != 0 && GetSaveDisabled())
            write.timer = now + 300000;
        if (write.state != WriteQueued || read.state != ProfileIdle
            || (write.timer != 0 && static_cast<int>(now - write.timer) < 0))
            continue;
        write.result = FS_STATUS_FATAL_ERROR;
        if (write.filename != GetOptionsFilename(profile))
        {
            write.state = WriteFailed;
            continue;
        }

        const unsigned int bytes = m_gameProfileStride + 2;
        auto* buffer = static_cast<unsigned char*>(MEMAllocFromDefaultHeapEx((bytes + 0x3fU) & ~0x3fU, 64));
        auto* stack = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE));
        write.stack = stack;
        m_profileBuffers[profile] = buffer;
        write.timer = now + 300000;
        if (buffer != NULL && stack != NULL)
        {
            std::memcpy(buffer, &m_profileVersion, 2);
            std::memcpy(buffer + 2, GetGameDefinedProfileData(profile), m_gameProfileStride);
            write.state = Writing;
            write.runningThread = C4JThreadImpl::OSCreateThread4J(&m_profileSaveThreads[profile], _SaveOptionsThreadProc,
                profile, this, stack + STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_STACK_SIZE,
                STORAGE_THREAD_PRIORITY, OS_THREAD_ATTRIB_AFFINITY_ANY, false);
        }
        if (write.runningThread)
            OSResumeThread(&m_profileSaveThreads[profile]);
        else
        {
            if (stack != NULL)
                MEMFreeToDefaultHeap(stack);
            write.state = WriteFailed;
        }
    }
}

void CStorage::ProcessOptionsUpdate()
{
    for (int profile = 0; profile < 4; ++profile)
    {
        auto& read = m_profileReadState[profile];
        const int readState = read.state;
        if (readState == ReadComplete || readState == ReadFailed)
        {
            if (read.runningThread)
            {
                OSJoinThread(&m_profileLoadThreads[profile], NULL);
                MEMFreeToDefaultHeap(read.stack);
            }
            read.runningThread = false;
            read.state = ProfileIdle;
            auto*& buffer = m_profileReadBuffers[profile];
            if (read.filename == GetOptionsFilename(profile))
            {
                auto status = C4JStorage::eOptions_Callback_Read_Fail;
                if (readState == ReadComplete)
                {
                    if (read.version != m_profileVersion)
                        m_oldProfileVersionCallback(m_oldProfileVersionContext, buffer, read.version, profile);
                    std::memcpy(GetGameDefinedProfileData(profile), buffer, m_gameProfileStride);
                    *m_gameProfileSizes |= 1U << profile;
                    status = C4JStorage::eOptions_Callback_Read;
                    if (read.migrated)
                        WriteToProfile(profile, true, true);
                }
                else if (read.corrupt)
                    status = C4JStorage::eOptions_Callback_Read_Corrupt;
                if (m_optionsDataCallback != NULL)
                    m_optionsDataCallback(m_optionsDataContext, profile, 0, status);
            }
            if (buffer != NULL)
                MEMFreeToDefaultHeap(buffer);
            buffer = NULL;
        }

        auto& write = m_profileWriteState[profile];
        const int writeState = write.state;
        if (writeState != WriteComplete && writeState != WriteFailed)
            continue;
        if (write.runningThread)
        {
            OSJoinThread(&m_profileSaveThreads[profile], NULL);
            MEMFreeToDefaultHeap(write.stack);
        }
        write.runningThread = false;
        auto*& buffer = m_profileBuffers[profile];
        if (buffer != NULL)
            MEMFreeToDefaultHeap(buffer);
        buffer = NULL;
        write.state = write.pending ? WriteQueued : ProfileIdle;
        write.pending = false;
        if (m_optionsDataCallback != NULL)
        {
            const auto status = writeState == WriteComplete ? C4JStorage::eOptions_Callback_Write
                : write.result == FS_STATUS_STORAGE_FULL ? C4JStorage::eOptions_Callback_Write_Fail_NoSpace
                : C4JStorage::eOptions_Callback_Write_Fail;
            m_optionsDataCallback(m_optionsDataContext, profile, 0, status);
        }
    }
}

void CStorage::TickOptions()
{
    ProcessOptionsUpdate();
    CheckForProfileUpdatesRequired();
}

int CStorage::IsOptionsWriteInProgress()
{
    for (int profile = 0; profile < 4; ++profile)
        if (m_profileWriteState[profile].state == Writing)
            return 1;
    return 0;
}

std::string CStorage::ReadVideoSettings(const std::string& filename)
{
    if (!m_profileStorageReady)
        return {};
    alignas(64) unsigned char buffer[512];
    FSFileHandle handle;
    int count = 0;
    OSFastMutex_Lock(&m_storageMutex);
    gProfileInstance->EnterInitSaveDirCS();
    if (SAVEOpenFile(&m_profileClient, &m_profileCommandBlock, nn::act::GetSlotNo(), filename.c_str(),
                     "r", &handle, FS_ERROR_FLAG_ALL) == FS_STATUS_OK)
    {
        count = FSReadFile(&m_profileClient, &m_profileCommandBlock, buffer, 1, sizeof(buffer), handle, 0,
                           FS_ERROR_FLAG_ALL);
        FSCloseFile(&m_profileClient, &m_profileCommandBlock, handle, FS_ERROR_FLAG_ALL);
    }
    gProfileInstance->LeaveInitSaveDirCS();
    OSFastMutex_Unlock(&m_storageMutex);
    return count > 0 && count < static_cast<int>(sizeof(buffer))
        ? std::string(reinterpret_cast<const char*>(buffer), count) : std::string();
}

void CStorage::QueueVideoSettings(const std::string& filename, const std::string& contents)
{
    m_videoSettingsFilename = filename;
    m_pendingVideoSettings = contents;
    m_videoSettingsWriteAt = GetTickCount() + 500;
}

void CStorage::FlushVideoSettings(bool force)
{
    if (!m_profileStorageReady || m_pendingVideoSettings.empty()
        || (!force && static_cast<int>(GetTickCount() - m_videoSettingsWriteAt) < 0))
        return;
    alignas(64) unsigned char buffer[512];
    const auto size = m_pendingVideoSettings.size();
    if (size >= sizeof(buffer))
        return;
    std::memcpy(buffer, m_pendingVideoSettings.data(), size);
    bool saved = false;
    OSFastMutex_Lock(&m_storageMutex);
    gProfileInstance->EnterInitSaveDirCS();
    const auto slot = nn::act::GetSlotNo();
    FSFileHandle handle;
    if (SAVEOpenFile(&m_profileClient, &m_profileCommandBlock, slot, m_videoSettingsFilename.c_str(),
                     "w", &handle, FS_ERROR_FLAG_ALL) == FS_STATUS_OK)
    {
        const int count = FSWriteFile(&m_profileClient, &m_profileCommandBlock, buffer, 1, size, handle, 0,
                                      FS_ERROR_FLAG_ALL);
        const int closeStatus = FSCloseFile(&m_profileClient, &m_profileCommandBlock, handle, FS_ERROR_FLAG_ALL);
        saved = count == static_cast<int>(size) && closeStatus == FS_STATUS_OK
            && SAVEFlushQuota(&m_profileClient, &m_profileCommandBlock, slot, FS_ERROR_FLAG_ALL) == FS_STATUS_OK;
        if (!saved)
            SAVERollbackQuota(&m_profileClient, &m_profileCommandBlock, slot, FS_ERROR_FLAG_ALL);
    }
    gProfileInstance->LeaveInitSaveDirCS();
    OSFastMutex_Unlock(&m_storageMutex);
    if (saved)
        m_pendingVideoSettings.clear();
    else
    {
        std::fprintf(stderr, "Wii U: could not write video settings
");
        m_videoSettingsWriteAt = GetTickCount() + 10000;
    }
}

void CStorage::FinishSettingsWrites()
{
    if (!m_profileStorageReady)
        return;
    const auto hasPendingWrite = [this] {
        for (int profile = 0; profile < 4; ++profile)
            if (IsOptionsWriteInProgressOrPending(profile))
                return true;
        return false;
    };
    while (hasPendingWrite())
    {
        ForceQueuedProfileWrites(-1);
        TickOptions();
        if (hasPendingWrite())
            Sleep(1);
    }
    FlushVideoSettings(true);
}

void CStorage::FinishWorldSave()
{
    JoinWorldSaveThread();
}
unsigned int CStorage::DeleteOptionsThreadProc(int profile)
{
    OSFastMutex_Lock(&m_storageMutex);
    if (gProfileInstance->IsSignedIn(profile) && !gProfileInstance->IsGuest(profile))
    {
        unsigned char slot = nn::act::GetSlotNo();
        int result = SAVERemove(&m_profileClient, &m_profileCommandBlock, slot, GetOptionsFilename(profile).c_str(),
                                FS_ERROR_FLAG_ALL);
        if (result == 0 && m_optionsDataCallback != NULL)
            m_optionsDataCallback(m_optionsDataContext, profile, 0, C4JStorage::eOptions_Callback_Read_CorruptDeleted);
    }
    OSFastMutex_Unlock(&m_storageMutex);
    return 0;
}
void CStorage::SetGameSaveFolderTitle(const wchar_t* title)
{
    std::wcscpy(m_gameSaveFolderTitle, title);
}
void CStorage::SetSaveCacheFolderTitle(const wchar_t* title)
{
    std::wcscpy(m_saveCacheFolderTitle, title);
}
void CStorage::SetOptionsFolderTitle(const wchar_t* title)
{
    std::wcscpy(m_optionsFolderTitle, title);
}
void CStorage::SetCorruptSaveName(const wchar_t* title)
{
    std::wcscpy(m_corruptSaveName, title);
}
void CStorage::SetGameSaveFolderPrefix(const char* prefix)
{
    std::strcpy(m_gameSaveFolderPrefix, prefix);
}
void CStorage::SetMaxSaves(int maxSaves)
{
    m_maxSaves = maxSaves;
}
void CStorage::SetIncompleteSaveCallback(IncompleteSaveCallback callback, void* context)
{
    m_incompleteSaveCallback = callback;
    m_incompleteSaveContext = context;
}
void CStorage::SetSaveDisabled(bool disabled)
{
    m_saveDisabled = disabled;
}
unsigned char CStorage::GetSaveDisabled()
{
    return m_saveDisabled ? 1 : 0;
}
void CStorage::ResetSaveData()
{
    if (m_saveData != NULL)
        MEMFreeToDefaultHeap(m_saveData);
    m_saveData = NULL;
    m_saveSize = 0;
}
C4JStorage::ESaveGameState CStorage::GetSaveState()
{
    return m_saveState;
}
int CStorage::GetFileNANDSize(unsigned int size)
{
    if (size < 0xa000U)
        return (int)((size + 0x1fffU) & 0xffffe000U);
    if (size < 0x50000U)
        return (int)((size + 0xffffU) & 0xffff0000U);
    return (int)((size + 0x7ffffU) & 0xfff80000U);
}
int CStorage::saveInfoSortfn(const void* left, const void* right)
{
    const SAVE_INFO* first = (const SAVE_INFO*)left;
    const SAVE_INFO* second = (const SAVE_INFO*)right;
    if (first->modifiedTime > second->modifiedTime)
        return -1;
    return first->modifiedTime != second->modifiedTime;
}
unsigned int CStorage::GetSavesInfoThreadProc()
{
    s_storage->DebugPrintf("GetSavesInfoThreadProc - start\n");
    while (m_saveState != C4JStorage::ESaveGame_Idle && m_saveState != C4JStorage::ESaveGame_SaveIncompleteWaiting)
        Sleep(10);

    unsigned char slot = nn::act::GetSlotNo();
    FSDirectoryHandle directory;
    int result = SAVEOpenDir(&m_saveClient, &m_saveDirectoryCommandBlock, slot, "", &directory, FS_ERROR_FLAG_ALL);

    if (m_savesInfo != NULL)
    {
        for (int index = 0; index < m_savesInfo->count; ++index)
            delete[] m_savesInfo->saves[index].thumbnail;
        delete[] m_savesInfo->saves;
        m_savesInfo->count = 0;
        m_savesInfo->saves = NULL;
    }

    m_savesInfo = new SAVE_DETAILS;
    std::memset(m_savesInfo, 0, sizeof(SAVE_DETAILS));
    m_savesInfo->saves = new SAVE_INFO[100];

    if (result == 0)
    {
        FSDirEntry entry;
        while (FSReadDir(&m_saveClient, &m_saveDirectoryCommandBlock, directory, &entry, FS_ERROR_FLAG_ALL) == 0)
        {
            int length = std::strlen(entry.name);
            if (length > 4 && m_savesInfo->count < 100 && (entry.info.flags & 0x80000000U) == 0
                && std::strcmp(entry.name + length - 4, ".ext") == 0)
            {
                FSFileHandle file;
                if (SAVEOpenFile(&m_saveClient, &m_saveDirectoryCommandBlock, slot, entry.name, "r", &file,
                                 FS_ERROR_FLAG_ALL)
                    == 0)
                {
                    unsigned int bytes = entry.info.size;
                    unsigned char* contents = (unsigned char*)MEMAllocFromDefaultHeapEx((bytes + 0x3fU) & ~0x3fU, 64);
                    int read = FSReadFile(&m_saveClient, &m_saveDirectoryCommandBlock, contents, 1, bytes, file, 0,
                                          FS_ERROR_FLAG_ALL);
                    FSCloseFile(&m_saveClient, &m_saveDirectoryCommandBlock, file, FS_ERROR_FLAG_ALL);
                    if (read == (int)bytes)
                    {
                        SAVE_INFO& info = m_savesInfo->saves[m_savesInfo->count++];
                        std::strncpy(info.filename, entry.name, sizeof(info.filename));
                        info.filename[length - 4] = 0;
                        std::memcpy(info.title, contents, 0x100);
                        info.modifiedTime = entry.info.modified;
                        info.thumbnailSize = bytes - 0x100;
                        info.thumbnail = new unsigned char[info.thumbnailSize];
                        std::memcpy(info.thumbnail, (unsigned char*)contents + 0x100, info.thumbnailSize);
                        MEMFreeToDefaultHeap(contents);

                        info.nandSize = GetFileNANDSize(bytes);
                        FSFileHandle saveFile;
                        if (SAVEOpenFile(&m_saveClient, &m_saveDirectoryCommandBlock, slot, info.filename, "r",
                                         &saveFile, FS_ERROR_FLAG_ALL)
                            == 0)
                        {
                            FSStat saveStat;
                            if (FSGetStatFile(&m_saveClient, &m_saveDirectoryCommandBlock, saveFile, &saveStat,
                                              FS_ERROR_FLAG_ALL)
                                == 0)
                                info.nandSize += GetFileNANDSize(saveStat.size);
                            FSCloseFile(&m_saveClient, &m_saveDirectoryCommandBlock, saveFile, FS_ERROR_FLAG_ALL);
                        }
                        m_savesInfo->nandSize += info.nandSize;
                    }
                }
            }
        }
        std::qsort(m_savesInfo->saves, m_savesInfo->count, sizeof(SAVE_INFO), saveInfoSortfn);
        m_savesInfoState = 2;
        s_storage->DebugPrintf("GetSavesInfoThreadProc - complete\n");
        FSCloseDir(&m_saveClient, &m_saveDirectoryCommandBlock, directory, FS_ERROR_FLAG_ALL);
    }
    else
    {
        m_savesInfoState = 0;
        s_storage->DebugPrintf("GetSavesInfoThreadProc - ret != FS_STATUS_OK (%d)\n", result);
        m_savesInfoState = 2;
    }
    return 0;
}
int CStorage::_GetSavesInfoThreadProc(int, void* storage)
{
    return ((CStorage*)storage)->GetSavesInfoThreadProc();
}
int CStorage::GetSavesInfo(int, SavesInfoCallback callback, void* context, const char*)
{
    m_savesInfoCallback = callback;
    m_savesInfoAvailable = false;
    m_savesInfoContext = context;
    if (m_savesInfoState == 0)
    {
        m_savesInfoState = 1;
        unsigned char* stackTop = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE))
                                  + STORAGE_THREAD_STACK_SIZE;
        bool created = C4JThreadImpl::OSCreateThread4J(&m_saveThreads[2], _GetSavesInfoThreadProc, 0, this, stackTop,
                                                       STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_PRIORITY,
                                                       OS_THREAD_ATTRIB_AFFINITY_ANY);
        if (created)
            OSResumeThread(&m_saveThreads[2]);
        else
            m_savesInfoState = 0;
    }
    return 0;
}
SAVE_DETAILS* CStorage::ReturnSavesInfo()
{
    return m_savesInfoAvailable ? m_savesInfo : NULL;
}
void CStorage::ClearSavesInfo()
{
    m_savesInfoAvailable = false;
    if (m_savesInfo != NULL)
    {
        if (m_savesInfo->saves != NULL)
        {
            delete[] m_savesInfo->saves;
            m_savesInfo->saves = NULL;
            m_savesInfo->count = 0;
        }
        delete m_savesInfo;
        m_savesInfo = NULL;
    }
}
C4JStorage::ESaveGameState CStorage::LoadSaveDataThumbnail(SAVE_INFO* info,
                                                           int (*callback)(void*, unsigned char*, unsigned int),
                                                           void* context)
{
    callback(context, info->thumbnail, info->thumbnailSize);
    return C4JStorage::ESaveGame_GetThumbnail;
}
unsigned int CStorage::LoadGameThreadProc()
{
    gProfileInstance->EnterInitSaveDirCS();
    const unsigned char slot = nn::act::GetSlotNo();
    FSFileHandle file;
    int result = SAVEOpenFile(&m_saveClient, &m_saveCommandBlock, slot, m_saveUniqueFilename, "r", &file,
                              FS_ERROR_FLAG_ALL);
    if (result == FS_STATUS_OK)
    {
        FSStat stat;
        result = FSGetStatFile(&m_saveClient, &m_saveCommandBlock, file, &stat, FS_ERROR_FLAG_ALL);
        if (result == FS_STATUS_OK)
        {
            if (AllocateSaveData(stat.size) == NULL)
                result = FS_STATUS_FATAL_ERROR;
            else
            {
                const int count = FSReadFile(&m_saveClient, &m_saveCommandBlock, m_saveData, 1, stat.size, file, 0,
                                             FS_ERROR_FLAG_ALL);
                if (count != static_cast<int>(stat.size))
                    result = count < 0 ? count : FS_STATUS_FATAL_ERROR;
            }
        }
        const int closeStatus = FSCloseFile(&m_saveClient, &m_saveCommandBlock, file, FS_ERROR_FLAG_ALL);
        if (result == FS_STATUS_OK)
            result = closeStatus;
    }
    if (result != FS_STATUS_OK)
    {
        ResetSaveData();
        OSReport("LCEReborn: world load failed (FS status %d).\n", result);
    }
    gProfileInstance->LeaveInitSaveDirCS();
    m_saveState = result == FS_STATUS_OK ? C4JStorage::ESaveGame_LoadComplete : C4JStorage::ESaveGame_LoadFailed;
    return 0;
}
int CStorage::_LoadGameThreadProc(int, void* storage)
{
    return ((CStorage*)storage)->LoadGameThreadProc();
}
C4JStorage::ESaveGameState CStorage::LoadSaveData(SAVE_INFO* info, LoadCallback callback, void* context)
{
    if (m_saveState != C4JStorage::ESaveGame_Idle)
        return C4JStorage::ESaveGame_Idle;
    m_loadCallback = callback;
    m_loadCallbackContext = context;
    SetSaveUniqueFilename(info->filename);
    std::memcpy(m_saveTitle, info->title, 0x100);
    m_saveState = C4JStorage::ESaveGame_Load;
    auto* stack = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE));
    const bool created = stack != NULL
        && C4JThreadImpl::OSCreateThread4J(&m_saveThreads[1], _LoadGameThreadProc, 0, this,
            stack + STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_PRIORITY,
            OS_THREAD_ATTRIB_AFFINITY_ANY, false);
    if (created)
    {
        m_worldLoadStack = stack;
        OSResumeThread(&m_saveThreads[1]);
    }
    else
    {
        if (stack != NULL)
            MEMFreeToDefaultHeap(stack);
        ResetSaveData();
        m_saveState = C4JStorage::ESaveGame_LoadFailed;
    }
    return C4JStorage::ESaveGame_Load;
}
int CStorage::GetSaveSize()
{
    return (int)m_saveSize;
}
void CStorage::GetSaveData(void* destination, unsigned int* size)
{
    if (destination != NULL)
    {
        std::memcpy(destination, m_saveData, m_saveSize);
        *size = m_saveSize;
    }
    else
        *size = 0;
}
int CStorage::GetSaveUniqueNumber(int*)
{
    return 1;
}
int CStorage::GetSaveUniqueFilename(char*)
{
    return 0;
}
void CStorage::SetSaveUniqueFilename(char* filename)
{
    std::strcpy(m_saveUniqueFilename, filename);
}
int CStorage::GetSaveUniqueFileDir(char* filename)
{
    std::strcpy(filename, m_saveUniqueFilename);
    return 1;
}
void CStorage::CreateSaveUniqueName()
{
    OSCalendarTime calendar;
    char suffix[20];
    OSTicksToCalendarTime(OSGetTime(), &calendar);
    std::sprintf(suffix, "%2d%02d%02d%02d%02d%02d", calendar.tm_year % 100, calendar.tm_mon, calendar.tm_mday,
                 calendar.tm_hour, calendar.tm_min, calendar.tm_sec);
    std::strcpy(m_saveUniqueFilename, m_gameSaveFolderPrefix);
    std::strcat(m_saveUniqueFilename, suffix);
}
void CStorage::SetSaveTitle(const wchar_t* title)
{
    CreateSaveUniqueName();
    std::memcpy(m_saveTitle, title, 0x100);
}
void* CStorage::AllocateSaveData(unsigned int size)
{
    ResetSaveData();
    if (size == 0 || size > SAVE_DATA_QUOTA)
        return NULL;
    unsigned int allocSize = (size + 0x3fU) & ~0x3fU;
    m_saveData = (unsigned char*)MEMAllocFromDefaultHeapEx(allocSize, 64);
    if (m_saveData != NULL)
        m_saveSize = size;
    return m_saveData;
}
void CStorage::SetSaveDataSize(unsigned int size)
{
    m_saveSize = size;
}
void CStorage::GetDefaultSaveImage(unsigned char** data, unsigned int* size)
{
    *data = m_defaultImage;
    *size = m_defaultImageSize;
}
void CStorage::GetDefaultSaveThumbnail(unsigned char** data, unsigned int* size)
{
    *data = m_defaultThumbnail;
    *size = m_defaultThumbnailSize;
}
void CStorage::AddTextFieldToPNG(unsigned char* data, unsigned int imageSize, unsigned char* text,
                                 unsigned int textSize, unsigned int)
{
    if (imageSize == 0 || data[0] != 0x89 || data[1] != 'P' || data[2] != 'N' || data[3] != 'G' || data[4] != 13
        || data[5] != 10 || data[6] != 26 || data[7] != 10)
        return;

    unsigned int offset = 8;
    while (offset < imageSize)
    {
        unsigned int chunkStart = offset;
        unsigned int length = ReadPngChunkWord(data + offset);
        offset += 4;
        unsigned int type = ReadPngChunkWord(data + offset);
        offset += 4;
        if (type == PNG_CHUNK_TYPE_IEND)
        {
            offset = chunkStart;
            WritePngChunkWord(data + offset, textSize);
            offset += 4;
            unsigned char* textChunk = data + offset;
            WritePngChunkWord(data + offset, PNG_CHUNK_TYPE_TEXT);
            offset += 4;
            std::memcpy(data + offset, text, textSize);
            offset += textSize;
            WritePngChunkWord(data + offset, s_storage->CRC(textChunk, textSize + 4));
            offset += 4;
            WritePngChunkWord(data + offset, 0);
            offset += 4;
            unsigned char* endChunk = data + offset;
            WritePngChunkWord(data + offset, PNG_CHUNK_TYPE_IEND);
            offset += 4;
            WritePngChunkWord(data + offset, s_storage->CRC(endChunk, 4));
            offset += 4;
        }
        else
        {
            offset += length;
            offset += 4;
        }
    }
}
void CStorage::SetSaveImages(unsigned char* image, unsigned int imageSize, unsigned char* thumbnail,
                             unsigned int thumbnailSize, unsigned char* text, unsigned int textSize)
{
    unsigned int size = imageSize;
    if (m_saveImage != NULL)
        std::free(m_saveImage);
    m_saveThumbnail = thumbnail;
    m_saveThumbnailSize = thumbnailSize;
    if (textSize != 0)
        size += textSize + 12;
    m_saveImage = (unsigned char*)std::malloc(size);
    m_saveImageSize = size;
    std::memset(m_saveImage, 0, size);
    std::memcpy(m_saveImage, image, imageSize);
    if (textSize != 0)
        AddTextFieldToPNG(m_saveImage, imageSize, text, textSize, size);
}
unsigned int CStorage::SaveGameThreadProc()
{
    if (m_savesInfo == NULL)
    {
        m_savesInfo = new SAVE_DETAILS;
        std::memset(m_savesInfo, 0, sizeof(SAVE_DETAILS));
    }
    char metadataName[256];
    std::snprintf(metadataName, sizeof(metadataName), "%s.ext", m_saveUniqueFilename);
    const unsigned int metadataSize = m_saveImageSize + 0x100;
    auto* metadata = static_cast<unsigned char*>(MEMAllocFromDefaultHeapEx((metadataSize + 0x3fU) & ~0x3fU, 64));
    if (metadata == NULL || m_saveData == NULL || (m_saveImageSize != 0 && m_saveImage == NULL))
    {
        if (metadata != NULL)
            MEMFreeToDefaultHeap(metadata);
        m_saveState = C4JStorage::ESaveGame_SaveFailed;
        return 0;
    }
    std::memcpy(metadata, m_saveTitle, 0x100);
    if (m_saveImageSize != 0)
        std::memcpy(metadata + 0x100, m_saveImage, m_saveImageSize);

    OSFastMutex_Lock(&m_storageMutex);
    gProfileInstance->EnterInitSaveDirCS();
    const unsigned char slot = nn::act::GetSlotNo();
    unsigned int replacedSize = 0;
    int result = FS_STATUS_OK;
    for (const char* path : {m_saveUniqueFilename, metadataName})
    {
        FSStat stat;
        const int status = SAVEGetStatEvidence(&m_saveClient, &m_saveCommandBlock, slot, path, &stat,
                                               FS_ERROR_FLAG_ALL);
        if (status == FS_STATUS_OK)
            replacedSize += GetFileNANDSize(stat.size);
        else if (status != FS_STATUS_NOT_FOUND)
            result = status;
    }
    const auto requiredSize = GetFileNANDSize(m_saveSize) + GetFileNANDSize(metadataSize);
    const auto totalSize = static_cast<unsigned int>(std::max(0, m_savesInfo->nandSize));
    const auto usedSize = totalSize - std::min(totalSize, replacedSize);
    if (result == FS_STATUS_OK && static_cast<uint64_t>(usedSize) + requiredSize > SAVE_DATA_QUOTA)
        result = FS_STATUS_STORAGE_FULL;

    const auto write = [&](const char* filename, unsigned char* bytes, unsigned int size) {
        FSFileHandle file;
        const int openStatus = SAVEOpenFile(&m_saveClient, &m_saveCommandBlock, slot, filename, "w", &file,
                                           FS_ERROR_FLAG_ALL);
        if (openStatus != FS_STATUS_OK)
            return openStatus;
        const int count = FSWriteFile(&m_saveClient, &m_saveCommandBlock, bytes, 1,
                                      size, file, 0, FS_ERROR_FLAG_ALL);
        const int closeStatus = FSCloseFile(&m_saveClient, &m_saveCommandBlock, file, FS_ERROR_FLAG_ALL);
        return count == static_cast<int>(size) ? closeStatus : (count < 0 ? count : FS_STATUS_FATAL_ERROR);
    };
    if (result == FS_STATUS_OK)
    {
        result = write(m_saveUniqueFilename, m_saveData, m_saveSize);
        if (result == FS_STATUS_OK)
            result = write(metadataName, metadata, metadataSize);
        if (result == FS_STATUS_OK)
            result = SAVEFlushQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
        if (result != FS_STATUS_OK
            && SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL) != FS_STATUS_OK)
            OSReport("LCEReborn: world save quota rollback failed.\n");
    }
    gProfileInstance->LeaveInitSaveDirCS();
    OSFastMutex_Unlock(&m_storageMutex);
    MEMFreeToDefaultHeap(metadata);

    if (result == FS_STATUS_OK)
    {
        m_savesInfo->nandSize = usedSize + requiredSize;
        m_saveState = C4JStorage::ESaveGame_SaveComplete;
    }
    else if (result == FS_STATUS_STORAGE_FULL)
    {
        m_incompleteReason = 1;
        m_saveState = C4JStorage::ESaveGame_SaveIncomplete;
    }
    else
    {
        OSReport("LCEReborn: world save failed (FS status %d).\n", result);
        m_saveState = C4JStorage::ESaveGame_SaveFailed;
    }
    return 0;
}
int CStorage::_SaveGameThreadProc(int, void* storage)
{
    return ((CStorage*)storage)->SaveGameThreadProc();
}
C4JStorage::ESaveGameState CStorage::SaveSaveData(SaveCallback callback, void* context)
{
    if (m_saveState != C4JStorage::ESaveGame_Idle && m_saveState != C4JStorage::ESaveGame_SaveIncompleteWaiting)
        return C4JStorage::ESaveGame_Idle;
    m_saveCallback = callback;
    m_saveCallbackContext = context;
    m_saveState = C4JStorage::ESaveGame_Save;
    auto* stack = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE));
    m_worldSaveStack = stack;
    const bool created = stack != NULL
        && C4JThreadImpl::OSCreateThread4J(&m_saveThreads[0], _SaveGameThreadProc, 0, this,
            stack + STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_PRIORITY,
            OS_THREAD_ATTRIB_AFFINITY_ANY, false);
    if (created)
        OSResumeThread(&m_saveThreads[0]);
    else
    {
        if (stack != NULL)
            MEMFreeToDefaultHeap(stack);
        m_worldSaveStack = NULL;
        m_saveState = C4JStorage::ESaveGame_SaveFailed;
    }
    return C4JStorage::ESaveGame_Save;
}
void CStorage::ContinueIncompleteOperation()
{
    if (m_saveState == C4JStorage::ESaveGame_SaveIncompleteWaiting)
        SaveSaveData(m_saveCallback, m_saveCallbackContext);
}
void CStorage::CancelIncompleteOperation()
{
    if (m_saveState == C4JStorage::ESaveGame_SaveIncompleteWaiting)
        m_saveState = C4JStorage::ESaveGame_SaveCancelled;
}
unsigned int CStorage::DeleteGameThreadProc()
{
    char metadataName[256];
    std::snprintf(metadataName, 128, "%s.ext", m_selectedSave->filename);
    OSFastMutex_Lock(&m_storageMutex);
    unsigned char slot = nn::act::GetSlotNo();
    int result = SAVERemove(&m_saveClient, &m_saveCommandBlock, slot, m_selectedSave->filename, FS_ERROR_FLAG_ALL);
    if (result == 0)
        result = SAVERemove(&m_saveClient, &m_saveCommandBlock, slot, metadataName, FS_ERROR_FLAG_ALL);
    if (result == 0)
        result = SAVEFlushQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
    if (result == 0)
    {
        OSFastMutex_Unlock(&m_storageMutex);
        m_savesInfo->nandSize -= m_selectedSave->nandSize;
        m_selectedSave->nandSize = 0;
        m_saveState = C4JStorage::ESaveGame_DeleteComplete;
    }
    else
    {
        m_saveState = C4JStorage::ESaveGame_DeleteFailed;
        SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
        OSFastMutex_Unlock(&m_storageMutex);
    }
    return 0;
}
int CStorage::_DeleteGameThreadProc(int, void* storage)
{
    return ((CStorage*)storage)->DeleteGameThreadProc();
}
C4JStorage::ESaveGameState CStorage::DeleteSaveData(SAVE_INFO* info, SaveCallback callback, void* context)
{
    C4JStorage::ESaveGameState oldState = m_saveState;
    m_deleteCallback = callback;
    m_deleteCallbackContext = context;
    m_selectedSave = info;
    if (oldState != C4JStorage::ESaveGame_Idle && oldState != C4JStorage::ESaveGame_SaveIncompleteWaiting)
        return C4JStorage::ESaveGame_Idle;
    m_saveState = C4JStorage::ESaveGame_Delete;
    m_previousSaveState = oldState;
    unsigned char* stackTop = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE))
                              + STORAGE_THREAD_STACK_SIZE;
    bool created = C4JThreadImpl::OSCreateThread4J(&m_saveThreads[3], _DeleteGameThreadProc, 0, this, stackTop,
                                                   STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_PRIORITY,
                                                   OS_THREAD_ATTRIB_AFFINITY_ANY);
    if (created)
    {
        OSResumeThread(&m_saveThreads[3]);
        return C4JStorage::ESaveGame_Delete;
    }
    m_saveState = m_previousSaveState;
    return C4JStorage::ESaveGame_Idle;
}
unsigned int CStorage::CopyGameThreadProc()
{
    unsigned char slot = nn::act::GetSlotNo();
    OSFastMutex_Lock(&m_storageMutex);

    FSFileHandle sourceFile;
    FSStat sourceStat;
    int result = SAVEOpenFile(&m_saveClient, &m_saveCommandBlock, slot, m_saveUniqueFilename, "r", &sourceFile,
                              FS_ERROR_FLAG_ALL);
    if (result != 0
        || FSGetStatFile(&m_saveClient, &m_saveCommandBlock, sourceFile, &sourceStat, FS_ERROR_FLAG_ALL) != 0)
    {
        m_saveState = C4JStorage::ESaveGame_CopyFailed;
        SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
        OSFastMutex_Unlock(&m_storageMutex);
        return 0;
    }

    unsigned char* save = (unsigned char*)MEMAllocFromDefaultHeapEx((sourceStat.size + 0x3fU) & ~0x3fU, 64);
    int saveSize = FSReadFile(&m_saveClient, &m_saveCommandBlock, save, 1, sourceStat.size, sourceFile, 0,
                              FS_ERROR_FLAG_ALL);
    if (saveSize != (int)sourceStat.size)
    {
        MEMFreeToDefaultHeap(save);
        m_saveState = C4JStorage::ESaveGame_CopyFailed;
        SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
        OSFastMutex_Unlock(&m_storageMutex);
        return 0;
    }
    FSCloseFile(&m_saveClient, &m_saveCommandBlock, sourceFile, FS_ERROR_FLAG_ALL);

    char metadataName[128];
    std::snprintf(metadataName, sizeof(metadataName), "%s.ext", m_saveUniqueFilename);
    FSFileHandle metadataFile;
    FSStat metadataStat;
    result = SAVEOpenFile(&m_saveClient, &m_saveCommandBlock, slot, metadataName, "r", &metadataFile,
                          FS_ERROR_FLAG_ALL);
    if (result != 0
        || FSGetStatFile(&m_saveClient, &m_saveCommandBlock, metadataFile, &metadataStat, FS_ERROR_FLAG_ALL) != 0)
    {
        m_saveState = C4JStorage::ESaveGame_CopyFailed;
        SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
        OSFastMutex_Unlock(&m_storageMutex);
        return 0;
    }

    unsigned char* metadata = (unsigned char*)MEMAllocFromDefaultHeapEx((metadataStat.size + 0x3fU) & ~0x3fU, 64);
    int metadataSize = FSReadFile(&m_saveClient, &m_saveCommandBlock, metadata, 1, metadataStat.size, metadataFile, 0,
                                  FS_ERROR_FLAG_ALL);
    if (metadataSize != (int)metadataStat.size)
    {
        MEMFreeToDefaultHeap(save);
        MEMFreeToDefaultHeap(metadata);
        FSCloseFile(&m_saveClient, &m_saveCommandBlock, metadataFile, FS_ERROR_FLAG_ALL);
        m_saveState = C4JStorage::ESaveGame_CopyFailed;
        SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
        OSFastMutex_Unlock(&m_storageMutex);
        return 0;
    }
    FSCloseFile(&m_saveClient, &m_saveCommandBlock, metadataFile, FS_ERROR_FLAG_ALL);

    if (m_savesInfo->nandSize + GetFileNANDSize(saveSize) + GetFileNANDSize(metadataSize) > SAVE_DATA_QUOTA)
    {
        MEMFreeToDefaultHeap(save);
        MEMFreeToDefaultHeap(metadata);
        m_saveState = C4JStorage::ESaveGame_CopyFailedNoSpace;
        SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
        OSFastMutex_Unlock(&m_storageMutex);
        return 0;
    }

    CreateSaveUniqueName();
    FSFileHandle destinationFile;
    result = SAVEOpenFile(&m_saveClient, &m_saveCommandBlock, slot, m_saveUniqueFilename, "w", &destinationFile,
                          FS_ERROR_FLAG_ALL);
    if (result == 0)
    {
        result = FSWriteFile(&m_saveClient, &m_saveCommandBlock, save, 1, saveSize, destinationFile, 0,
                             FS_ERROR_FLAG_ALL);
        if (result != saveSize)
        {
            MEMFreeToDefaultHeap(save);
            MEMFreeToDefaultHeap(metadata);
            FSCloseFile(&m_saveClient, &m_saveCommandBlock, destinationFile, FS_ERROR_FLAG_ALL);
            m_saveState = result == FS_STATUS_STORAGE_FULL ? C4JStorage::ESaveGame_CopyFailedNoSpace
                                                           : C4JStorage::ESaveGame_CopyFailed;
            SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
            OSFastMutex_Unlock(&m_storageMutex);
            return 0;
        }

        FSCloseFile(&m_saveClient, &m_saveCommandBlock, destinationFile, FS_ERROR_FLAG_ALL);
        std::snprintf(metadataName, sizeof(metadataName), "%s.ext", m_saveUniqueFilename);
        result = SAVEOpenFile(&m_saveClient, &m_saveCommandBlock, slot, metadataName, "w", &destinationFile,
                              FS_ERROR_FLAG_ALL);
        if (result == 0)
        {
            result = FSWriteFile(&m_saveClient, &m_saveCommandBlock, metadata, 1, metadataSize, destinationFile, 0,
                                 FS_ERROR_FLAG_ALL);
            MEMFreeToDefaultHeap(save);
            MEMFreeToDefaultHeap(metadata);
            FSCloseFile(&m_saveClient, &m_saveCommandBlock, destinationFile, FS_ERROR_FLAG_ALL);
            if (result == metadataSize)
            {
                if (SAVEFlushQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL) == 0)
                {
                    OSFastMutex_Unlock(&m_storageMutex);
                    m_saveState = C4JStorage::ESaveGame_CopyComplete;
                    return 0;
                }
                SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
                OSFastMutex_Unlock(&m_storageMutex);
                m_saveState = C4JStorage::ESaveGame_CopyFailed;
                return 0;
            }
        }
        else
        {
            MEMFreeToDefaultHeap(save);
            MEMFreeToDefaultHeap(metadata);
        }
    }
    else
    {
        MEMFreeToDefaultHeap(save);
        MEMFreeToDefaultHeap(metadata);
    }

    m_saveState = result == FS_STATUS_STORAGE_FULL ? C4JStorage::ESaveGame_CopyFailedNoSpace
                                                   : C4JStorage::ESaveGame_CopyFailed;
    SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
    OSFastMutex_Unlock(&m_storageMutex);
    return 0;
}
int CStorage::_CopyGameThreadProc(int, void* storage)
{
    return ((CStorage*)storage)->CopyGameThreadProc();
}
C4JStorage::ESaveGameState CStorage::CopySaveData(SAVE_INFO* info, CopyCallback callback,
                                                  CopyProgressCallback progressCallback, void* context)
{
    m_copyCallback = callback;
    m_copyProgressCallback = progressCallback;
    m_copyCallbackContext = context;
    if (m_saveState != C4JStorage::ESaveGame_Idle)
        return C4JStorage::ESaveGame_Idle;
    SetSaveUniqueFilename(info->filename);
    std::memcpy(m_saveTitle, info->title, 0x100);
    m_saveState = C4JStorage::ESaveGame_Copy;
    unsigned char* stackTop = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE))
                              + STORAGE_THREAD_STACK_SIZE;
    bool created = C4JThreadImpl::OSCreateThread4J(&m_saveThreads[5], _CopyGameThreadProc, 0, this, stackTop,
                                                   STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_PRIORITY,
                                                   OS_THREAD_ATTRIB_AFFINITY_ANY);
    if (created)
    {
        OSResumeThread(&m_saveThreads[5]);
        return C4JStorage::ESaveGame_Copy;
    }
    m_saveState = C4JStorage::ESaveGame_Idle;
    return C4JStorage::ESaveGame_Idle;
}
unsigned int CStorage::RenameGameThreadProc()
{
    char metadataName[128];
    std::snprintf(metadataName, sizeof(metadataName), "%s.ext", m_savesInfo->saves[m_renameSaveIndex].filename);
    OSFastMutex_Lock(&m_storageMutex);
    unsigned char slot = nn::act::GetSlotNo();
    FSFileHandle file;
    int result = SAVEOpenFile(&m_saveClient, &m_saveCommandBlock, slot, metadataName, "r+", &file, FS_ERROR_FLAG_ALL);
    if (result == 0)
    {
        unsigned char* title = (unsigned char*)MEMAllocFromDefaultHeapEx(0x100, 64);
        std::memcpy(title, m_renameTitle, 0x100);
        result = FSWriteFile(&m_saveClient, &m_saveCommandBlock, title, 1, 0x100, file, 0, FS_ERROR_FLAG_ALL);
        FSCloseFile(&m_saveClient, &m_saveCommandBlock, file, FS_ERROR_FLAG_ALL);
        MEMFreeToDefaultHeap(title);
        if (result == 0x100 && SAVEFlushQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL) == 0)
        {
            OSFastMutex_Unlock(&m_storageMutex);
            std::memcpy(m_savesInfo->saves[m_renameSaveIndex].title, m_renameTitle, 0x100);
            m_saveState = C4JStorage::ESaveGame_RenameComplete;
            return 0;
        }
    }
    m_saveState = C4JStorage::ESaveGame_RenameFailed;
    SAVERollbackQuota(&m_saveClient, &m_saveCommandBlock, slot, FS_ERROR_FLAG_ALL);
    OSFastMutex_Unlock(&m_storageMutex);
    return 0;
}
int CStorage::_RenameGameThreadProc(int, void* storage)
{
    return ((CStorage*)storage)->RenameGameThreadProc();
}
C4JStorage::ESaveGameState CStorage::RenameSaveData(int index, wchar_t* title, SaveCallback callback, void* context)
{
    m_renameCallbackContext = context;
    m_renameCallback = callback;
    m_renameSaveIndex = index;
    std::memcpy(m_renameTitle, title, 0x100);
    if (m_saveState != C4JStorage::ESaveGame_Idle)
        return C4JStorage::ESaveGame_Idle;
    m_saveState = C4JStorage::ESaveGame_Rename;
    unsigned char* stackTop = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE))
                              + STORAGE_THREAD_STACK_SIZE;
    bool created = C4JThreadImpl::OSCreateThread4J(&m_saveThreads[4], _RenameGameThreadProc, 0, this, stackTop,
                                                   STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_PRIORITY,
                                                   OS_THREAD_ATTRIB_AFFINITY_ANY);
    if (created)
    {
        OSResumeThread(&m_saveThreads[4]);
        return C4JStorage::ESaveGame_Rename;
    }
    m_saveState = C4JStorage::ESaveGame_Idle;
    return C4JStorage::ESaveGame_Idle;
}
void CStorage::GetSaveImage(unsigned char**, int*)
{
}
void CStorage::GetSaveThumbnail(unsigned char**, int*)
{
}
void CStorage::InitSaveGame(unsigned int, const wchar_t*, const char*, int, bool* exists)
{
    SAVEInit();
    m_saveState = C4JStorage::ESaveGame_Idle;
    std::memset(m_saveUniqueFilename, 0, 32);
    std::memset(m_saveTitle, 0, 0x100);
    std::memset(m_gameSaveFolderTitle, 0, 0x100);
    std::memset(m_saveCacheFolderTitle, 0, 0x100);
    std::memset(m_optionsFolderTitle, 0, 0x100);
    std::memset(m_gameSaveFolderPrefix, 0, 11);

    m_loadCallback = NULL;
    m_savesInfoCallback = NULL;
    m_maxSaves = 99;
    m_saveCallbackContext = NULL;
    m_savesInfo = NULL;
    m_saveImageSize = 0;
    m_saveSize = 0;
    m_copyCallbackContext = NULL;
    m_renameCallback = NULL;
    m_saveThumbnail = NULL;
    m_incompleteReason = 0;
    m_deleteCallback = NULL;
    m_savesInfoState = 0;
    m_saveCallback = NULL;
    m_copyProgressCallback = NULL;
    m_deleteCallbackContext = NULL;
    m_saveData = NULL;
    m_saveImage = NULL;
    m_copyCallback = NULL;
    m_savesInfoContext = NULL;
    m_savesInfoAvailable = false;
    m_incompleteSaveCallback = NULL;
    m_saveThumbnailSize = 0;
    m_loadCallbackContext = NULL;
    m_saveDisabled = false;
    m_incompleteSaveContext = NULL;
    m_renameCallbackContext = NULL;

    FSInitCmdBlock(&m_saveCommandBlock);
    FSInitCmdBlock(&m_saveDirectoryCommandBlock);
    FSAddClient(&m_saveClient, FS_ERROR_FLAG_ALL);

    StateChangeNotification notification = {stateChangeCallback, NULL, NULL};
    FSSetStateChangeNotification(&m_saveClient, &notification);

    unsigned char slot = nn::act::GetSlotNo();
    int result = SAVEInitSaveDir(slot);
    if (exists != 0)
        *exists = result == -12;
}
void CStorage::SetDefaultImages(unsigned char* image, unsigned int imageSize, unsigned char* thumbnail,
                                unsigned int thumbnailSize)
{
    m_defaultImageSize = imageSize;
    m_defaultImage = (unsigned char*)std::malloc(imageSize);
    std::memcpy(m_defaultImage, image, imageSize);
    m_defaultThumbnailSize = thumbnailSize;
    m_defaultThumbnail = (unsigned char*)std::malloc(thumbnailSize);
    std::memcpy(m_defaultThumbnail, thumbnail, thumbnailSize);
}
void CStorage::JoinWorldSaveThread()
{
    if (m_worldSaveStack != NULL)
    {
        OSJoinThread(&m_saveThreads[0], NULL);
        MEMFreeToDefaultHeap(m_worldSaveStack);
    }
    m_worldSaveStack = NULL;
}

void CStorage::TickSaveGame()
{
    C4JStorage::ESaveGameState state = m_saveState;

    if (state == C4JStorage::ESaveGame_SaveComplete)
    {
        JoinWorldSaveThread();
        m_saveState = C4JStorage::ESaveGame_Idle;
        state = C4JStorage::ESaveGame_Idle;

        if (m_saveCallback != NULL)
        {
            m_saveCallback(m_saveCallbackContext, true);
            state = m_saveState;
        }
    }
    else if (state == C4JStorage::ESaveGame_SaveFailed || state == C4JStorage::ESaveGame_SaveCancelled)
    {
        if (state == C4JStorage::ESaveGame_SaveFailed)
        {
            JoinWorldSaveThread();
        }

        if (m_saveCallback != NULL)
        {
            m_saveCallback(m_saveCallbackContext, false);
        }

        m_saveState = C4JStorage::ESaveGame_Idle;
        state = C4JStorage::ESaveGame_Idle;
    }

    if (state == C4JStorage::ESaveGame_LoadComplete || state == C4JStorage::ESaveGame_LoadFailed)
    {
        if (m_worldLoadStack != NULL)
        {
            OSJoinThread(&m_saveThreads[1], NULL);
            MEMFreeToDefaultHeap(m_worldLoadStack);
            m_worldLoadStack = NULL;
        }

        if (m_loadCallback != NULL)
        {
            m_loadCallback(m_loadCallbackContext, state == C4JStorage::ESaveGame_LoadFailed, true);
        }

        m_saveState = C4JStorage::ESaveGame_Idle;
        state = C4JStorage::ESaveGame_Idle;
    }

    if (m_savesInfoState == 2)
    {
        OSJoinThread(&m_saveThreads[2], NULL);
        m_savesInfoAvailable = true;

        if (m_savesInfoCallback != NULL)
        {
            m_savesInfoCallback(m_saveCallbackContext, m_savesInfo, true);
        }

        state = m_saveState;
        m_savesInfoState = 0;
    }

    if (state == C4JStorage::ESaveGame_DeleteComplete || state == C4JStorage::ESaveGame_DeleteFailed)
    {
        OSJoinThread(&m_saveThreads[3], NULL);

        if (state == C4JStorage::ESaveGame_DeleteComplete)
        {
            int index = (int)(m_selectedSave - m_savesInfo->saves);
            for (int i = index; i < m_savesInfo->count - 1; ++i)
            {
                m_savesInfo->saves[i] = m_savesInfo->saves[i + 1];
            }
            --m_savesInfo->count;
        }

        if (m_deleteCallback != NULL)
        {
            m_deleteCallback(m_deleteCallbackContext, true);
        }

        m_saveState = m_previousSaveState;
        state = m_saveState;
    }

    if (state == C4JStorage::ESaveGame_RenameComplete || state == C4JStorage::ESaveGame_RenameFailed)
    {
        OSJoinThread(&m_saveThreads[4], NULL);

        if (m_renameCallback != NULL)
        {
            m_renameCallback(m_renameCallbackContext, true);
            m_saveState = C4JStorage::ESaveGame_Idle;
            return;
        }
    }
    else if (state == C4JStorage::ESaveGame_CopyComplete)
    {
        OSJoinThread(&m_saveThreads[5], NULL);

        if (m_copyCallback != NULL)
        {
            m_copyCallback(m_copyCallbackContext, true, m_saveState);
            m_saveState = C4JStorage::ESaveGame_Idle;
            return;
        }
    }
    else if (state >= C4JStorage::ESaveGame_CopyFailed && state <= C4JStorage::ESaveGame_CopyFailedOther)
    {
        OSJoinThread(&m_saveThreads[5], NULL);

        if (m_copyCallback != NULL)
        {
            m_copyCallback(m_copyCallbackContext, false, m_saveState);
            m_saveState = C4JStorage::ESaveGame_Idle;
            return;
        }
    }
    else
    {
        if (state != C4JStorage::ESaveGame_SaveIncomplete)
        {
            return;
        }

        JoinWorldSaveThread();
        if (m_incompleteSaveCallback != NULL)
        {
            m_saveState = C4JStorage::ESaveGame_SaveIncompleteWaiting;
            m_incompleteSaveCallback(m_incompleteSaveContext, (C4JStorage::ESaveIncompleteType)m_incompleteReason);
            return;
        }

        if (m_saveCallback != NULL)
        {
            m_saveCallback(m_saveCallbackContext, false);
        }
    }

    m_saveState = C4JStorage::ESaveGame_Idle;
}
void CStorage::SetOpenDirFn(DirectoryOpenCallback callback)
{
    m_openDir = callback;
}
void CStorage::SetReadDirFn(DirectoryReadCallback callback)
{
    m_readDir = callback;
}
void CStorage::SetCloseDirFn(DirectoryCloseCallback callback)
{
    m_closeDir = callback;
}
void CStorage::SetDLCPackageRoot(const char* root)
{
    std::strcpy(m_defaultDLCMountName, root);
}
void CStorage::AddInstalled(CONTENT_DATA& content)
{
    m_installedContent.push_back(content);
}
static bool IsPackFile(const char* name)
{
    const size_t length = std::strlen(name);
    return length >= 4 && strcasecmp(name + length - 4, ".pck") == 0;
}

void CStorage::AddPack(const char* path, unsigned char source, const char* label)
{
    if (IsOriginalCandyPackPath(path))
        return;

    const char* slash = std::strrchr(path, '/');
    CONTENT_DATA content;
    const char* name = slash == NULL ? path : slash + 1;
    if (label != NULL && std::strlen(label) < sizeof(content.name))
        name = label;
    std::memset(&content, 0, sizeof(content));
    if (std::strlen(name) >= sizeof(content.name) || std::strlen(path) >= sizeof(content.path))
        return;
    content.source = source;
    std::strcpy(content.name, name);
    std::strcpy(content.path, path);
    content.index = -1;
    AddInstalled(content);
}

void CStorage::EnumeratePacksFolder(const char* root)
{
    if (root[0] == '\0' || !m_openDir(root, &m_dlcDirectory))
        return;
    std::vector<std::string> names;
    while (m_readDir(&m_dlcDirectory, &m_dlcDirectoryEntry))
    {
        const bool directory = (m_dlcDirectoryEntry.info.flags & FS_STAT_DIRECTORY) != 0;
        if (std::strcmp(m_dlcDirectoryEntry.name, ".") == 0 || std::strcmp(m_dlcDirectoryEntry.name, "..") == 0)
            continue;
        if (directory || IsPackFile(m_dlcDirectoryEntry.name))
            names.push_back(m_dlcDirectoryEntry.name);
    }
    m_closeDir(&m_dlcDirectory);
    std::sort(names.begin(), names.end());
    for (size_t index = 0; index < names.size(); ++index)
        AddPack((std::string(root) + "/" + names[index]).c_str(), EPackSource_PacksFolder);
}

unsigned int CStorage::EnumerateLocalDLCPackages()
{
    m_installedContent.clear();
    for (unsigned int index = 0; index < BUILT_IN_PACK_COUNT; ++index)
        AddPack(BUILT_IN_PACKS[index], EPackSource_BuiltIn);
    EnumeratePacksFolder("/vol/content/packs");
    EnumeratePacksFolder(WiiUPacksFolder());
    return 1;
}
int CStorage::GetInstalledDLC(int, InstalledDLCCallback callback, void* context)
{
    if (m_dlcState != 0)
        return 5;
    m_installedCallback = callback;
    m_installedContext = context;
    if (EnumerateLocalDLCPackages() != 0)
    {
        m_dlcState = 1;
        return 5;
    }
    return 1;
}
int CStorage::GetDLC(unsigned int index)
{
    return (int)(uintptr_t)(&m_installedContent[0] + index);
}
void CStorage::MountInstalledDLC_thread()
{
    CONTENT_DATA& content = m_installedContent[m_mountedDLCIndex];
    DebugPrintf("m_mountedDrives.push_back %s\n", content.path);
    m_mountedDrives.push_back(DriveMapping(m_dlcMountName, content.path));
    m_dlcMountState = 1;
}
int CStorage::MountInstalledDLC_threadEntry(int, void* storage)
{
    CStorage* self = (CStorage*)storage;
    self->MountInstalledDLC_thread();
    OSExitThread(0);
    return 0;
}
int CStorage::MountInstalledDLC(int, unsigned int index, DLCMountCallback callback, void* context,
                                const char* mountName)
{
    if (m_dlcMountState != 0)
        return 0x3e5;
    m_dlcMountCallback = callback;
    m_dlcMountContext = context;
    m_dlcMountName = mountName == NULL ? m_defaultDLCMountName : mountName;
    m_mountedDLCIndex = index;
    unsigned char* stackTop = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE))
                              + STORAGE_THREAD_STACK_SIZE;
    bool created = C4JThreadImpl::OSCreateThread4J(&m_dlcThread, MountInstalledDLC_threadEntry, 0, this, stackTop,
                                                   STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_PRIORITY,
                                                   OS_THREAD_ATTRIB_AFFINITY_ANY);
    if (created)
    {
        OSResumeThread(&m_dlcThread);
        return 0x3e5;
    }
    return 0;
}
int CStorage::UnmountInstalledDLC(const char* drive)
{
    const char* name = drive == NULL ? m_defaultDLCMountName : drive;
    std::vector<DriveMapping>::iterator mapping = m_mountedDrives.begin();
    while (mapping != m_mountedDrives.end())
    {
        if (mapping->drive == name)
        {
            m_mountedDrives.erase(mapping);
            return 0;
        }
        ++mapping;
    }
    return 0;
}
int CStorage::GetMountedDLCFileList(const char*, std::vector<std::string>& files)
{
    CONTENT_DATA& content = m_installedContent[m_mountedDLCIndex];
    if (IsPackFile(content.path) && content.source != EPackSource_BuiltIn)
    {
        files.push_back(content.path);
        return 0;
    }
    if (!m_openDir(content.path, &m_dlcDirectory))
    {
        DebugPrintf("Error reading directory %s\n", content.path);
        return 0;
    }
    while (m_readDir(&m_dlcDirectory, &m_dlcDirectoryEntry))
        if ((m_dlcDirectoryEntry.info.flags & 0x80000000U) == 0
            && strcasecmp(m_dlcDirectoryEntry.name, "ProductID.txt") != 0)
        {
            std::string path = std::string(content.path) + "/" + m_dlcDirectoryEntry.name;
            DebugPrintf("In %s found %s\n", content.path, m_dlcDirectoryEntry.name);
            files.push_back(path);
        }
    DebugPrintf("Finished finding files in %s\n", content.path);
    m_closeDir(&m_dlcDirectory);
    return 0;
}
int CStorage::GetMountedDLCIndex()
{
    return (int)m_mountedDLCIndex;
}
std::string CStorage::GetMountedPath(std::string path)
{
    for (std::string::size_type position = 0; position < path.size(); ++position)
    {
        if (path[position] == '/' || path[position] == '\\')
            return std::string();
        if (path[position] == ':')
        {
            std::string drive = path.substr(0, position);
            for (std::vector<DriveMapping>::iterator mapping = m_mountedDrives.begin();
                 mapping != m_mountedDrives.end(); ++mapping)
            {
                if (mapping->drive == drive)
                    return mapping->path + path.substr(position + 1);
            }
            break;
        }
    }
    return std::string();
}
std::string CStorage::GetPacksFolder()
{
    return WiiUPacksFolder();
}
std::string CStorage::GetPackCacheFolder()
{
    const std::string packs = WiiUPacksFolder();
    if (packs.size() < 5)
        return std::string();
    return packs.substr(0, packs.size() - 5) + "packcache";
}
int CStorage::AddInstalledPack(const char* path, const char* name)
{
    const size_t count = m_installedContent.size();
    AddPack(path, EPackSource_Server, name);
    return m_installedContent.size() > count ? static_cast<int>(count) : -1;
}
void CStorage::ForgetServerPacks()
{
    std::vector<CONTENT_DATA>::iterator content = m_installedContent.begin();
    while (content != m_installedContent.end())
    {
        if (content->source == EPackSource_Server)
            content = m_installedContent.erase(content);
        else
            ++content;
    }
}
bool CStorage::ListFiles(const std::string& root, std::vector<std::string>& paths,
                         std::vector<unsigned long long>& sizes)
{
    return WiiUListFiles(root.c_str(), paths, sizes);
}
bool CStorage::DeletePath(const std::string& path)
{
    return WiiURemoveAll(path.c_str());
}
bool CStorage::RenamePath(const std::string& from, const std::string& to)
{
    return WiiURename(from.c_str(), to.c_str());
}
bool CStorage::CreateDirectories(const std::string& path)
{
    return WiiUCreateDirectories(path.c_str());
}
void CStorage::DLCOnCreate()
{
    m_dlcState = 0;
    m_dlcResult = 0;
    m_dlcMountState = 0;
    m_dlcMountNameData = 0;
}
void CStorage::TickDLC()
{
    if (m_dlcState == 1)
    {
        m_dlcState = 0;
        int count = m_installedContent.empty() ? 0 : (int)m_installedContent.size();
        m_installedCallback(m_installedContext, count, 0);
    }
    if (m_dlcMountState == 1)
    {
        m_dlcMountState = 0;
        OSJoinThread(&m_dlcThread, NULL);
        m_dlcMountCallback(m_dlcMountContext, 0, 0, m_dlcMountResult);
    }
}
void CStorage::InitialiseGenericData()
{
    m_genericState = 0;
    m_genericLoadedData = NULL;
    m_genericContext = NULL;
    m_genericWriteData = NULL;
    m_genericCallback = NULL;
    m_genericDataSize = 0;
    FSInitCmdBlock(&m_genericCommandBlock);
    FSAddClient(&m_genericClient, FS_ERROR_FLAG_ALL);
}
int CStorage::ReadFromGenericData(int slot, const std::wstring& name, void** data, unsigned int* size,
                                  GenericDataCallback callback, void* context)
{
    if (slot != -1 && data != NULL && size != NULL && m_genericState == 0)
    {
        m_genericFilename.assign(name);
        m_genericReadSize = size;
        m_genericContext = context;
        m_genericState = 7;
        m_genericSlot = slot;
        m_genericReadData = data;
        m_genericCallback = callback;
        return 1;
    }
    return 0;
}
int CStorage::WriteToGenericData(int slot, const std::wstring& name, void* data, unsigned int size,
                                 GenericDataCallback callback, void* context)
{
    if (slot != -1 && data != NULL && size != 0 && m_genericState == 0)
    {
        m_genericFilename = name;
        m_genericWriteData = data;
        m_genericDataSize = size;
        DebugPrintf("Writing data of size %d at 0x%016llx", size, data);
        DebugPrintf("Writing data of size %d at 0x%016llx", size, data);
        m_genericCallback = callback;
        m_genericSlot = slot;
        m_genericState = 1;
        m_genericContext = context;
        return 1;
    }
    return 0;
}
void CStorage::DeleteGenericData(int, const std::wstring&)
{
}
char* CStorage::wstringtochararray(const std::wstring& value)
{
    char* buffer = s_wideStringBuffer;
    std::wstring::size_type length = value.size();
    for (std::wstring::size_type index = 0; index < length; ++index)
        buffer[index] = static_cast<char>(value[index]);
    buffer[length] = 0;
    return buffer;
}
unsigned int CStorage::LoadGenericDataThreadProc(int slot)
{
    OSFastMutex_Lock(&m_storageMutex);
    if (gProfileInstance->IsSignedIn(slot) && !gProfileInstance->IsGuest(slot))
    {
        gProfileInstance->EnterInitSaveDirCS();
        unsigned char quadrant;
        if (gProfileInstance->initSaveDirectoryForQuadrant(slot, &quadrant))
        {
            FSFileHandle handle;
            int result = SAVEOpenFile(&m_genericClient, &m_genericCommandBlock, quadrant,
                                      wstringtochararray(m_genericFilename), "r", &handle, FS_ERROR_FLAG_ALL);
            FSStat stat;
            if (result == 0
                && FSGetStatFile(&m_genericClient, &m_genericCommandBlock, handle, &stat, FS_ERROR_FLAG_ALL) == 0)
            {
                m_genericLoadedSize = stat.size;
                m_genericLoadedData = (unsigned char*)memalign(64, (m_genericLoadedSize + 0x3fU) & ~0x3fU);
                if (FSReadFile(&m_genericClient, &m_genericCommandBlock, m_genericLoadedData, 1, m_genericLoadedSize,
                               handle, 0, FS_ERROR_FLAG_ALL)
                    == (int)m_genericLoadedSize)
                {
                    FSCloseFile(&m_genericClient, &m_genericCommandBlock, handle, FS_ERROR_FLAG_ALL);
                    m_genericState = 9;
                    gProfileInstance->LeaveInitSaveDirCS();
                    OSFastMutex_Unlock(&m_storageMutex);
                    return 0;
                }
            }
            gProfileInstance->LeaveInitSaveDirCS();
            m_genericState = 10;
            return 0;
        }
    }
    m_genericState = 10;
    OSFastMutex_Unlock(&m_storageMutex);
    return 0;
}
int CStorage::_LoadGenericDataThreadProc(int slot, void*)
{
    s_storage->LoadGenericDataThreadProc(slot);
    return 0;
}
unsigned int CStorage::SaveGenericDataThreadProc(int slot)
{
    OSFastMutex_Lock(&m_storageMutex);
    if (gProfileInstance->IsSignedIn(slot) && !gProfileInstance->IsGuest(slot))
    {
        gProfileInstance->EnterInitSaveDirCS();
        unsigned char quadrant;
        if (gProfileInstance->initSaveDirectoryForQuadrant(slot, &quadrant))
        {
            FSFileHandle handle;
            int result = SAVEOpenFile(&m_genericClient, &m_genericCommandBlock, quadrant,
                                      wstringtochararray(m_genericFilename), "w", &handle, FS_ERROR_FLAG_ALL);
            if (result != 0)
            {
                SAVERollbackQuota(&m_genericClient, &m_genericCommandBlock, quadrant, FS_ERROR_FLAG_ALL);
                gProfileInstance->LeaveInitSaveDirCS();
                m_genericState = result == -12 ? 6 : 4;
                OSFastMutex_Unlock(&m_storageMutex);
                return 0;
            }
            unsigned char* alignedData = (unsigned char*)memalign(64, (m_genericDataSize + 0x3fU) & ~0x3fU);
            std::memcpy(alignedData, m_genericWriteData, m_genericDataSize);
            result = FSWriteFile(&m_genericClient, &m_genericCommandBlock, alignedData, 1, m_genericDataSize, handle, 0,
                                 FS_ERROR_FLAG_ALL);
            std::free(alignedData);
            FSCloseFile(&m_genericClient, &m_genericCommandBlock, handle, FS_ERROR_FLAG_ALL);
            if (result == (int)m_genericDataSize)
            {
                if (SAVEFlushQuota(&m_genericClient, &m_genericCommandBlock, quadrant, FS_ERROR_FLAG_ALL) == 0)
                {
                    m_genericState = 3;
                    gProfileInstance->LeaveInitSaveDirCS();
                    OSFastMutex_Unlock(&m_storageMutex);
                    return 0;
                }
                SAVERollbackQuota(&m_genericClient, &m_genericCommandBlock, quadrant, FS_ERROR_FLAG_ALL);
                m_genericState = 4;
            }
            else
            {
                SAVERollbackQuota(&m_genericClient, &m_genericCommandBlock, quadrant, FS_ERROR_FLAG_ALL);
                m_genericState = result == -12 ? 6 : 4;
            }
            gProfileInstance->LeaveInitSaveDirCS();
            OSFastMutex_Unlock(&m_storageMutex);
            return 0;
        }
    }
    m_genericState = 4;
    OSFastMutex_Unlock(&m_storageMutex);
    return 0;
}
int CStorage::_SaveGenericDataThreadProc(int slot, void*)
{
    s_storage->SaveGenericDataThreadProc(slot);
    return 0;
}
void CStorage::GenericDataTick()
{
    unsigned char* stack;
    switch (m_genericState)
    {
    case 0:
    case 2:
    case 8:
        break;
    case 1:
        m_genericState = 2;
        stack = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE));
        if (!C4JThreadImpl::OSCreateThread4J(&m_genericThread, _SaveGenericDataThreadProc, m_genericSlot, this,
                                             stack + STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_STACK_SIZE,
                                             STORAGE_THREAD_PRIORITY, OS_THREAD_ATTRIB_AFFINITY_ANY))
        {
            m_genericState = 5;
            return;
        }
        OSResumeThread(&m_genericThread);
        return;
    case 3:
        OSJoinThread(&m_genericThread, NULL);
        m_genericState = 0;
        m_genericWriteData = NULL;
        if (m_genericCallback != NULL)
            m_genericCallback(m_genericContext, m_genericSlot, (C4JStorage::eGeneralData_Callback_Status)3, 0);
        return;
    case 4:
        OSJoinThread(&m_genericThread, NULL);
    case 5:
        m_genericState = 0;
        m_genericWriteData = NULL;
        if (m_genericCallback != NULL)
            m_genericCallback(m_genericContext, m_genericSlot, (C4JStorage::eGeneralData_Callback_Status)4, 0);
        return;
    case 6:
        OSJoinThread(&m_genericThread, NULL);
        m_genericState = 0;
        m_genericWriteData = NULL;
        if (m_genericCallback != NULL)
            m_genericCallback(m_genericContext, m_genericSlot, (C4JStorage::eGeneralData_Callback_Status)5, 0);
        return;
    case 7:
        m_genericState = 8;
        stack = static_cast<unsigned char*>(MEMAllocFromDefaultHeap(STORAGE_THREAD_STACK_SIZE));
        if (!C4JThreadImpl::OSCreateThread4J(&m_genericThread, _LoadGenericDataThreadProc, m_genericSlot, this,
                                             stack + STORAGE_THREAD_STACK_SIZE, STORAGE_THREAD_STACK_SIZE,
                                             STORAGE_THREAD_PRIORITY, OS_THREAD_ATTRIB_AFFINITY_ANY))
        {
            m_genericState = 11;
            return;
        }
        OSResumeThread(&m_genericThread);
        return;
    case 9:
        OSJoinThread(&m_genericThread, NULL);
        *m_genericReadSize = m_genericLoadedSize;
        *m_genericReadData = m_genericLoadedData;
        m_genericState = 0;
        m_genericCallback(m_genericContext, m_genericSlot, C4JStorage::eGeneralData_Callback_StatusValue, 0);
        m_genericLoadedData = NULL;
        return;
    case 10:
        OSJoinThread(&m_genericThread, NULL);
    case 11:
        *m_genericReadSize = 0;
        *m_genericReadData = NULL;
        m_genericState = 0;
        m_genericCallback(m_genericContext, m_genericSlot, (C4JStorage::eGeneralData_Callback_Status)1, 0);
        if (m_genericLoadedData != NULL)
        {
            std::free(m_genericLoadedData);
            m_genericLoadedData = NULL;
        }
        break;
    }
}
