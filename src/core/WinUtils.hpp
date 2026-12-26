#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <cwctype>
#include <string>

namespace luminawall {

inline std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

inline std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

inline bool EqualsIgnoreCaseW(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

inline std::wstring NormalizePathW(std::wstring s) {
    for (wchar_t& c : s) {
        if (c == L'/') c = L'\\';
    }
    while (s.size() > 3 && s.back() == L'\\') s.pop_back();
    return s;
}

inline std::wstring GetExePathW() {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return (len > 0 && len < MAX_PATH) ? std::wstring(buf, len) : std::wstring();
}

inline std::wstring GetExeDirW() {
    std::wstring exe = GetExePathW();
    size_t pos = exe.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? exe.substr(0, pos) : L".";
}

inline std::wstring GetAppDataDirW() {
    wchar_t* path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &path)) && path) {
        out = std::wstring(path) + L"\\FeatherWall";
        CoTaskMemFree(path);
    } else {
        out = GetExeDirW() + L"\\data";
    }
    CreateDirectoryW(out.c_str(), nullptr);
    return out;
}

inline std::wstring GetLocalCacheDirW() {
    wchar_t* path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path)) && path) {
        out = std::wstring(path) + L"\\FeatherWall";
        CoTaskMemFree(path);
    } else {
        out = GetAppDataDirW();
    }
    CreateDirectoryW(out.c_str(), nullptr);
    std::wstring thumbs = out + L"\\thumbs";
    CreateDirectoryW(thumbs.c_str(), nullptr);
    return out;
}

inline std::wstring GetDefaultInstallDirW() {
    wchar_t* path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path)) && path) {
        out = std::wstring(path) + L"\\Programs\\FeatherWall";
        CoTaskMemFree(path);
    } else {
        out = L"C:\\Program Files\\FeatherWall";
    }
    return NormalizePathW(out);
}

inline bool EnsureDirectoryTreeW(const std::wstring& dir) {
    return SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr) == ERROR_SUCCESS ||
           GetLastError() == ERROR_ALREADY_EXISTS ||
           GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES;
}

inline bool IsRunningFromInstallDir() {
    std::wstring curDir = NormalizePathW(GetExeDirW());
    std::wstring defDir = GetDefaultInstallDirW();
    if (EqualsIgnoreCaseW(curDir, defDir)) return true;
    // Also treat any directory containing ".featherwall_installed" marker as an installed copy
    std::wstring marker = curDir + L"\\.featherwall_installed";
    return GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES;
}

inline std::wstring GetDesktopShortcutPathW() {
    wchar_t* path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &path)) && path) {
        out = std::wstring(path) + L"\\FeatherWall.lnk";
        CoTaskMemFree(path);
    }
    return out;
}

inline std::wstring GetStartMenuShortcutPathW() {
    wchar_t* path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &path)) && path) {
        out = std::wstring(path) + L"\\FeatherWall.lnk";
        CoTaskMemFree(path);
    }
    return out;
}

inline bool CreateShellShortcutW(
    const std::wstring& targetExe,
    const std::wstring& args,
    const std::wstring& shortcutPath,
    const std::wstring& description)
{
    if (targetExe.empty() || shortcutPath.empty()) return false;
    IShellLinkW* psl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&psl))) || !psl) {
        return false;
    }
    psl->SetPath(targetExe.c_str());
    if (!args.empty()) psl->SetArguments(args.c_str());
    psl->SetDescription(description.c_str());
    psl->SetIconLocation(targetExe.c_str(), 0);
    size_t pos = targetExe.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        psl->SetWorkingDirectory(targetExe.substr(0, pos).c_str());
    }

    IPersistFile* ppf = nullptr;
    bool ok = false;
    if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf))) && ppf) {
        ok = SUCCEEDED(ppf->Save(shortcutPath.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

inline bool RegisterUninstallEntryW(const std::wstring& installDir, const std::wstring& exePath) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FeatherWall",
            0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    auto setStr = [&](const wchar_t* name, const std::wstring& val) {
        DWORD bytes = static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t));
        RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()), bytes);
    };
    setStr(L"DisplayName", L"FeatherWall");
    setStr(L"DisplayVersion", L"1.2.0");
    setStr(L"Publisher", L"FeatherWall");
    setStr(L"InstallLocation", installDir);
    setStr(L"DisplayIcon", exePath + L",0");
    setStr(L"UninstallString", L"\"" + exePath + L"\" --uninstall");
    DWORD noModify = 1;
    RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&noModify), sizeof(noModify));
    RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&noModify), sizeof(noModify));
    RegCloseKey(hKey);
    return true;
}

inline void UnregisterUninstallEntryW() {
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FeatherWall");
}

inline std::wstring GetRegisteredInstallLocationW() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\FeatherWall",
            0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return {};
    }
    wchar_t buf[MAX_PATH]{};
    DWORD bytes = sizeof(buf);
    DWORD type = 0;
    std::wstring res;
    if (RegQueryValueExW(hKey, L"InstallLocation", nullptr, &type, reinterpret_cast<BYTE*>(buf), &bytes) == ERROR_SUCCESS &&
        type == REG_SZ) {
        res = NormalizePathW(buf);
    }
    RegCloseKey(hKey);
    return res;
}

inline std::string GetConfigFilePathUtf8() {
    return WideToUtf8(GetAppDataDirW() + L"\\config.json");
}

inline std::string GetThumbCacheDirUtf8() {
    return WideToUtf8(GetLocalCacheDirW() + L"\\thumbs");
}

inline bool SetRunAtStartup(bool enable, const std::wstring& customExePath = {}) {
    HKEY hKey = nullptr;
    LONG res = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0,
        KEY_SET_VALUE,
        &hKey);
    if (res != ERROR_SUCCESS) return false;

    bool ok = false;
    if (enable) {
        std::wstring target = customExePath.empty() ? GetExePathW() : customExePath;
        if (!target.empty()) {
            std::wstring cmd = L"\"" + target + L"\" --minimized --installed";
            DWORD bytes = static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t));
            ok = (RegSetValueExW(hKey, L"FeatherWall", 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()), bytes) == ERROR_SUCCESS);
        }
    } else {
        LONG delRes = RegDeleteValueW(hKey, L"FeatherWall");
        ok = (delRes == ERROR_SUCCESS || delRes == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(hKey);
    return ok;
}

inline bool IsRunAtStartupEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0,
            KEY_QUERY_VALUE,
            &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    bool exists = (RegQueryValueExW(hKey, L"FeatherWall", nullptr, &type, nullptr, &size) == ERROR_SUCCESS);
    RegCloseKey(hKey);
    return exists;
}

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ComPtr(std::nullptr_t) {}
    ~ComPtr() { Reset(); }

    ComPtr(const ComPtr& other) : ptr_(other.ptr_) {
        if (ptr_) ptr_->AddRef();
    }
    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) {
        other.ptr_ = nullptr;
    }
    ComPtr& operator=(const ComPtr& other) {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            if (ptr_) ptr_->AddRef();
        }
        return *this;
    }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ComPtr& operator=(std::nullptr_t) {
        Reset();
        return *this;
    }

    T* Get() const { return ptr_; }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    T** Put() {
        Reset();
        return &ptr_;
    }

    void** PutVoid() {
        Reset();
        return reinterpret_cast<void**>(&ptr_);
    }

    void Reset() {
        if (ptr_) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

private:
    T* ptr_ = nullptr;
};

} // namespace luminawall
#endif
