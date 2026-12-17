// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int file_state(const char *path)
{
    if (!path || !*path) {
        return -1;
    }
    DWORD flags = GetFileAttributesA(path);
    if (flags == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? 0 : -1;
    }
    return (flags & ((DWORD)FILE_ATTRIBUTE_DIRECTORY | (DWORD)FILE_ATTRIBUTE_DEVICE)) ? -1 : 1;
}

bool canonical(Path out, const char *path)
{
    if (!out || !printable(path)) {
        return false;
    }
    HANDLE h = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    wchar_t full[CAP];
    DWORD n = GetFinalPathNameByHandleW(h, full, CAP, FILE_NAME_NORMALIZED);
    if (!CloseHandle(h) || n < 7 || n >= CAP || full[5] != L':') {
        return false;
    }
    for (DWORD i = 4; i < n; ++i) {
        if (full[i] < 32 || full[i] > 126) {
            return false;
        }
        out[i - 4U] = full[i] == L'\\' ? '/' : (char)full[i];
    }
    out[n - 4U] = '\0';
    return absolute(out);
}

bool new_directory(const char *path)
{
    return (bool)(absolute(path) && CreateDirectoryA(path, NULL) != 0);
}

bool workspace(Path out)
{
    Path base;
    DWORD len = GetTempPathA(CAP, base);
    if (!out || !len || len >= CAP || !absolute(base) || !printable(base)) {
        return false;
    }
    for (unsigned i = 0; i < 32U; ++i) {
        Path path;
        if (!copy(path, CAP, base) || !append(path, "c-cpp-")
            || !decimal(path, GetCurrentProcessId(), 1) || !append(path, "-")
            || !decimal(path, GetTickCount(), 1) || !append(path, "-") || !decimal(path, i, 1)) {
            return false;
        }
        if (CreateDirectoryA(path, NULL)) {
            return canonical(out, path);
        }
        if (GetLastError() != ERROR_ALREADY_EXISTS) {
            return false;
        }
    }
    return false;
}

bool environment(const char *key, const char *value)
{
    return (bool)(key && value && SetEnvironmentVariableA(key, value) != 0);
}

bool clock_ms(uint64_t *now)
{
    if (!now) {
        return false;
    }
    *now = GetTickCount64();
    return true;
}

bool change_dir(const char *path)
{
    return (bool)(absolute(path) && SetCurrentDirectoryA(path) != 0);
}

/* Only accept the subset that quotes losslessly for the Windows CRT:
 * printable ASCII, no internal quotes or trailing backslash. */
static bool command_line(wchar_t line[32767], const Args *args, const char *exe)
{
    size_t used = 0;
    for (size_t i = 0; i < MAX_ARGS; ++i) {
        const char *s = i ? args->v[i] : exe;
        if (!s) {
            line[used] = L'\0';
            return used != 0;
        }
        if (!printable(s)) {
            return false;
        }
        size_t len = strlen(s);
        if (s[len - 1U] == '\\' || used + len + 3U >= 32767U) {
            return false;
        }
        if (used) {
            line[used++] = L' ';
        }
        line[used++] = L'"';
        for (size_t k = 0; k < len; ++k) {
            line[used++] = (wchar_t)(unsigned char)s[k];
        }
        line[used++] = L'"';
    }
    return false;
}

static bool monitor(PROCESS_INFORMATION *pi, HANDLE job, unsigned seconds)
{
    DWORD code = 1;
    bool ok = (bool)(AssignProcessToJobObject(job, pi->hProcess)
        && ResumeThread(pi->hThread) != (DWORD)-1
        && WaitForSingleObject(pi->hProcess, seconds * 1000U) == WAIT_OBJECT_0
        && GetExitCodeProcess(pi->hProcess, &code) && code == 0);
    if (!ok && !TerminateProcess(pi->hProcess, 1) && GetLastError() != ERROR_ACCESS_DENIED) {
        ok = false;
    }
    if (!CloseHandle(pi->hThread)) {
        ok = false;
    }
    return (bool)(CloseHandle(pi->hProcess) && ok);
}

static bool start(const Args *args, STARTUPINFOW *si, unsigned seconds)
{
    Path path;
    wchar_t exe[CAP];
    wchar_t line[32767];
    if (!program(path, args->v[0]) || !command_line(line, args, path)
        || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, exe, CAP)) {
        return false;
    }
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (!job) {
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    PROCESS_INFORMATION pi = {0};
    bool ok = (bool)(SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)
        && CreateProcessW(exe, line, NULL, NULL, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                          NULL, NULL, si, &pi)
        && monitor(&pi, job, seconds));
    return (bool)(CloseHandle(job) && ok);
}

bool launch(const Args *args, const char *log, unsigned seconds)
{
    if (!args || !absolute(log) || !seconds || seconds > 300U) {
        return false;
    }
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    STARTUPINFOW si = {0};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &sa, OPEN_EXISTING, 0, NULL);
    if (si.hStdInput == INVALID_HANDLE_VALUE) {
        return false;
    }
    si.hStdOutput = CreateFileA(log, GENERIC_WRITE, FILE_SHARE_READ, &sa, OPEN_ALWAYS,
                                FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    si.hStdError = si.hStdOutput;
    LARGE_INTEGER zero = {0};
    bool ok = (bool)(si.hStdOutput != INVALID_HANDLE_VALUE
        && SetFilePointerEx(si.hStdOutput, zero, NULL, FILE_END)
        && start(args, &si, seconds));
    if (si.hStdOutput != INVALID_HANDLE_VALUE && !CloseHandle(si.hStdOutput)) {
        ok = false;
    }
    return (bool)(CloseHandle(si.hStdInput) && ok);
}
