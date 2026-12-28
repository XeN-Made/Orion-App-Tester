// ORION App Tester - The system's own window for choosing a folder or a file.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/picker.hpp"

#include "base/files.hpp"
#include "base/process.hpp"
#include "base/text.hpp"

#include <cstdlib>
#include <memory>
#include <mutex>

#ifdef _WIN32
#include <windows.h>

#include <shobjidl.h>
#endif

namespace tester
{
namespace
{

std::mutex g_one_at_a_time;

#ifdef _WIN32

struct Let // goes with whatever COM gave us
{
    template <typename T> void operator()(T *object) const
    {
        object->Release();
    }
};

bool pick_here(bool zip, const std::string &title, const std::string &from, std::string *path)
{
    IFileOpenDialog *made = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IFileOpenDialog, reinterpret_cast<void **>(&made))))
        return false;
    const std::unique_ptr<IFileOpenDialog, Let> dialog(made);
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                       (zip ? DWORD{FOS_FILEMUSTEXIST} : DWORD{FOS_PICKFOLDERS}));
    dialog->SetTitle(path_of(title).wstring().c_str());
    if (zip)
    {
        const COMDLG_FILTERSPEC kinds[] = {{L"ZIP files", L"*.zip"}};
        dialog->SetFileTypes(1, kinds);
    }
    IShellItem *start = nullptr;
    if (!from.empty() &&
        SUCCEEDED(SHCreateItemFromParsingName(path_of(from).make_preferred().c_str(), nullptr,
                                              IID_IShellItem, reinterpret_cast<void **>(&start))))
    {
        dialog->SetFolder(start);
        start->Release();
    }
    // The browser is in front and we have no window. One that is always on top, and cannot be
    // seen, takes the dialog there with it.
    HWND owner =
        CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
                        GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 3, 0, 0,
                        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ShowWindow(owner, SW_SHOW);
    // Windows gives the keyboard only to the program somebody is using, which is the browser.
    // For a moment we count as part of it.
    const DWORD browser = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const bool joined = browser != 0 && browser != GetCurrentThreadId() &&
                        AttachThreadInput(GetCurrentThreadId(), browser, TRUE) != 0;
    SetForegroundWindow(owner);
    if (joined)
        AttachThreadInput(GetCurrentThreadId(), browser, FALSE);
    const HRESULT chosen = dialog->Show(owner);
    if (owner != nullptr)
        DestroyWindow(owner);
    if (chosen == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return true;
    IShellItem *item = nullptr;
    if (FAILED(chosen) || FAILED(dialog->GetResult(&item)))
        return false;
    wchar_t *name = nullptr;
    const bool good = SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name));
    if (good)
        *path = text_of(fs::path(name));
    CoTaskMemFree(name);
    item->Release();
    return good;
}

#else

fs::path program(bool *kde)
{
    const char *const x11 = std::getenv("DISPLAY");
    const char *const wayland = std::getenv("WAYLAND_DISPLAY");
    if ((x11 == nullptr || *x11 == '\0') && (wayland == nullptr || *wayland == '\0'))
        return {};
    const fs::path zenity = find_program("zenity");
    *kde = zenity.empty();
    return zenity.empty() ? find_program("kdialog") : zenity;
}

#endif

} // namespace

bool can_pick()
{
#ifdef _WIN32
    return true;
#else
    bool kde = false;
    return !program(&kde).empty();
#endif
}

bool pick(const std::string &what, const std::string &title, const std::string &from,
          std::string *path, std::string *error)
{
    path->clear();
    const std::unique_lock lock(g_one_at_a_time, std::try_to_lock);
    if (!lock.owns_lock())
    {
        *error = "a window for choosing is open already; it may be behind the browser";
        return false;
    }
    const bool zip = what == "zip";
#ifdef _WIN32
    const HRESULT ready = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool good = SUCCEEDED(ready) && pick_here(zip, title, from, path);
    if (SUCCEEDED(ready))
        CoUninitialize();
#else
    bool kde = false;
    ProcessOptions options;
    options.program = program(&kde);
    const std::string start = from.empty() ? "" : from + "/";
    if (kde)
        options.arguments = {"--title", title, zip ? "--getopenfilename" : "--getexistingdirectory",
                             start.empty() ? "." : start};
    else
    {
        options.arguments = {"--file-selection", "--title=" + title};
        if (!start.empty())
            options.arguments.push_back("--filename=" + start);
        options.arguments.emplace_back(zip ? "--file-filter=*.zip" : "--directory");
    }
    if (kde && zip)
        options.arguments.emplace_back("*.zip");
    std::string printed;
    int code = 0;
    const bool good =
        !options.program.empty() && run_program(options, 60 * 60 * 1000, &printed, &code, error);
    // Toolkits print warnings as well; the path is the last line.
    if (good && code == 0)
        for (const std::string &line : lines_of(printed))
            if (line.starts_with('/'))
                *path = line;
#endif
    if (!good)
        *error = "the window for choosing could not be opened";
    return good;
}

} // namespace tester
