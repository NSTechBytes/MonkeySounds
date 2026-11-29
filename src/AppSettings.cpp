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
#include "AppSettings.h"
#include "Utils.h"
#include "json.hpp"
#include <fstream>
#include <filesystem>
#include <shlobj.h>

namespace fs = std::filesystem;
using json = nlohmann::json;

#define REG_RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define REG_APP_NAME L"MonkeySounds"

AppSettings& AppSettings::GetInstance() {
    static AppSettings instance;
    return instance;
}

AppSettings::AppSettings() {
    m_config.autoStart = IsAutoStartEnabled();
}

AppSettings::~AppSettings() {
}

std::wstring AppSettings::GetConfigFilePath() const {
    return Utils::GetSettingsFilePath();
}

void AppSettings::Load() {
    std::wstring path = GetConfigFilePath();
    try {
        std::ifstream file(path);
        if (!file.is_open()) return;

        json j;
        file >> j;

        if (j.contains("keyboardEnabled")) m_config.keyboardEnabled = j["keyboardEnabled"].get<bool>();
        if (j.contains("mouseEnabled")) m_config.mouseEnabled = j["mouseEnabled"].get<bool>();
        if (j.contains("keyboardVolume")) m_config.keyboardVolume = j["keyboardVolume"].get<float>();
        if (j.contains("mouseVolume")) m_config.mouseVolume = j["mouseVolume"].get<float>();
        if (j.contains("keyboardProfilePath")) m_config.keyboardProfilePath = Utils::Utf8ToWide(j["keyboardProfilePath"].get<std::string>());
        if (j.contains("mouseProfilePath")) m_config.mouseProfilePath = Utils::Utf8ToWide(j["mouseProfilePath"].get<std::string>());
        if (j.contains("showStartupNotification")) m_config.showStartupNotification = j["showStartupNotification"].get<bool>();
        if (j.contains("ignoreKeyAutorepeat")) m_config.ignoreKeyAutorepeat = j["ignoreKeyAutorepeat"].get<bool>();
        if (j.contains("muteOnFullscreen")) m_config.muteOnFullscreen = j["muteOnFullscreen"].get<bool>();
        if (j.contains("muteOnExcludedApps")) m_config.muteOnExcludedApps = j["muteOnExcludedApps"].get<bool>();
        if (j.contains("excludedApps") && j["excludedApps"].is_array()) {
            m_config.excludedApps.clear();
            for (const auto& item : j["excludedApps"]) {
                if (item.is_string()) {
                    m_config.excludedApps.push_back(Utils::Utf8ToWide(item.get<std::string>()));
                }
            }
        }
        if (j.contains("checkUpdatesOnStartup")) m_config.checkUpdatesOnStartup = j["checkUpdatesOnStartup"].get<bool>();
        if (j.contains("checkUpdatesInBackground")) m_config.checkUpdatesInBackground = j["checkUpdatesInBackground"].get<bool>();
        if (j.contains("theme") && j["theme"].is_string()) {
            std::string t = j["theme"].get<std::string>();
            if (t == "system" || t == "dark" || t == "light")
                m_config.theme = t;
        }
        if (j.contains("language") && j["language"].is_string()) {
            std::string lang = j["language"].get<std::string>();
            if (!lang.empty() && lang != "system")
                m_config.language = lang;
        }
        if (j.contains("audioDeviceId") && j["audioDeviceId"].is_string()) {
            m_config.audioDeviceId = Utils::Utf8ToWide(j["audioDeviceId"].get<std::string>());
        }

        // Load favorites lists
        if (j.contains("kbFavorites") && j["kbFavorites"].is_array()) {
            for (auto& item : j["kbFavorites"])
                if (item.is_string())
                    m_config.kbFavorites.push_back(Utils::Utf8ToWide(item.get<std::string>()));
        }
        if (j.contains("mouseFavorites") && j["mouseFavorites"].is_array()) {
            for (auto& item : j["mouseFavorites"])
                if (item.is_string())
                    m_config.mouseFavorites.push_back(Utils::Utf8ToWide(item.get<std::string>()));
        }

        if (j.contains("hkToggleKeyboard") && j["hkToggleKeyboard"].is_string())
            m_config.hkToggleKeyboard = j["hkToggleKeyboard"].get<std::string>();
        if (j.contains("hkToggleMouse") && j["hkToggleMouse"].is_string())
            m_config.hkToggleMouse = j["hkToggleMouse"].get<std::string>();
        if (j.contains("hkMuteAll") && j["hkMuteAll"].is_string())
            m_config.hkMuteAll = j["hkMuteAll"].get<std::string>();
        if (j.contains("hkCycleKbFavorite") && j["hkCycleKbFavorite"].is_string())
            m_config.hkCycleKbFavorite = j["hkCycleKbFavorite"].get<std::string>();
        if (j.contains("hkCycleMouseFavorite") && j["hkCycleMouseFavorite"].is_string())
            m_config.hkCycleMouseFavorite = j["hkCycleMouseFavorite"].get<std::string>();
        if (j.contains("muteOnMicActive")) m_config.muteOnMicActive = j["muteOnMicActive"].get<bool>();
        if (j.contains("autoProfileSwitching")) m_config.autoProfileSwitching = j["autoProfileSwitching"].get<bool>();
        if (j.contains("appProfileRules") && j["appProfileRules"].is_array()) {
            m_config.appProfileRules.clear();
            for (const auto& item : j["appProfileRules"]) {
                if (!item.is_object()) continue;
                AppProfileRule rule;
                if (item.contains("processExe") && item["processExe"].is_string())
                    rule.processExe = Utils::Utf8ToWide(item["processExe"].get<std::string>());
                if (item.contains("keyboardProfilePath") && item["keyboardProfilePath"].is_string())
                    rule.keyboardProfilePath = Utils::Utf8ToWide(item["keyboardProfilePath"].get<std::string>());
                if (item.contains("mouseProfilePath") && item["mouseProfilePath"].is_string())
                    rule.mouseProfilePath = Utils::Utf8ToWide(item["mouseProfilePath"].get<std::string>());
                if (!rule.processExe.empty())
                    m_config.appProfileRules.push_back(std::move(rule));
            }
        }
    } catch (...) {}

    m_config.autoStart = IsAutoStartEnabled();
}

