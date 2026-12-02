// Native Windows launcher. Qt/OpenSSL stay beside the real executable.
#include <windows.h>
#include <string>

// Preserve the raw argument suffix instead of re-quoting individual arguments.
// Windows treats argv[0] specially; executable paths cannot contain quotes.
static const wchar_t *argument_suffix(const wchar_t *command)
{
    while (*command == L' ' || *command == L'\t')
        ++command;
    bool quoted = false;
    while (*command)
    {
        if (*command == L'"')
            quoted = !quoted;
        else if (!quoted && (*command == L' ' || *command == L'\t'))
            break;
        ++command;
    }
    return command;
}

static int launch_error(const wchar_t *message, DWORD code)
{
    const std::wstring text = std::wstring(message) + L"\nWindows error: " + std::to_wstring(code);
    MessageBoxW(nullptr, text.c_str(), L"FastECU", MB_OK | MB_ICONERROR);
    return 1;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    wchar_t filename[32768];
    const DWORD length = GetModuleFileNameW(nullptr, filename, static_cast<DWORD>(sizeof(filename) / sizeof(filename[0])));
    if (!length || length >= sizeof(filename) / sizeof(filename[0]))
        return launch_error(L"Cannot resolve FastECU launcher path.", length ? ERROR_INSUFFICIENT_BUFFER : GetLastError());

    std::wstring directory(filename, length);
    const auto slash = directory.find_last_of(L"\\/");
    if (slash == std::wstring::npos)
        return launch_error(L"Invalid FastECU launcher path.", ERROR_INVALID_NAME);
    directory.resize(slash + 1);
    directory += L"runtime";
    const std::wstring app = directory + L"\\FastECU.exe";
    std::wstring command = L"\"" + app + L"\"" + argument_suffix(GetCommandLineW());

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(app.c_str(), &command[0], nullptr, nullptr, FALSE, 0,
                        nullptr, directory.c_str(), &startup, &process))
        return launch_error(L"Cannot start runtime\\FastECU.exe. Keep the distribution folder intact.", GetLastError());

    CloseHandle(process.hThread);
    // Keep the launcher alive so process supervision and exit codes still work.
    const DWORD wait = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exitCode = 1;
    if (wait == WAIT_OBJECT_0)
        GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    return static_cast<int>(exitCode);
}
