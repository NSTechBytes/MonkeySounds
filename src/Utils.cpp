/*
 * Copyright (c) 2026 nstechbytes
 *
 * Licensed under the GNU General Public License, Version 2.0.
 * You may obtain a copy of the License at:
 * https://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "framework.h"
#include "Utils.h"
#include <shlobj.h>
#include <filesystem>
#include <vector>

#pragma comment(lib, "version.lib")

namespace fs = std::filesystem;

namespace Utils {

std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), NULL, 0, NULL, NULL);
    std::string strTo(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, &wstr[0], (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
    return strTo;
}

std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return L"";
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0);
    std::wstring wstrTo(size_needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstrTo[0], size_needed);
    return wstrTo;
}

ULONGLONG FileTimeToULL(const FILETIME& ft) {
    return ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

std::wstring GetExeDirectory() {
    WCHAR szExePath[MAX_PATH] = {};
    GetModuleFileNameW(NULL, szExePath, MAX_PATH);
    return fs::path(szExePath).parent_path().wstring();
}

bool IsPortableMode() {
    std::wstring exeDir = GetExeDirectory();
    fs::path exeSettings = fs::path(exeDir) / L"settings.json";
    return fs::exists(exeSettings);
}

std::wstring GetAppDataDirectory() {
    PWSTR ppszPath = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, NULL, &ppszPath))) {
        std::wstring path = ppszPath;
        CoTaskMemFree(ppszPath);
        return (fs::path(path) / L"MonkeySounds").wstring();
    }
    WCHAR szEnv[MAX_PATH] = {};
    DWORD dwRet = GetEnvironmentVariableW(L"APPDATA", szEnv, MAX_PATH);
    if (dwRet > 0 && dwRet < MAX_PATH) {
        return (fs::path(szEnv) / L"MonkeySounds").wstring();
    }
    return GetExeDirectory();
}

std::wstring GetSettingsFilePath() {
    if (IsPortableMode()) {
        return (fs::path(GetExeDirectory()) / L"settings.json").wstring();
    }
    std::wstring appDataDir = GetAppDataDirectory();
    fs::create_directories(appDataDir);
    return (fs::path(appDataDir) / L"settings.json").wstring();
}

std::wstring GetSoundsDirectory() {
    if (IsPortableMode()) {
        std::wstring exeSounds = (fs::path(GetExeDirectory()) / L"Sounds").wstring();
        if (fs::exists(exeSounds)) {
            return exeSounds;
        }
    }
    std::wstring appDataSounds = (fs::path(GetAppDataDirectory()) / L"Sounds").wstring();
    return appDataSounds;
}

std::wstring GetAssetPath(const std::wstring& filename) {
    std::wstring exeDir = GetExeDirectory();
    fs::path p1 = fs::path(exeDir) / L"assets" / filename;
    if (fs::exists(p1)) return p1.wstring();

    fs::path p2 = fs::path(exeDir) / filename;
    if (fs::exists(p2)) return p2.wstring();

    fs::path p3 = fs::path(L"assets") / filename;
    if (fs::exists(p3)) return p3.wstring();

    return filename;
}

std::wstring GetAppVersion() {
    WCHAR szExePath[MAX_PATH] = {};
    GetModuleFileNameW(NULL, szExePath, MAX_PATH);

    DWORD dwHandle = 0;
    DWORD dwSize = GetFileVersionInfoSizeW(szExePath, &dwHandle);
    if (dwSize == 0) return L"1.0.0";

    std::vector<BYTE> data(dwSize);
    if (!GetFileVersionInfoW(szExePath, dwHandle, dwSize, data.data())) return L"1.0.0";

    // Primary: read binary FILEVERSION from VS_FIXEDFILEINFO
    VS_FIXEDFILEINFO* pInfo = nullptr;
    UINT uLen = 0;
    if (VerQueryValueW(data.data(), L"\\", (LPVOID*)&pInfo, &uLen) && pInfo && uLen > 0) {
        WORD major = HIWORD(pInfo->dwFileVersionMS);
        WORD minor = LOWORD(pInfo->dwFileVersionMS);
        WORD patch = HIWORD(pInfo->dwFileVersionLS);
        WORD build = LOWORD(pInfo->dwFileVersionLS);
        WCHAR buf[32];
        if (build > 0) {
            swprintf_s(buf, L"%u.%u.%u.%u", major, minor, patch, build);
        } else {
            swprintf_s(buf, L"%u.%u.%u", major, minor, patch);
        }
        return buf;
    }

    // Fallback: read "FileVersion" string from StringFileInfo
    WCHAR* pStrVer = nullptr;
    UINT strLen = 0;
    if (VerQueryValueW(data.data(), L"\\StringFileInfo\\040904B0\\FileVersion", (LPVOID*)&pStrVer, &strLen) && pStrVer && strLen > 0) {
        return pStrVer;
    }

    return L"1.0.0";
}

} // namespace Utils
