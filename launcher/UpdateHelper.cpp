#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <cwchar>
#include <cstdio>
#include <stdexcept>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QProcess>

#include "PartialUpdate.hpp"

namespace
{
void ShowError(const wchar_t* message, DWORD code)
{
    wchar_t text[320];
    swprintf_s(text, L"%ls (Windows error %lu).", message, code);
    MessageBoxW(nullptr, text, L"LCEReborn Live update", MB_OK | MB_ICONERROR);
}

bool Launch(const wchar_t* file, const wchar_t* arguments, HANDLE* process)
{
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpVerb = L"open";
    info.lpFile = file;
    info.lpParameters = arguments;
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info))
        return false;
    *process = info.hProcess;
    return true;
}

int RunPartial(const QStringList& args)
{
    const QString operation = args.value(1);
    const bool local = operation == "--apply-local" || operation == "--recover-local";
    const bool recoverOnly = operation == "--recover" || operation == "--recover-local";
    const bool portable = operation == "--portable";
    if (args.size() != (recoverOnly ? 4 : portable ? 7 : 8))
        return 1;
    const QString root = QFileInfo(args[2]).canonicalFilePath();
    const DWORD pid = args[3].toUInt();
    if (root.isEmpty() || !QFileInfo(root).isDir() || (!local && !pid))
        return 1;
    if (pid)
    {
        HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (parent)
        {
            const DWORD waited = WaitForSingleObject(parent, 60000);
            CloseHandle(parent);
            if (waited != WAIT_OBJECT_0)
                return 1;
        }
    }
    int result = 0;
    {
        QLockFile lock(QDir(root).filePath("launcher-instance.lock"));
        lock.setStaleLockTime(0);
        try
        {
            if (!lock.tryLock())
                throw std::runtime_error("An instance of the launcher or updater is still running.");
            PartialUpdate::VerifyProcessesClosed(root);
            PartialUpdate::Recover(root);
            if (portable)
                PartialUpdate::ApplyPortable(root, args[6], args[4].toLatin1(), args[5]);
            else if (!recoverOnly)
            {
                const QByteArray hash = args[4].toLatin1(), from = args[5].toLatin1(), to = args[6].toLatin1();
                if (!PartialUpdate::ValidHash(hash) || !PartialUpdate::ValidHash(from) || !PartialUpdate::ValidHash(to))
                    throw std::runtime_error("Invalid update SHA-256.");
                PartialUpdate::Apply(root, args[7], hash, from, to);
            }
        }
        catch (const std::exception& failure)
        {
            result = 1;
            if (local)
                std::fprintf(stderr, "%s\n", failure.what());
            else
                MessageBoxW(nullptr, reinterpret_cast<LPCWSTR>(QString::fromUtf8(failure.what()).utf16()),
                            L"LCEReborn Live update", MB_OK | MB_ICONERROR);
        }
    }
    if (!local)
    {
        if (!recoverOnly)
        {
            const QFileInfo temporary(args.last());
            if (temporary.canonicalPath() == QFileInfo(QDir::tempPath()).canonicalFilePath()
                && (portable ? temporary.fileName().startsWith("LCEFull-") && temporary.suffix() == "archive"
                             : temporary.fileName().startsWith("LCEUpdate-") && temporary.suffix() == "lcepatch"))
                QFile::remove(args.last());
        }
        if (!QFileInfo::exists(QDir(root).filePath(PartialUpdate::JournalName)))
            QProcess::startDetached(QDir(root).filePath("LCERebornLauncher.exe"), {}, root);
    }
    return result;
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (args && count > 1 && (wcscmp(args[1], L"--partial") == 0 || wcscmp(args[1], L"--recover") == 0
                            || wcscmp(args[1], L"--portable") == 0
                            || wcscmp(args[1], L"--apply-local") == 0 || wcscmp(args[1], L"--recover-local") == 0))
    {
        QStringList values;
        for (int i = 0; i < count; ++i)
            values.append(QString::fromWCharArray(args[i]));
        LocalFree(args);
        int argc = 1;
        char program[] = "LCERebornUpdateHelper";
        char* argv[] = {program, nullptr};
        QCoreApplication app(argc, argv);
        return RunPartial(values);
    }
    if (!args || count != 4)
    {
        if (args) LocalFree(args);
        return 1;
    }
    const wchar_t* installer = args[1];
    const wchar_t* launcher = args[2];
    const DWORD parentPid = wcstoul(args[3], nullptr, 10);
    if (!parentPid || GetFileAttributesW(installer) == INVALID_FILE_ATTRIBUTES)
    {
        LocalFree(args);
        return 1;
    }

    // The installer must not replace the launcher while that process is alive.
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
    if (parent)
    {
        const DWORD wait = WaitForSingleObject(parent, 60000);
        CloseHandle(parent);
        if (wait != WAIT_OBJECT_0)
        {
            ShowError(L"The launcher did not close before updating", wait);
            LocalFree(args);
            return 1;
        }
    }

    HANDLE setup = nullptr;
    DWORD error = ERROR_SUCCESS;
    for (int attempt = 0; attempt < 20; ++attempt)
    {
        if (Launch(installer, L"/SILENT /NORESTART", &setup))
            break;
        error = GetLastError();
        if (error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION)
            break;
        Sleep(500);
    }
    if (!setup)
    {
        ShowError(L"Windows could not start the installer", error);
        LocalFree(args);
        return 1;
    }

    WaitForSingleObject(setup, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(setup, &exitCode);
    CloseHandle(setup);
    if (exitCode != 0)
        ShowError(L"The installer did not finish successfully", exitCode);

    HANDLE restarted = nullptr;
    if (!Launch(launcher, nullptr, &restarted))
        ShowError(L"Windows could not reopen the launcher", GetLastError());
    if (restarted) CloseHandle(restarted);
    DeleteFileW(installer);
    LocalFree(args);
    return exitCode == 0 ? 0 : 1;
}
