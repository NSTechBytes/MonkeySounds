#pragma once
#include <windows.h>
#include <vector>
#include "AppSettings.h"
#include "AudioEngine.h"

/// Opens a modal dialog for managing per-app auto-profile switching rules.
/// @param hParent        Owner window
/// @param inOutRules     Rules to edit in-place; updated if user clicks OK
/// @param kbProfiles     Available keyboard profiles (from AudioEngine::ScanKeyboardProfiles)
/// @param mouseProfiles  Available mouse profiles   (from AudioEngine::ScanMouseProfiles)
/// @return true if the user accepted changes, false if cancelled
bool ShowAppProfileDialog(
    HWND hParent,
    std::vector<AppProfileRule>& inOutRules,
    const std::vector<SoundProfileInfo>& kbProfiles,
    const std::vector<SoundProfileInfo>& mouseProfiles
);
