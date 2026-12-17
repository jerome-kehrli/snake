// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "app/gl_fallback.h"

#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace app {

#if defined(_WIN32)

namespace {

const wchar_t* const kVariable = L"SNAKE_MESA_GL";

// <folder of snake.exe>\mesa\opengl32.dll
std::wstring mesaDll()
{
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, &path[0], static_cast<DWORD>(path.size()));
        if (n == 0) return L"";
        if (n < path.size()) {
            path.resize(n);
            break;
        }
        path.resize(path.size() * 2);
    }
    return path.substr(0, path.find_last_of(L"\\/") + 1) + L"mesa\\opengl32.dll";
}

bool mesaPresent()
{
    const std::wstring dll = mesaDll();
    return !dll.empty() && GetFileAttributesW(dll.c_str()) != INVALID_FILE_ATTRIBUTES;
}

} // namespace

bool onMesa()
{
    wchar_t value[8] = {};
    const DWORD n = GetEnvironmentVariableW(kVariable, value, 8);
    return n > 0 && n < 8 && value[0] != L'0';
}

bool loadMesaIfAsked()
{
    if (!onMesa()) return true;
    const std::wstring dll = mesaDll();
    // GLFW loads "opengl32.dll" by name: with the mesa folder searched right
    // after the game's own one, before System32, it gets Mesa's. Loading it
    // here first also checks that it loads (libgallium_wgl.dll and dxil.dll
    // are found next to it).
    SetDllDirectoryW(dll.substr(0, dll.find_last_of(L'\\')).c_str());
    return LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) != nullptr;
}

int relaunchOnMesa()
{
    if (onMesa() || !mesaPresent()) return -1;
    SetEnvironmentVariableW(kVariable, L"1");   // inherited by the new process

    std::wstring commandLine = GetCommandLineW();
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(nullptr, &commandLine[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process)) {
        SetEnvironmentVariableW(kVariable, nullptr);
        return -1;
    }
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

#else

bool onMesa() { return false; }
bool loadMesaIfAsked() { return true; }
int relaunchOnMesa() { return -1; }

#endif

bool softwareRenderer(const char* renderer)
{
    if (!renderer) return false;
    const std::string r = renderer;
    return r.find("llvmpipe") != std::string::npos || r.find("softpipe") != std::string::npos
        || r.find("Basic Render") != std::string::npos || r.find("WARP") != std::string::npos;
}

} // namespace app
