#pragma once
#include <string>
#include <vector>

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
