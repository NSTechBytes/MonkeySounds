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

#pragma once
#include <string>
#include <vector>

/// One entry in the per-app auto-profile switching table.
struct AppProfileRule {
    std::wstring processExe;          ///< e.g. L"code.exe"
    std::wstring keyboardProfilePath; ///< full path to profile JSON, or empty = no change
    std::wstring mouseProfilePath;    ///< full path to profile JSON, or empty = no change
};

struct AppConfig {
    bool keyboardEnabled = true;
    bool mouseEnabled = true;
    float keyboardVolume = 0.8f;
    float mouseVolume = 0.8f;
    std::wstring keyboardProfilePath;
    std::wstring mouseProfilePath;
    bool autoStart = false;
    bool showStartupNotification = true;
    bool ignoreKeyAutorepeat = false;
    bool muteOnFullscreen = false;
    bool muteOnExcludedApps = false;
    std::vector<std::wstring> excludedApps;
    bool checkUpdatesOnStartup = true;
    bool checkUpdatesInBackground = false;
    std::string theme = "system"; // "system", "dark", "light"
    std::string language = "en";  // BCP-47 code, default "en"
    std::wstring audioDeviceId;   // empty = Windows default output device
    std::vector<std::wstring> kbFavorites;    // profile json paths marked as favorite
    std::vector<std::wstring> mouseFavorites; // profile json paths marked as favorite
    std::string hkToggleKeyboard;
    std::string hkToggleMouse;
    std::string hkMuteAll;
    std::string hkCycleKbFavorite;
    std::string hkCycleMouseFavorite;
    bool muteOnMicActive = false; ///< Auto-mute both sounds while any app is using the microphone
    bool autoProfileSwitching = false; ///< Enable per-app automatic profile switching
    std::vector<AppProfileRule> appProfileRules; ///< Ordered list of per-app profile rules
};

class AppSettings {
public:
    static AppSettings& GetInstance();

    void Load();
    void Save();

    AppConfig& GetConfig() { return m_config; }
    const AppConfig& GetConfig() const { return m_config; }

    void SetAutoStart(bool enable);
    bool IsAutoStartEnabled() const;

private:
    AppSettings();
    ~AppSettings();

    std::wstring GetConfigFilePath() const;
    AppConfig m_config;
};
