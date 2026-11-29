#pragma once
#include <windows.h>
#include <string>

struct AppConfig;

enum HotkeyId : int {
    HK_TOGGLE_KEYBOARD  = 1,
    HK_TOGGLE_MOUSE     = 2,
    HK_MUTE_ALL         = 3,
    HK_CYCLE_KB_FAV     = 4,
    HK_CYCLE_MOUSE_FAV  = 5
};

struct HotkeySpec {
    UINT modifiers = 0; // MOD_CONTROL, MOD_ALT, MOD_SHIFT, MOD_WIN
    UINT vk = 0;        // Virtual key code (0 = unassigned)
};

/// Parses a shortcut string like "Ctrl+Alt+K" into modifiers + vk.
HotkeySpec ParseHotkeyString(const std::string& str);

/// Formats a HotkeySpec into a display/config string like "Ctrl+Alt+K".
std::string FormatHotkeyString(const HotkeySpec& spec);

/// Registers all configured global hotkeys on hWnd (unregisters existing ones first).
void RegisterConfiguredHotkeys(HWND hWnd, const AppConfig& cfg);

/// Unregisters all global hotkeys from hWnd.
void UnregisterAllHotkeys(HWND hWnd);

/// Opens a modal dialog to configure global hotkeys.
/// Returns true if the user clicked OK.
bool ShowHotkeysDialog(HWND hParent, AppConfig& inOutCfg);
