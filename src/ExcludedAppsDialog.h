#pragma once
#include <windows.h>
#include <string>
#include <vector>

/// Returns true if the current foreground window should trigger auto-mute
/// (either due to fullscreen mode or matching the excluded apps list).
bool ShouldAutoMuteForeground();

/// Opens a modal dialog to manage the list of excluded process names (e.g. discord.exe).
/// Returns true if the user clicked OK and modified the list.
bool ShowExcludedAppsDialog(HWND hParent, std::vector<std::wstring>& inOutExcludedApps);
