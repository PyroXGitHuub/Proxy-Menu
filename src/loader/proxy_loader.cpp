// Proxy Menu loader. GPL-3.0-or-later. Based on the CocoGameOver Menu loader (C) 2026 CocoGameOver.
//
// Vodka (like Larp) loads every .dll in the mods\ folder beside vodka.exe with a plain LoadLibraryW and calls nothing
// else, so the start has to come from DllMain. This DLL does one thing: on its own thread (outside the loader lock) it
// loads the ScriptHook VI core from mods\shvi\shvi_core.dll and calls shvi_core_start(). The core then waits for Vodka
// to map the game, checks the game build, and loads the plugins in mods\shvi\plugins\ (proxy_menu.asi).
//
// No network, no files written, no other process touched. One start per process, also if the CocoGameOver loader
// is still installed beside it (both use the same core: the second one does nothing).
#include <windows.h>

namespace {

bool FileExists(const wchar_t* p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

// <dir of this dll>\shvi\shvi_core.dll, else <dir>\..\..\mods\shvi\shvi_core.dll (loader in bin\mods\, core in root mods\).
bool FindCore(HMODULE self, wchar_t* out, DWORD cap) {
    wchar_t dir[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(self, dir, MAX_PATH * 2);
    if (!n || n >= MAX_PATH * 2) return false;
    for (DWORD i = n; i > 0; --i)
        if (dir[i - 1] == L'\\' || dir[i - 1] == L'/') { dir[i - 1] = 0; break; }
    if (lstrlenW(dir) + 40 >= static_cast<int>(cap)) return false;
    lstrcpyW(out, dir);
    lstrcatW(out, L"\\shvi\\shvi_core.dll");
    if (FileExists(out)) return true;
    lstrcpyW(out, dir);
    lstrcatW(out, L"\\..\\..\\mods\\shvi\\shvi_core.dll");
    return FileExists(out);
}

bool AlreadyStarted(const wchar_t* prefix) {
    wchar_t name[64];
    wsprintfW(name, L"Local\\%s_%lu", prefix, GetCurrentProcessId());
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (h) { CloseHandle(h); return true; }
    return false;
}

DWORD WINAPI StartThread(LPVOID self) {
    wchar_t name[64];
    wsprintfW(name, L"Local\\ProxyMenu_%lu", GetCurrentProcessId());
    HANDLE once = CreateMutexW(nullptr, FALSE, name);
    if (!once || GetLastError() == ERROR_ALREADY_EXISTS) return 0;  // another copy already started it
    if (AlreadyStarted(L"CocoGameOverMenu")) return 0;              // an old CocoGameOver loader started the core
    wchar_t core[MAX_PATH * 2];
    if (!FindCore(static_cast<HMODULE>(self), core, MAX_PATH * 2)) {
        OutputDebugStringW(L"[ProxyMenu] mods\\shvi\\shvi_core.dll not found\n");
        return 1;
    }
    HMODULE h = LoadLibraryExW(core, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!h) return 1;
    using StartFn = int (*)();
    auto start = reinterpret_cast<StartFn>(GetProcAddress(h, "shvi_core_start"));
    return start ? static_cast<DWORD>(start()) : 1;  // the mutex stays held for the life of the process
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        if (HANDLE t = CreateThread(nullptr, 0, &StartThread, self, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
