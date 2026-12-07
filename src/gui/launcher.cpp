// Windows launcher: the packaged window and its Qt runtime live in "runtime\" beside this program, so
// the folder people open holds a single "Nitro Sound Studio.exe". Starts runtime\Nitro Sound Studio.exe with the
// same arguments, waits for it and returns its exit code.
#include <windows.h>
#include <wchar.h>

static const wchar_t *afterProgramName(const wchar_t *cmd)
{
    if (*cmd == L'"') {
        for (++cmd; *cmd && *cmd != L'"'; ++cmd) {}
        if (*cmd)
            ++cmd;
    } else {
        for (; *cmd && *cmd != L' ' && *cmd != L'\t'; ++cmd) {}
    }
    return cmd;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show)
{
    (void)inst; (void)prev; (void)args; (void)show;

    wchar_t self[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, self, MAX_PATH);
    wchar_t *slash = wcsrchr(self, L'\\');
    if (n == 0 || n >= MAX_PATH || !slash) {
        MessageBoxW(NULL, L"Cannot work out where Nitro Sound Studio is installed.", L"Nitro Sound Studio", MB_ICONERROR);
        return 1;
    }
    *slash = L'\0';

    static wchar_t app[MAX_PATH + 32];
    static wchar_t cmd[32768];
    if (swprintf(app, sizeof app / sizeof *app, L"%ls\\runtime\\Nitro Sound Studio.exe", self) < 0
        || swprintf(cmd, sizeof cmd / sizeof *cmd, L"\"%ls\"%ls", app, afterProgramName(GetCommandLineW())) < 0) {
        return 1;
    }

    STARTUPINFOW si = {0};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {0};
    if (!CreateProcessW(app, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        wchar_t msg[MAX_PATH + 128];
        swprintf(msg, sizeof msg / sizeof *msg, L"Cannot start %ls (error %lu).", app, GetLastError());
        MessageBoxW(NULL, msg, L"Nitro Sound Studio", MB_ICONERROR);
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)code;
}
