#ifndef PLATFORM_SWITCH_SAVE_FILE_HPP
#define PLATFORM_SWITCH_SAVE_FILE_HPP

#include <filesystem>
#if LCE_PLATFORM_SWITCH
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

inline std::filesystem::path SwitchReadableSaveFile(const std::filesystem::path& path)
{
    std::error_code error;
    if (!std::filesystem::exists(path, error) && !error)
        return path.string() + ".bak";
    return path;
}

inline void SwitchPublishSaveFile(const std::filesystem::path& temporary, const std::filesystem::path& path,
                                  std::error_code& error)
{
    namespace fs = std::filesystem;
#if LCE_PLATFORM_SWITCH
    const int file = open(temporary.c_str(), O_WRONLY);
    if (file < 0)
    {
        error.assign(errno, std::generic_category());
        return;
    }
    const int flushError = fsync(file) == 0 ? 0 : errno;
    const int closeError = close(file) == 0 ? 0 : errno;
    if (flushError || closeError)
    {
        error.assign(flushError ? flushError : closeError, std::generic_category());
        return;
    }
#endif
    const auto backup = path.string() + ".bak";
    const bool hadFile = fs::is_regular_file(path, error);
    if (error == std::errc::no_such_file_or_directory)
        error.clear();
    if (error)
        return;
    if (hadFile)
    {
        fs::remove(backup, error);
        if (error)
            return;
        fs::rename(path, backup, error);
        if (error)
            return;
    }

    fs::rename(temporary, path, error);
    std::error_code cleanup;
    if (!error)
        fs::remove(backup, cleanup);
    else if (hadFile)
        fs::rename(backup, path, cleanup);
}

#endif