void AppSettings::Save() {
    std::wstring path = GetConfigFilePath();
    try {
        json j;
        j["keyboardEnabled"] = m_config.keyboardEnabled;
        j["mouseEnabled"] = m_config.mouseEnabled;
        j["keyboardVolume"] = m_config.keyboardVolume;
        j["mouseVolume"] = m_config.mouseVolume;
        j["keyboardProfilePath"] = Utils::WideToUtf8(m_config.keyboardProfilePath);
        j["mouseProfilePath"] = Utils::WideToUtf8(m_config.mouseProfilePath);
        j["showStartupNotification"] = m_config.showStartupNotification;
        j["ignoreKeyAutorepeat"] = m_config.ignoreKeyAutorepeat;
        j["muteOnFullscreen"] = m_config.muteOnFullscreen;
        j["muteOnExcludedApps"] = m_config.muteOnExcludedApps;
        auto excludedArr = nlohmann::json::array();
        for (const auto& app : m_config.excludedApps)
            excludedArr.push_back(Utils::WideToUtf8(app));
        j["excludedApps"] = excludedArr;
        j["checkUpdatesOnStartup"] = m_config.checkUpdatesOnStartup;
        j["checkUpdatesInBackground"] = m_config.checkUpdatesInBackground;
        j["theme"] = m_config.theme;
        j["language"] = m_config.language;
        j["audioDeviceId"] = Utils::WideToUtf8(m_config.audioDeviceId);

        // Save favorites lists
        auto kbFavArr = nlohmann::json::array();
        for (auto& p : m_config.kbFavorites)
            kbFavArr.push_back(Utils::WideToUtf8(p));
        j["kbFavorites"] = kbFavArr;

        auto mouseFavArr = nlohmann::json::array();
        for (auto& p : m_config.mouseFavorites)
            mouseFavArr.push_back(Utils::WideToUtf8(p));
        j["mouseFavorites"] = mouseFavArr;
        j["hkToggleKeyboard"] = m_config.hkToggleKeyboard;
        j["hkToggleMouse"] = m_config.hkToggleMouse;
        j["hkMuteAll"] = m_config.hkMuteAll;
        j["hkCycleKbFavorite"] = m_config.hkCycleKbFavorite;
        j["hkCycleMouseFavorite"] = m_config.hkCycleMouseFavorite;
        j["muteOnMicActive"] = m_config.muteOnMicActive;
        j["autoProfileSwitching"] = m_config.autoProfileSwitching;
        auto rulesArr = nlohmann::json::array();
        for (const auto& rule : m_config.appProfileRules) {
            nlohmann::json rj;
            rj["processExe"]          = Utils::WideToUtf8(rule.processExe);
            rj["keyboardProfilePath"] = Utils::WideToUtf8(rule.keyboardProfilePath);
            rj["mouseProfilePath"]    = Utils::WideToUtf8(rule.mouseProfilePath);
            rulesArr.push_back(std::move(rj));
        }
        j["appProfileRules"] = rulesArr;

        std::ofstream file(path);
        if (file.is_open()) {
            file << j.dump(4);
        }
    } catch (...) {}

    SetAutoStart(m_config.autoStart);
}

bool AppSettings::IsAutoStartEnabled() const {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        WCHAR szBuffer[MAX_PATH];
        DWORD dwSize = sizeof(szBuffer);
        DWORD dwType = REG_SZ;
        LONG lRes = RegQueryValueExW(hKey, REG_APP_NAME, NULL, &dwType, (LPBYTE)szBuffer, &dwSize);
        RegCloseKey(hKey);
        return (lRes == ERROR_SUCCESS);
    }
    return false;
}

void AppSettings::SetAutoStart(bool enable) {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        if (enable) {
            WCHAR szExePath[MAX_PATH];
            GetModuleFileNameW(NULL, szExePath, MAX_PATH);
            RegSetValueExW(hKey, REG_APP_NAME, 0, REG_SZ, (const BYTE*)szExePath, (DWORD)((wcslen(szExePath) + 1) * sizeof(WCHAR)));
        } else {
            RegDeleteValueW(hKey, REG_APP_NAME);
        }
        RegCloseKey(hKey);
    }
}
