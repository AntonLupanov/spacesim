// Запускает проект Godot из Visual Studio. Остановка отладки закрывает и игру.
#include <windows.h>
#include <cstdio>
#include <string>
#include "launcher_paths.h"

int wmain(int argc, wchar_t** argv) {
    std::wstring cmd = std::wstring(L"\"") + GODOT_EXE + L"\" --path \"" + GAME_DIR + L"\"";
    for (int i = 1; i < argc; ++i) cmd += std::wstring(L" \"") + argv[i] + L"\"";
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
    lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof lim);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(GODOT_EXE, &cmd[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "Godot не запустился, код ошибки %lu\n", GetLastError());
        return 1;
    }
    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    return int(code);
}
