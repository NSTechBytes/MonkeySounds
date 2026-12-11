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
#include "MonkeySounds.h"
#include "Resource.h"
#include "AudioEngine.h"
#include "InputHook.h"
#include "AppSettings.h"
#include "Utils.h"
#include "ZipUtils.h"
#include "ProfileWizard.h"
#include "ExcludedAppsDialog.h"
#include "AppProfileDialog.h"
#include "Hotkeys.h"
#include "WindowsTheme.h"
#include "DpiUtil.h"
#include "Lang.h"
#include <commctrl.h>
#include <gdiplus.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <wininet.h>
#include "json.hpp"

#ifndef DWMWA_CLOAK
#define DWMWA_CLOAK 13
#endif
#include <filesystem>
#include <vector>
#include <string>
#include <sstream>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdlib>

#pragma comment(lib, "wininet.lib")

namespace fs = std::filesystem;

static std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return L"";
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0);
    std::wstring wstrTo(size_needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstrTo[0], size_needed);
    return wstrTo;
}

#define WINDOW_WIDTH  510
#define WINDOW_HEIGHT 590
#define TIMER_CPU_ID    1001
#define TIMER_VU_ID     1002
#define TIMER_UPDATE_ID 1003
#define TIMER_AUTOMUTE_ID 1004
#define TIMER_RESUME_ID 1005
#define UPDATE_CHECK_INTERVAL_MS (60 * 60 * 1000) // 1 hour

// VU visualizer state
#define NUM_VU_BARS   14
static float  g_vuLevels[NUM_VU_BARS]  = {};   // 0.0 – 1.0 current bar height
static float  g_vuPeak[NUM_VU_BARS]    = {};   // peak hold per bar
static float  g_vuDecay[NUM_VU_BARS]   = {};   // per-bar decay speed
static HWND   g_hVuWnd   = NULL;               // owner-draw static for the VU
static HBRUSH g_hVuBgBrush = NULL;

// Global Variables
HINSTANCE g_hInstance = NULL;
HWND g_hMainWnd = NULL;
HWND g_hTabCtrl = NULL;
HWND g_hStatusBar = NULL;
int g_activeTab = 0;

// CPU Monitor State
static ULONGLONG g_lastIdleTime = 0;
static ULONGLONG g_lastKernelTime = 0;
static ULONGLONG g_lastUserTime = 0;

// Fonts
HFONT g_hFontNormal = NULL;
HFONT g_hFontBold = NULL;
HFONT g_hFontTitle = NULL;
HFONT g_hFontMono = NULL;
HFONT g_hFontIcon = NULL;
HBRUSH g_hTabBgBrush = NULL;

// Control HWNDs - Sounds Tab
HWND g_hKbGroup = NULL;
HWND g_hKbEnable = NULL;
HWND g_hKbNewBtn = NULL;
HWND g_hKbPresetLbl = NULL;
HWND g_hKbPresetCombo = NULL;
HWND g_hKbCustomBtn = NULL;
HWND g_hKbTestBtn = NULL;
HWND g_hKbExportBtn = NULL;
HWND g_hKbFavBtn = NULL;
HWND g_hKbInfoBtn = NULL;
HWND g_hKbVolLbl = NULL;
HWND g_hKbVolSlider = NULL;

HWND g_hMouseGroup = NULL;
HWND g_hMouseEnable = NULL;
HWND g_hMouseNewBtn = NULL;
HWND g_hMousePresetLbl = NULL;
HWND g_hMousePresetCombo = NULL;
HWND g_hMouseCustomBtn = NULL;
HWND g_hMouseTestBtn = NULL;
HWND g_hMouseExportBtn = NULL;
HWND g_hMouseFavBtn = NULL;
HWND g_hMouseInfoBtn = NULL;
HWND g_hMouseVolLbl = NULL;
HWND g_hMouseVolSlider = NULL;

// Control HWNDs - Settings Tab
HWND g_hGroupBehavior = NULL;
HWND g_hGroupAppearance = NULL;
HWND g_hGroupAudio = NULL;
HWND g_hAudioDeviceLbl = NULL;
HWND g_hAudioDeviceCombo = NULL;
HWND g_hGroupUpdates = NULL;
HWND g_hVersionLbl = NULL;
HWND g_hCheckUpdatesBtn = NULL;
HWND g_hAutoStartChk = NULL;
HWND g_hStartupNotifChk = NULL;
HWND g_hIgnoreAutorepeatChk = NULL;
HWND g_hMuteFullscreenChk = NULL;
HWND g_hMuteExcludedChk = NULL;
HWND g_hManageExcludedBtn = NULL;
HWND g_hMuteMicChk = NULL;
HWND g_hAutoProfileChk = NULL;
HWND g_hManageAppProfilesBtn = NULL;
HWND g_hHotkeysBtn = NULL;
HWND g_hUpdateStartupChk = NULL;
HWND g_hUpdateBgChk = NULL;
HWND g_hThemeLbl = NULL;
HWND g_hThemeCombo = NULL;
HWND g_hLangLbl = NULL;
HWND g_hLangCombo = NULL;

// Update check state (at most one update dialog per program run session)
static std::atomic<bool> g_isCheckingForUpdates{false};
static std::atomic<bool> g_updateDialogOpen{false};
static std::atomic<bool> g_updateDialogShownThisSession{false};
static HWINEVENTHOOK g_hFgWinEventHook = NULL;

static std::wstring g_baseKbProfilePath;
static std::wstring g_baseMouseProfilePath;
static bool g_isAppProfileActive = false;

static void RefreshAppProfileState();

static void RefreshAutoMuteState() {
    AudioEngine::GetInstance().SetAutoMuted(ShouldAutoMuteForeground());
}

static void CALLBACK FgWinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    RefreshAutoMuteState();
    RefreshAppProfileState();
}

// Control HWNDs - About Tab
HWND g_hAboutLogo = NULL;
HWND g_hAboutTitle = NULL;
HWND g_hAboutDesc1 = NULL;
HWND g_hAboutDesc2 = NULL;
HWND g_hAboutCopy = NULL;
HWND g_hAboutGithubBtn = NULL;
HWND g_hAboutDiscordBtn = NULL;
HWND g_hAboutPatreonBtn = NULL;

// Profiles lists
std::vector<SoundProfileInfo> g_kbProfiles;
std::vector<SoundProfileInfo> g_mouseProfiles;
std::vector<AudioDeviceInfo> g_audioDevices;

// GDI+ Image for About page
Gdiplus::Image* g_pMonkeySoundsImage = NULL;
HICON g_hAppIcon = NULL;



// Forward declarations
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
void CreateControls(HWND hWnd);
void UpdateTabVisibility(int tabIndex);
void PopulatePresets();
void SaveCurrentSettings();
void LoadSettingsToUI();
void UpdateCpuUsage();
void ShowTrayMenu(HWND hWnd);
void ChooseCustomProfile(bool isKeyboard);
void ExportCurrentProfile(bool isKeyboard);
void TestCurrentProfile(bool isKeyboard);
void ToggleFavorite(bool isKeyboard);
void UpdateFavoriteButton(bool isKeyboard);
void ShowProfileInfo(bool isKeyboard);
void VuPulse();      // spike the VU on a keypress/click
void VuDecay();      // called each timer tick to decay bar levels
void VuDraw(HDC hdc, const RECT& rc); // paint the VU bars

// ---------------------------------------------------------------------------
// DPI-aware font and layout helpers
// ---------------------------------------------------------------------------

static void CreateScaledFonts(UINT dpi) {
    if (g_hFontNormal) { DeleteObject(g_hFontNormal); g_hFontNormal = NULL; }
    if (g_hFontBold)   { DeleteObject(g_hFontBold);   g_hFontBold   = NULL; }
    if (g_hFontTitle)  { DeleteObject(g_hFontTitle);  g_hFontTitle  = NULL; }
    if (g_hFontMono)   { DeleteObject(g_hFontMono);   g_hFontMono   = NULL; }
    if (g_hFontIcon)   { DeleteObject(g_hFontIcon);   g_hFontIcon   = NULL; }

    g_hFontNormal = CreateFontW(-DpiUtil::Scale(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_hFontBold = CreateFontW(-DpiUtil::Scale(12, dpi), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_hFontTitle = CreateFontW(-DpiUtil::Scale(14, dpi), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_hFontMono = CreateFontW(-DpiUtil::Scale(11, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        FIXED_PITCH | FF_MODERN, L"Consolas");
    // Segoe MDL2 Assets — used for icon-only buttons (play ▶ U+E102, info ⓘ U+E946)
    g_hFontIcon = CreateFontW(-DpiUtil::Scale(14, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe MDL2 Assets");
}

static void ApplyFontsToControls() {
    auto sf = [](HWND h, HFONT f) { if (h && f) SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE); };
    sf(g_hTabCtrl,              g_hFontNormal);
    sf(g_hKbGroup,              g_hFontBold);
    sf(g_hKbEnable,             g_hFontNormal);
    sf(g_hKbNewBtn,             g_hFontNormal);
    sf(g_hKbPresetLbl,          g_hFontNormal);
    sf(g_hKbPresetCombo,        g_hFontNormal);
    sf(g_hKbFavBtn,             g_hFontNormal);
    sf(g_hKbInfoBtn,            g_hFontIcon);
    sf(g_hKbTestBtn,            g_hFontNormal);
    sf(g_hKbExportBtn,          g_hFontNormal);
    sf(g_hKbCustomBtn,          g_hFontNormal);
    sf(g_hKbVolLbl,             g_hFontNormal);
    sf(g_hMouseGroup,           g_hFontBold);
    sf(g_hMouseEnable,          g_hFontNormal);
    sf(g_hMouseNewBtn,          g_hFontNormal);
    sf(g_hMousePresetLbl,       g_hFontNormal);
    sf(g_hMousePresetCombo,     g_hFontNormal);
    sf(g_hMouseFavBtn,          g_hFontNormal);
    sf(g_hMouseInfoBtn,         g_hFontIcon);
    sf(g_hMouseTestBtn,         g_hFontNormal);
    sf(g_hMouseExportBtn,       g_hFontNormal);
    sf(g_hMouseCustomBtn,       g_hFontNormal);
    sf(g_hMouseVolLbl,          g_hFontNormal);
    sf(g_hGroupBehavior,        g_hFontBold);
    sf(g_hGroupAppearance,      g_hFontBold);
    sf(g_hGroupAudio,           g_hFontBold);
    sf(g_hAudioDeviceLbl,       g_hFontNormal);
    sf(g_hAudioDeviceCombo,     g_hFontNormal);
    sf(g_hGroupUpdates,         g_hFontBold);
    sf(g_hVersionLbl,           g_hFontNormal);
    sf(g_hCheckUpdatesBtn,      g_hFontNormal);
    sf(g_hAutoStartChk,         g_hFontNormal);
    sf(g_hStartupNotifChk,      g_hFontNormal);
    sf(g_hIgnoreAutorepeatChk,  g_hFontNormal);
    sf(g_hMuteFullscreenChk,    g_hFontNormal);
    sf(g_hMuteExcludedChk,      g_hFontNormal);
    sf(g_hManageExcludedBtn,    g_hFontNormal);
    sf(g_hMuteMicChk,           g_hFontNormal);
    sf(g_hAutoProfileChk,       g_hFontNormal);
    sf(g_hManageAppProfilesBtn, g_hFontNormal);
    sf(g_hHotkeysBtn,           g_hFontNormal);
    sf(g_hUpdateStartupChk,     g_hFontNormal);
    sf(g_hUpdateBgChk,          g_hFontNormal);
    sf(g_hThemeLbl,             g_hFontNormal);
    sf(g_hThemeCombo,           g_hFontNormal);
    sf(g_hLangLbl,              g_hFontNormal);
    sf(g_hLangCombo,            g_hFontNormal);
    sf(g_hAboutTitle,           g_hFontTitle);
    sf(g_hAboutDesc1,           g_hFontNormal);
    sf(g_hAboutDesc2,           g_hFontNormal);
    sf(g_hAboutCopy,            g_hFontMono);
    sf(g_hAboutGithubBtn,       g_hFontNormal);
    sf(g_hAboutDiscordBtn,      g_hFontNormal);
    sf(g_hAboutPatreonBtn,      g_hFontNormal);
    sf(g_hStatusBar,            g_hFontMono);
}

static void FixControlZOrder() {
    if (WindowsTheme::IsUsingDarkMode()) {
        // Dark mode: keep background containers at the bottom of the child Z-order:
        //   top -> interactive/label controls -> groupboxes -> tab control (bottom)
        // Also keep WS_CLIPSIBLINGS off g_hTabCtrl so it paints the page background under groupboxes.
        HWND groups[] = { g_hKbGroup, g_hMouseGroup, g_hGroupBehavior, g_hGroupAppearance, g_hGroupAudio, g_hGroupUpdates };
        for (HWND grp : groups) {
            if (grp) {
                SetWindowPos(grp, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
        if (g_hTabCtrl) {
            LONG_PTR tabStyle = GetWindowLongPtrW(g_hTabCtrl, GWL_STYLE);
            if (tabStyle & WS_CLIPSIBLINGS) {
                SetWindowLongPtrW(g_hTabCtrl, GWL_STYLE, tabStyle & ~WS_CLIPSIBLINGS);
            }
            SetWindowPos(g_hTabCtrl, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    } else {
        // Light mode: match original Win32 hierarchy so standard SysTabControl32 paints cleanly
        // behind controls without clipping groupboxes or painting over controls.
        HWND mainWnd = g_hTabCtrl ? GetParent(g_hTabCtrl) : nullptr;
        if (mainWnd) {
            for (HWND child = GetWindow(mainWnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                if (child == g_hTabCtrl || child == g_hStatusBar || child == g_hVuWnd) continue;
                LONG_PTR st = GetWindowLongPtrW(child, GWL_STYLE);
                if (st & WS_CLIPSIBLINGS) {
                    SetWindowLongPtrW(child, GWL_STYLE, st & ~WS_CLIPSIBLINGS);
                }
            }
        }
        if (g_hTabCtrl) {
            LONG_PTR tabStyle = GetWindowLongPtrW(g_hTabCtrl, GWL_STYLE);
            if (!(tabStyle & WS_CLIPSIBLINGS)) {
                SetWindowLongPtrW(g_hTabCtrl, GWL_STYLE, tabStyle | WS_CLIPSIBLINGS);
            }
            SetWindowPos(g_hTabCtrl, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
    if (g_hVuWnd) {
        SetWindowPos(g_hVuWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

static void RepositionVuMeter(HWND hWnd) {
    if (!g_hVuWnd || !g_hStatusBar) return;
    RECT rcSb{};
    GetWindowRect(g_hStatusBar, &rcSb);
    int sbH = (int)(rcSb.bottom - rcSb.top);
    MapWindowPoints(HWND_DESKTOP, hWnd, (LPPOINT)&rcSb, 2);
    int sbLeft = std::min(rcSb.left, rcSb.right);
    int sbTop  = std::min(rcSb.top, rcSb.bottom);

    RECT paneRect{};
    SendMessageW(g_hStatusBar, SB_GETRECT, 1, (LPARAM)&paneRect);
    int paneW = paneRect.right - paneRect.left - 4;
    if (paneW < 0) paneW = 0;

    SetWindowPos(g_hVuWnd, HWND_TOP,
        sbLeft + paneRect.left + 2,
        sbTop + 2,
        paneW,
        sbH - 4,
        SWP_NOZORDER);
}

static void LayoutControls(HWND hWnd, UINT dpi) {
    // Design baseline: 96 DPI → scale all pixel values to actual DPI
    auto S = [dpi](int v) { return DpiUtil::Scale(v, dpi); };
    const int W = S(WINDOW_WIDTH);  // scaled design-width reference

    // Status bar: update part widths and trigger auto-resize
    RECT rcClient{};
    GetClientRect(hWnd, &rcClient);
    int clientW = (rcClient.right > 0) ? rcClient.right : W;
    int statwidths[] = { S(160), clientW - S(80), -1 };
    SendMessageW(g_hStatusBar, SB_SETPARTS, 3, (LPARAM)statwidths);
    SendMessageW(g_hStatusBar, WM_SIZE, 0, 0);

    // Tab Control (must stay at HWND_BOTTOM so child-area controls above it are not clipped out)
    SetWindowPos(g_hTabCtrl, HWND_BOTTOM, S(8), S(6), W - S(30), S(490), SWP_NOACTIVATE);

    // --- Sounds Tab: Keyboard Group ---
    SetWindowPos(g_hKbGroup,       NULL, S(16), S(36), W-S(50),   S(130), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbEnable,      NULL, S(28), S(56), S(180),    S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbNewBtn,      NULL, W-S(145), S(53), S(104), S(23),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbPresetLbl,   NULL, S(28), S(83), S(44),     S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbPresetCombo, NULL, S(76), S(80), W-S(351),  S(160), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbFavBtn,      NULL, W-S(271), S(79), S(24),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbInfoBtn,     NULL, W-S(243), S(79), S(24),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbTestBtn,     NULL, W-S(215), S(79), S(28),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbExportBtn,   NULL, W-S(183), S(79), S(54),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbCustomBtn,   NULL, W-S(125), S(79), S(84),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbVolLbl,      NULL, S(28), S(116), S(50),    S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hKbVolSlider,   NULL, S(80), S(114), W-S(131), S(24),  SWP_NOZORDER | SWP_NOACTIVATE);

    // --- Sounds Tab: Mouse Group ---
    SetWindowPos(g_hMouseGroup,       NULL, S(16), S(173), W-S(50),   S(130), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseEnable,      NULL, S(28), S(193), S(180),    S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseNewBtn,      NULL, W-S(145), S(190), S(104), S(23),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMousePresetLbl,   NULL, S(28), S(220), S(44),     S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMousePresetCombo, NULL, S(76), S(217), W-S(351),  S(160), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseFavBtn,      NULL, W-S(271), S(216), S(24),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseInfoBtn,     NULL, W-S(243), S(216), S(24),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseTestBtn,     NULL, W-S(215), S(216), S(28),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseExportBtn,   NULL, W-S(183), S(216), S(54),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseCustomBtn,   NULL, W-S(125), S(216), S(84),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseVolLbl,      NULL, S(28), S(253), S(50),     S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMouseVolSlider,   NULL, S(80), S(251), W-S(131),  S(24),  SWP_NOZORDER | SWP_NOACTIVATE);

    // --- Settings Tab ---
    SetWindowPos(g_hGroupAppearance,     NULL, S(16), S(36),  W-S(50),  S(82),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hThemeLbl,            NULL, S(28), S(58),  S(60),    S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hThemeCombo,          NULL, S(94), S(55),  S(150),   S(100), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hLangLbl,             NULL, S(28), S(88),  S(60),    S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hLangCombo,           NULL, S(94), S(85),  S(240),   S(200), SWP_NOZORDER | SWP_NOACTIVATE);

    SetWindowPos(g_hGroupAudio,          NULL, S(16), S(126), W-S(50),  S(56),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hAudioDeviceLbl,      NULL, S(28), S(148), S(96),    S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hAudioDeviceCombo,    NULL, S(128), S(145), W-S(178), S(200), SWP_NOZORDER | SWP_NOACTIVATE);

    SetWindowPos(g_hGroupBehavior,       NULL, S(16), S(190), W-S(50),  S(188), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hAutoStartChk,        NULL, S(28), S(210), S(280),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hHotkeysBtn,          NULL, W-S(190), S(208), S(142), S(24), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hStartupNotifChk,     NULL, S(28), S(232), S(280),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hIgnoreAutorepeatChk, NULL, S(28), S(254), S(320),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMuteFullscreenChk,   NULL, S(28), S(276), S(340),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMuteExcludedChk,     NULL, S(28), S(300), S(230),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hManageExcludedBtn,   NULL, W-S(190), S(297), S(142), S(24), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hMuteMicChk,          NULL, S(28), S(322), S(340),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hAutoProfileChk,      NULL, S(28), S(346), S(230),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hManageAppProfilesBtn,NULL, W-S(190), S(343), S(142), S(24), SWP_NOZORDER | SWP_NOACTIVATE);

    SetWindowPos(g_hGroupUpdates,        NULL, S(16), S(386), W-S(50),  S(98),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hVersionLbl,          NULL, S(28), S(408), S(200),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hCheckUpdatesBtn,     NULL, W-S(190), S(404), S(142), S(25), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hUpdateStartupChk,    NULL, S(28), S(434), S(300),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hUpdateBgChk,         NULL, S(28), S(456), S(300),   S(20),  SWP_NOZORDER | SWP_NOACTIVATE);

    // --- About Tab ---
    SetWindowPos(g_hAboutLogo,  NULL, (W-S(88))/2, S(45),  S(88), S(88), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hAboutTitle, NULL, S(24), S(140), W-S(66), S(22),     SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hAboutDesc1, NULL, S(24), S(165), W-S(66), S(18),     SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hAboutDesc2, NULL, S(24), S(183), W-S(66), S(18),     SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(g_hAboutCopy,  NULL, S(24), S(215), W-S(66), S(18),     SWP_NOZORDER | SWP_NOACTIVATE);
    {
        int btnW = S(130), btnH = S(28), btnGap = S(8);
        int btnY = S(243);
        int btnStartX = (W - (3*btnW + 2*btnGap)) / 2;
        SetWindowPos(g_hAboutGithubBtn,  NULL, btnStartX,                  btnY, btnW, btnH, SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(g_hAboutDiscordBtn, NULL, btnStartX + btnW + btnGap,   btnY, btnW, btnH, SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(g_hAboutPatreonBtn, NULL, btnStartX + (btnW+btnGap)*2, btnY, btnW, btnH, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // Reposition VU meter over the middle status bar pane
    RepositionVuMeter(hWnd);

    // Ensure proper Z-order (controls above groupboxes above tab control)
    FixControlZOrder();

    // Redraw everything at the new layout
    InvalidateRect(hWnd, NULL, TRUE);
}

int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int nCmdShow) {
    // Enable Per-Monitor DPI Awareness V2 before any window operations
    DpiUtil::EnablePerMonitorDpiAwareness();

    // Ensure only a single instance of the application runs
    HANDLE hSingleInstanceMutex = CreateMutexW(NULL, TRUE, L"Local\\MonkeySounds_SingleInstance_Mutex_9A8B");
    if (GetLastError() == ERROR_ALREADY_EXISTS || hSingleInstanceMutex == NULL) {
        HWND hExistingWnd = FindWindowW(L"MonkeySoundsMainWindow", NULL);
        if (hExistingWnd) {
            ShowWindow(hExistingWnd, SW_SHOW);
            SetForegroundWindow(hExistingWnd);
        }
        if (hSingleInstanceMutex) {
            CloseHandle(hSingleInstanceMutex);
        }
        return 0;
    }

    g_hInstance = hInstance;

    // Common Controls v6 initialization
    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_TAB_CLASSES | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES | ICC_USEREX_CLASSES;
    InitCommonControlsEx(&icex);

    // GDI+ initialization
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

    // Load App Icon — always from embedded PE resource
    g_hAppIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);

    // Load PNG logo from embedded RCDATA resource (IDR_PNG_LOGO)
    // FindResource → LoadResource → LockResource gives us a raw byte pointer;
    // wrap it in an IStream so GDI+ can decode it without touching the filesystem.
    HRSRC hResInfo = FindResourceW(hInstance, MAKEINTRESOURCEW(IDR_PNG_LOGO), RT_RCDATA);
    if (hResInfo) {
        HGLOBAL hResData = LoadResource(hInstance, hResInfo);
        if (hResData) {
            void*  pData = LockResource(hResData);
            DWORD  nSize = SizeofResource(hInstance, hResInfo);
            if (pData && nSize > 0) {
                IStream* pStream = SHCreateMemStream(static_cast<const BYTE*>(pData), nSize);
                if (pStream) {
                    g_pMonkeySoundsImage = Gdiplus::Image::FromStream(pStream);
                    pStream->Release();
                }
            }
            // No FreeResource/UnlockResource needed — PE resources are memory-mapped
        }
    }

    // Initialize COM (required for WASAPI microphone detection via IMMDeviceEnumerator)
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    // Initialize Audio Engine
    AudioEngine::GetInstance().Initialize();

    // Load App Settings
    AppSettings::GetInstance().Load();
    const auto& config = AppSettings::GetInstance().GetConfig();

    Lang::Load(config.language);

    WindowsTheme::SetSettingsHandlers(
        []() -> std::string { return AppSettings::GetInstance().GetConfig().theme; },
        [](const std::string& val) {
            AppSettings::GetInstance().GetConfig().theme = val;
            AppSettings::GetInstance().Save();
        }
    );
    WindowsTheme::Initialize();

    AudioEngine::GetInstance().SetKeyboardEnabled(config.keyboardEnabled);
    AudioEngine::GetInstance().SetMouseEnabled(config.mouseEnabled);
    AudioEngine::GetInstance().SetKeyboardVolume(config.keyboardVolume);
    AudioEngine::GetInstance().SetMouseVolume(config.mouseVolume);
    if (!config.audioDeviceId.empty()) {
        AudioEngine::GetInstance().SetOutputDevice(config.audioDeviceId);
    }
    InputHook::GetInstance().SetIgnoreAutorepeat(config.ignoreKeyAutorepeat);

    // Scan profiles
    g_kbProfiles = AudioEngine::GetInstance().ScanKeyboardProfiles();
    g_mouseProfiles = AudioEngine::GetInstance().ScanMouseProfiles();

    // Load default or configured keyboard profile
    bool kbLoaded = false;
    if (!config.keyboardProfilePath.empty() && fs::exists(config.keyboardProfilePath)) {
        kbLoaded = AudioEngine::GetInstance().LoadKeyboardProfile(config.keyboardProfilePath);
    }
    if (!kbLoaded && !g_kbProfiles.empty()) {
        AudioEngine::GetInstance().LoadKeyboardProfile(g_kbProfiles[0].profileJsonPath);
    }

    // Load default or configured mouse profile
    bool mouseLoaded = false;
    if (!config.mouseProfilePath.empty() && fs::exists(config.mouseProfilePath)) {
        mouseLoaded = AudioEngine::GetInstance().LoadMouseProfile(config.mouseProfilePath);
    }
    if (!mouseLoaded && !g_mouseProfiles.empty()) {
        AudioEngine::GetInstance().LoadMouseProfile(g_mouseProfiles[0].profileJsonPath);
    }

    g_baseKbProfilePath    = AudioEngine::GetInstance().GetCurrentKeyboardProfilePath();
    g_baseMouseProfilePath = AudioEngine::GetInstance().GetCurrentMouseProfilePath();

    // Install Input Hooks
    InputHook::GetInstance().InstallHooks(hInstance);

    // Fonts are created in WM_CREATE after the window DPI is known

    g_hTabBgBrush = CreateSolidBrush(RGB(249, 249, 249));

    // Register Window Class
    WNDCLASSEXW wcex = {};
    wcex.cbSize = sizeof(WNDCLASSEX);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WndProc;
    wcex.hInstance = hInstance;
    wcex.hIcon = g_hAppIcon;
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = WindowsTheme::IsUsingDarkMode() ? WindowsTheme::GetDarkBackgroundBrush() : g_hTabBgBrush;
    wcex.lpszClassName = L"MonkeySoundsMainWindow";
    wcex.hIconSm = g_hAppIcon;
    RegisterClassExW(&wcex);

    // Calculate window rectangle at bottom-right of the usable screen work area
    RECT rcWorkArea;
    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &rcWorkArea, 0)) {
        rcWorkArea.left = 0;
        rcWorkArea.top = 0;
        rcWorkArea.right = GetSystemMetrics(SM_CXSCREEN);
        rcWorkArea.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    // Scale window size to the primary monitor DPI
    UINT initDpi = GetDpiForSystem();
    int scaledW = DpiUtil::Scale(WINDOW_WIDTH, initDpi);
    int scaledH = DpiUtil::Scale(WINDOW_HEIGHT, initDpi);
    int posX = rcWorkArea.right - scaledW - 12;
    int posY = rcWorkArea.bottom - scaledH - 12;

    HWND hWnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        L"MonkeySoundsMainWindow",
        L"MonkeySounds",
        WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
        posX, posY, scaledW, scaledH,
        nullptr, nullptr, hInstance, nullptr
    );

    if (!hWnd) return FALSE;
    g_hMainWnd = hWnd;

    // Add System Tray Icon
    NOTIFYICONDATA nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATA);
    nid.hWnd = hWnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = g_hAppIcon;
    wcscpy_s(nid.szTip, L"MonkeySounds");
    Shell_NotifyIconW(NIM_ADD, &nid);

    // Start automatically hidden to tray
    ShowWindow(hWnd, SW_HIDE);
    UpdateWindow(hWnd);

    // Show startup balloon notification if enabled
    if (AppSettings::GetInstance().GetConfig().showStartupNotification) {
        NOTIFYICONDATA nidBalloon = {};
        nidBalloon.cbSize = sizeof(NOTIFYICONDATA);
        nidBalloon.hWnd = hWnd;
        nidBalloon.uID = 1;
        nidBalloon.uFlags = NIF_INFO;
        nidBalloon.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
        nidBalloon.uTimeout = 4000;
        wcscpy_s(nidBalloon.szInfoTitle, TR("tray.balloon.title"));
        wcscpy_s(nidBalloon.szInfo, TR("tray.balloon.body"));
        Shell_NotifyIconW(NIM_MODIFY, &nidBalloon);
    }

    // Main message loop
    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    // Cleanup Tray Icon
    Shell_NotifyIconW(NIM_DELETE, &nid);

    // Uninstall hooks and audio
    InputHook::GetInstance().UninstallHooks();
    AudioEngine::GetInstance().Shutdown();

    if (g_pMonkeySoundsImage) delete g_pMonkeySoundsImage;
    if (g_hFontNormal) DeleteObject(g_hFontNormal);
    if (g_hFontBold) DeleteObject(g_hFontBold);
    if (g_hFontTitle) DeleteObject(g_hFontTitle);
    if (g_hFontMono) DeleteObject(g_hFontMono);
    if (g_hFontIcon) DeleteObject(g_hFontIcon);
    if (g_hTabBgBrush) DeleteObject(g_hTabBgBrush);

    if (hSingleInstanceMutex) {
        ReleaseMutex(hSingleInstanceMutex);
        CloseHandle(hSingleInstanceMutex);
    }

    Gdiplus::GdiplusShutdown(gdiplusToken);
    return (int)msg.wParam;
}

void SetControlFont(HWND hWndCtrl, HFONT hFont) {
    if (hWndCtrl && hFont) {
        SendMessageW(hWndCtrl, WM_SETFONT, (WPARAM)hFont, TRUE);
    }
}

void CreateControls(HWND hWnd) {
    // 1. Tab Control
    g_hTabCtrl = CreateWindowExW(
        0, WC_TABCONTROL, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        8, 6, WINDOW_WIDTH - 30, 310,
        hWnd, (HMENU)IDC_TAB_CONTROL, g_hInstance, NULL
    );
    SetControlFont(g_hTabCtrl, g_hFontNormal);

    TCITEMW tie = {};
    tie.mask = TCIF_TEXT;
    tie.pszText = (LPWSTR)TR("tab.sounds");
    TabCtrl_InsertItem(g_hTabCtrl, 0, &tie);
    tie.pszText = (LPWSTR)TR("tab.settings");
    TabCtrl_InsertItem(g_hTabCtrl, 1, &tie);
    tie.pszText = (LPWSTR)TR("tab.about");
    TabCtrl_InsertItem(g_hTabCtrl, 2, &tie);

    // --- TAB 1: SOUNDS ---
    // Keyboard Group
    g_hKbGroup = CreateWindowExW(
        WS_EX_TRANSPARENT, L"BUTTON", TR("sounds.keyboard.group"),
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        16, 36, WINDOW_WIDTH - 50, 130,
        hWnd, (HMENU)IDC_GB_KEYBOARD, g_hInstance, NULL
    );
    SetControlFont(g_hKbGroup, g_hFontBold);

    g_hKbEnable = CreateWindowExW(
        0, L"BUTTON", TR("sounds.keyboard.enable"),
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        28, 56, 180, 20,
        hWnd, (HMENU)IDC_CHK_KB_ENABLE, g_hInstance, NULL
    );
    SetControlFont(g_hKbEnable, g_hFontNormal);

    g_hKbNewBtn = CreateWindowExW(
        0, L"BUTTON", TR("sounds.keyboard.newprofile"),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 145, 53, 104, 23,
        hWnd, (HMENU)IDC_BTN_KB_NEW, g_hInstance, NULL
    );
    SetControlFont(g_hKbNewBtn, g_hFontNormal);

    g_hKbPresetLbl = CreateWindowExW(
        0, L"STATIC", TR("sounds.keyboard.preset"),
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        28, 83, 44, 20,
        hWnd, (HMENU)IDC_LBL_KB_PRESET, g_hInstance, NULL
    );
    SetControlFont(g_hKbPresetLbl, g_hFontNormal);

    g_hKbPresetCombo = CreateWindowExW(
        0, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        76, 80, WINDOW_WIDTH - 351, 160,
        hWnd, (HMENU)IDC_COMBO_KB_PRESET, g_hInstance, NULL
    );
    SetControlFont(g_hKbPresetCombo, g_hFontNormal);

    // Favourite toggle button (★ / ☆)
    g_hKbFavBtn = CreateWindowExW(
        0, L"BUTTON", L"\u2606",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 271, 79, 24, 24,
        hWnd, (HMENU)IDC_BTN_KB_FAVORITE, g_hInstance, NULL
    );
    SetControlFont(g_hKbFavBtn, g_hFontNormal);

    // Info button
    g_hKbInfoBtn = CreateWindowExW(
        0, L"BUTTON", L"\uE946",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 243, 79, 24, 24,
        hWnd, (HMENU)IDC_BTN_KB_INFO, g_hInstance, NULL
    );
    SetControlFont(g_hKbInfoBtn, g_hFontIcon);

    // Play button
    g_hKbTestBtn = CreateWindowExW(
        0, L"BUTTON", L"\u25B6",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 215, 79, 28, 24,
        hWnd, (HMENU)IDC_BTN_KB_TEST, g_hInstance, NULL
    );
    SetControlFont(g_hKbTestBtn, g_hFontNormal);

    // Export button
    g_hKbExportBtn = CreateWindowExW(
        0, L"BUTTON", TR("sounds.keyboard.export"),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 183, 79, 54, 24,
        hWnd, (HMENU)IDC_BTN_KB_EXPORT, g_hInstance, NULL
    );
    SetControlFont(g_hKbExportBtn, g_hFontNormal);

    // Import ZIP button
    g_hKbCustomBtn = CreateWindowExW(
        0, L"BUTTON", TR("sounds.keyboard.import"),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 125, 79, 84, 24,
        hWnd, (HMENU)IDC_BTN_KB_CUSTOM, g_hInstance, NULL
    );
    SetControlFont(g_hKbCustomBtn, g_hFontNormal);

    g_hKbVolLbl = CreateWindowExW(
        0, L"STATIC", TR("sounds.keyboard.volume"),
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        28, 116, 50, 20,
        hWnd, (HMENU)IDC_LBL_KB_VOLUME, g_hInstance, NULL
    );
    SetControlFont(g_hKbVolLbl, g_hFontNormal);

    g_hKbVolSlider = CreateWindowExW(
        0, TRACKBAR_CLASS, L"",
        WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
        80, 114, WINDOW_WIDTH - 131, 24,
        hWnd, (HMENU)IDC_SLIDER_KB_VOLUME, g_hInstance, NULL
    );
    SendMessageW(g_hKbVolSlider, TBM_SETRANGE, TRUE, MAKELONG(0, 100));

    // Mouse Group
    g_hMouseGroup = CreateWindowExW(
        WS_EX_TRANSPARENT, L"BUTTON", TR("sounds.mouse.group"),
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        16, 173, WINDOW_WIDTH - 50, 130,
        hWnd, (HMENU)IDC_GB_MOUSE, g_hInstance, NULL
    );
    SetControlFont(g_hMouseGroup, g_hFontBold);

    g_hMouseEnable = CreateWindowExW(
        0, L"BUTTON", TR("sounds.mouse.enable"),
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        28, 193, 180, 20,
        hWnd, (HMENU)IDC_CHK_MOUSE_ENABLE, g_hInstance, NULL
    );
    SetControlFont(g_hMouseEnable, g_hFontNormal);

    g_hMouseNewBtn = CreateWindowExW(
        0, L"BUTTON", TR("sounds.mouse.newprofile"),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 145, 190, 104, 23,
        hWnd, (HMENU)IDC_BTN_MOUSE_NEW, g_hInstance, NULL
    );
    SetControlFont(g_hMouseNewBtn, g_hFontNormal);

    g_hMousePresetLbl = CreateWindowExW(
        0, L"STATIC", TR("sounds.mouse.preset"),
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        28, 220, 44, 20,
        hWnd, (HMENU)IDC_LBL_MOUSE_PRESET, g_hInstance, NULL
    );
    SetControlFont(g_hMousePresetLbl, g_hFontNormal);

    g_hMousePresetCombo = CreateWindowExW(
        0, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        76, 217, WINDOW_WIDTH - 351, 160,
        hWnd, (HMENU)IDC_COMBO_MOUSE_PRESET, g_hInstance, NULL
    );
    SetControlFont(g_hMousePresetCombo, g_hFontNormal);

    // Favourite toggle button (★ / ☆)
    g_hMouseFavBtn = CreateWindowExW(
        0, L"BUTTON", L"\u2606",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 271, 216, 24, 24,
        hWnd, (HMENU)IDC_BTN_MOUSE_FAVORITE, g_hInstance, NULL
    );
    SetControlFont(g_hMouseFavBtn, g_hFontNormal);

    // Info button
    g_hMouseInfoBtn = CreateWindowExW(
        0, L"BUTTON", L"\uE946",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 243, 216, 24, 24,
        hWnd, (HMENU)IDC_BTN_MOUSE_INFO, g_hInstance, NULL
    );
    SetControlFont(g_hMouseInfoBtn, g_hFontIcon);

    // Play button
    g_hMouseTestBtn = CreateWindowExW(
        0, L"BUTTON", L"\u25B6",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 215, 216, 28, 24,
        hWnd, (HMENU)IDC_BTN_MOUSE_TEST, g_hInstance, NULL
    );
    SetControlFont(g_hMouseTestBtn, g_hFontNormal);

    // Export button
    g_hMouseExportBtn = CreateWindowExW(
        0, L"BUTTON", TR("sounds.mouse.export"),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 183, 216, 54, 24,
        hWnd, (HMENU)IDC_BTN_MOUSE_EXPORT, g_hInstance, NULL
    );
    SetControlFont(g_hMouseExportBtn, g_hFontNormal);

    // Import ZIP button
    g_hMouseCustomBtn = CreateWindowExW(
        0, L"BUTTON", TR("sounds.mouse.import"),
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        WINDOW_WIDTH - 125, 216, 84, 24,
        hWnd, (HMENU)IDC_BTN_MOUSE_CUSTOM, g_hInstance, NULL
    );
    SetControlFont(g_hMouseCustomBtn, g_hFontNormal);

    g_hMouseVolLbl = CreateWindowExW(
        0, L"STATIC", TR("sounds.mouse.volume"),
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        28, 253, 50, 20,
        hWnd, (HMENU)IDC_LBL_MOUSE_VOLUME, g_hInstance, NULL
    );
    SetControlFont(g_hMouseVolLbl, g_hFontNormal);

    g_hMouseVolSlider = CreateWindowExW(
        0, TRACKBAR_CLASS, L"",
        WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
        80, 251, WINDOW_WIDTH - 131, 24,
        hWnd, (HMENU)IDC_SLIDER_MOUSE_VOLUME, g_hInstance, NULL
    );
    SendMessageW(g_hMouseVolSlider, TBM_SETRANGE, TRUE, MAKELONG(0, 100));

    // --- TAB 2: SETTINGS ---
    g_hGroupAppearance = CreateWindowExW(
        WS_EX_TRANSPARENT, L"BUTTON", TR("settings.group.appearance"),
        WS_CHILD | BS_GROUPBOX,
        16, 36, WINDOW_WIDTH - 50, 82,
        hWnd, (HMENU)IDC_GB_APPEARANCE, g_hInstance, NULL
    );
    SetControlFont(g_hGroupAppearance, g_hFontBold);

    g_hThemeLbl = CreateWindowExW(
        0, L"STATIC", TR("settings.theme"),
        WS_CHILD | SS_LEFT,
        28, 58, 60, 20,
        hWnd, (HMENU)IDC_LBL_THEME, g_hInstance, NULL
    );
    SetControlFont(g_hThemeLbl, g_hFontNormal);

    g_hThemeCombo = CreateWindowExW(
        0, L"COMBOBOX", L"",
        WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        94, 55, 150, 100,
        hWnd, (HMENU)IDC_COMBO_THEME, g_hInstance, NULL
    );
    SetControlFont(g_hThemeCombo, g_hFontNormal);
    SendMessageW(g_hThemeCombo, CB_ADDSTRING, 0, (LPARAM)TR("settings.theme.system"));
    SendMessageW(g_hThemeCombo, CB_ADDSTRING, 0, (LPARAM)TR("settings.theme.light"));
    SendMessageW(g_hThemeCombo, CB_ADDSTRING, 0, (LPARAM)TR("settings.theme.dark"));

    g_hLangLbl = CreateWindowExW(
        0, L"STATIC", TR("settings.language"),
        WS_CHILD | SS_LEFT,
        28, 88, 60, 20,
        hWnd, (HMENU)IDC_LBL_LANG, g_hInstance, NULL
    );
    SetControlFont(g_hLangLbl, g_hFontNormal);

    g_hLangCombo = CreateWindowExW(
        0, L"COMBOBOX", L"",
        WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        94, 85, 240, 200,
        hWnd, (HMENU)IDC_COMBO_LANG, g_hInstance, NULL
    );
    SetControlFont(g_hLangCombo, g_hFontNormal);
    for (int i = 0; i < Lang::kLocaleCount; ++i) {
        SendMessageW(g_hLangCombo, CB_ADDSTRING, 0, (LPARAM)Lang::kSupportedLocaleNames[i]);
    }

    g_hGroupAudio = CreateWindowExW(
        WS_EX_TRANSPARENT, L"BUTTON", TR("settings.group.audio"),
        WS_CHILD | BS_GROUPBOX,
        16, 126, WINDOW_WIDTH - 50, 56,
        hWnd, (HMENU)IDC_GB_AUDIO, g_hInstance, NULL
    );
    SetControlFont(g_hGroupAudio, g_hFontBold);

    g_hAudioDeviceLbl = CreateWindowExW(
        0, L"STATIC", TR("settings.audioDevice"),
        WS_CHILD | SS_LEFT,
        28, 148, 96, 20,
        hWnd, (HMENU)IDC_LBL_AUDIO_DEVICE, g_hInstance, NULL
    );
    SetControlFont(g_hAudioDeviceLbl, g_hFontNormal);

    g_hAudioDeviceCombo = CreateWindowExW(
        0, L"COMBOBOX", L"",
        WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        128, 145, WINDOW_WIDTH - 178, 200,
        hWnd, (HMENU)IDC_COMBO_AUDIO_DEVICE, g_hInstance, NULL
    );
    SetControlFont(g_hAudioDeviceCombo, g_hFontNormal);

    g_hGroupBehavior = CreateWindowExW(
        WS_EX_TRANSPARENT, L"BUTTON", TR("settings.group.behavior"),
        WS_CHILD | BS_GROUPBOX,
        16, 126, WINDOW_WIDTH - 50, 92,
        hWnd, (HMENU)IDC_GB_BEHAVIOR, g_hInstance, NULL
    );
    SetControlFont(g_hGroupBehavior, g_hFontBold);

    g_hAutoStartChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.autoStart"),
        WS_CHILD | BS_AUTOCHECKBOX,
        28, 146, 280, 20,
        hWnd, (HMENU)IDC_CHK_AUTOSTART, g_hInstance, NULL
    );
    SetControlFont(g_hAutoStartChk, g_hFontNormal);

    g_hStartupNotifChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.startupNotif"),
        WS_CHILD | BS_AUTOCHECKBOX,
        28, 168, 280, 20,
        hWnd, (HMENU)IDC_CHK_STARTUP_NOTIF, g_hInstance, NULL
    );
    SetControlFont(g_hStartupNotifChk, g_hFontNormal);

    g_hIgnoreAutorepeatChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.ignoreAutorepeat"),
        WS_CHILD | BS_AUTOCHECKBOX,
        28, 254, 320, 20,
        hWnd, (HMENU)IDC_CHK_IGNORE_AUTOREPEAT, g_hInstance, NULL
    );
    SetControlFont(g_hIgnoreAutorepeatChk, g_hFontNormal);

    g_hMuteFullscreenChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.muteFullscreen"),
        WS_CHILD | BS_AUTOCHECKBOX,
        28, 276, 340, 20,
        hWnd, (HMENU)IDC_CHK_MUTE_FULLSCREEN, g_hInstance, NULL
    );
    SetControlFont(g_hMuteFullscreenChk, g_hFontNormal);

    g_hMuteExcludedChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.muteExcluded"),
        WS_CHILD | BS_AUTOCHECKBOX,
        28, 300, 230, 20,
        hWnd, (HMENU)IDC_CHK_MUTE_EXCLUDED, g_hInstance, NULL
    );
    SetControlFont(g_hMuteExcludedChk, g_hFontNormal);

    g_hManageExcludedBtn = CreateWindowExW(
        0, L"BUTTON", TR("settings.manageExcluded"),
        WS_CHILD | BS_PUSHBUTTON,
        WINDOW_WIDTH - 190, 297, 142, 24,
        hWnd, (HMENU)IDC_BTN_EXCLUDED_APPS, g_hInstance, NULL
    );
    SetControlFont(g_hManageExcludedBtn, g_hFontNormal);

    g_hMuteMicChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.muteMic"),
        WS_CHILD | BS_AUTOCHECKBOX | BS_MULTILINE,
        28, 322, 340, 20,
        hWnd, (HMENU)IDC_CHK_MUTE_MIC, g_hInstance, NULL
    );
    SetControlFont(g_hMuteMicChk, g_hFontNormal);

    g_hAutoProfileChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.autoProfile"),
        WS_CHILD | BS_AUTOCHECKBOX,
        28, 346, 230, 20,
        hWnd, (HMENU)(INT_PTR)IDC_CHK_AUTO_PROFILE, g_hInstance, NULL
    );
    SetControlFont(g_hAutoProfileChk, g_hFontNormal);

    g_hManageAppProfilesBtn = CreateWindowExW(
        0, L"BUTTON", TR("settings.manageAppProfiles"),
        WS_CHILD | BS_PUSHBUTTON,
        WINDOW_WIDTH - 190, 343, 142, 24,
        hWnd, (HMENU)(INT_PTR)IDC_BTN_APP_PROFILES, g_hInstance, NULL
    );
    SetControlFont(g_hManageAppProfilesBtn, g_hFontNormal);

    g_hHotkeysBtn = CreateWindowExW(
        0, L"BUTTON", TR("settings.hotkeys"),
        WS_CHILD | BS_PUSHBUTTON,
        WINDOW_WIDTH - 190, 208, 142, 24,
        hWnd, (HMENU)IDC_BTN_GLOBAL_HOTKEYS, g_hInstance, NULL
    );
    SetControlFont(g_hHotkeysBtn, g_hFontNormal);

    g_hGroupUpdates = CreateWindowExW(
        WS_EX_TRANSPARENT, L"BUTTON", TR("settings.group.updates"),
        WS_CHILD | BS_GROUPBOX,
        16, 226, WINDOW_WIDTH - 50, 98,
        hWnd, (HMENU)IDC_GB_UPDATES, g_hInstance, NULL
    );
    SetControlFont(g_hGroupUpdates, g_hFontBold);

    g_hVersionLbl = CreateWindowExW(
        0, L"STATIC", (TRS("settings.version") + Utils::GetAppVersion()).c_str(),
        WS_CHILD | SS_LEFT,
        28, 248, 200, 20,
        hWnd, (HMENU)IDC_LBL_VERSION, g_hInstance, NULL
    );
    SetControlFont(g_hVersionLbl, g_hFontNormal);

    g_hCheckUpdatesBtn = CreateWindowExW(
        0, L"BUTTON", TR("settings.checkUpdates"),
        WS_CHILD | BS_PUSHBUTTON,
        WINDOW_WIDTH - 190, 244, 142, 25,
        hWnd, (HMENU)IDC_BTN_CHECK_UPDATES, g_hInstance, NULL
    );
    SetControlFont(g_hCheckUpdatesBtn, g_hFontNormal);

    g_hUpdateStartupChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.updateOnStartup"),
        WS_CHILD | BS_AUTOCHECKBOX,
        28, 274, 300, 20,
        hWnd, (HMENU)IDC_CHK_UPDATE_STARTUP, g_hInstance, NULL
    );
    SetControlFont(g_hUpdateStartupChk, g_hFontNormal);

    g_hUpdateBgChk = CreateWindowExW(
        0, L"BUTTON", TR("settings.updateInBackground"),
        WS_CHILD | BS_AUTOCHECKBOX,
        28, 296, 300, 20,
        hWnd, (HMENU)IDC_CHK_UPDATE_BG, g_hInstance, NULL
    );
    SetControlFont(g_hUpdateBgChk, g_hFontNormal);

    // --- TAB 3: ABOUT ---
    g_hAboutLogo = CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | SS_OWNERDRAW,
        (WINDOW_WIDTH - 88) / 2, 45, 88, 88,
        hWnd, (HMENU)IDC_STATIC_ABOUT_LOGO, g_hInstance, NULL
    );

    g_hAboutTitle = CreateWindowExW(
        0, L"STATIC", TR("about.title"),
        WS_CHILD | SS_CENTER,
        20, 140, WINDOW_WIDTH - 40, 22,
        hWnd, (HMENU)IDC_STATIC_ABOUT_TITLE, g_hInstance, NULL
    );
    SetControlFont(g_hAboutTitle, g_hFontTitle);

    g_hAboutDesc1 = CreateWindowExW(
        0, L"STATIC", TR("about.desc1"),
        WS_CHILD | SS_CENTER,
        20, 165, WINDOW_WIDTH - 40, 18,
        hWnd, (HMENU)IDC_STATIC_ABOUT_DESC1, g_hInstance, NULL
    );
    SetControlFont(g_hAboutDesc1, g_hFontNormal);

    g_hAboutDesc2 = CreateWindowExW(
        0, L"STATIC", TR("about.desc2"),
        WS_CHILD | SS_CENTER,
        20, 183, WINDOW_WIDTH - 40, 18,
        hWnd, (HMENU)IDC_STATIC_ABOUT_DESC2, g_hInstance, NULL
    );
    SetControlFont(g_hAboutDesc2, g_hFontNormal);

    g_hAboutCopy = CreateWindowExW(
        0, L"STATIC", TR("about.copy"),
        WS_CHILD | SS_CENTER,
        20, 215, WINDOW_WIDTH - 40, 18,
        hWnd, (HMENU)IDC_STATIC_ABOUT_COPY, g_hInstance, NULL
    );
    SetControlFont(g_hAboutCopy, g_hFontMono);

    // Social / support buttons — centered row below copyright
    // Total width: 3 * 130 + 2 * 8 = 406px, start x = (WINDOW_WIDTH - 406) / 2
    int btnW = 130, btnH = 28, btnGap = 8;
    int btnY = 243;
    int btnStartX = (WINDOW_WIDTH - (3 * btnW + 2 * btnGap)) / 2;

    g_hAboutGithubBtn = CreateWindowExW(
        0, L"BUTTON", TR("about.github"),
        WS_CHILD | BS_PUSHBUTTON,
        btnStartX, btnY, btnW, btnH,
        hWnd, (HMENU)IDC_BTN_GITHUB, g_hInstance, NULL
    );
    SetControlFont(g_hAboutGithubBtn, g_hFontNormal);

    g_hAboutDiscordBtn = CreateWindowExW(
        0, L"BUTTON", TR("about.discord"),
        WS_CHILD | BS_PUSHBUTTON,
        btnStartX + btnW + btnGap, btnY, btnW, btnH,
        hWnd, (HMENU)IDC_BTN_DISCORD, g_hInstance, NULL
    );
    SetControlFont(g_hAboutDiscordBtn, g_hFontNormal);

    g_hAboutPatreonBtn = CreateWindowExW(
        0, L"BUTTON", TR("about.patreon"),
        WS_CHILD | BS_PUSHBUTTON,
        btnStartX + (btnW + btnGap) * 2, btnY, btnW, btnH,
        hWnd, (HMENU)IDC_BTN_PATREON, g_hInstance, NULL
    );
    SetControlFont(g_hAboutPatreonBtn, g_hFontNormal);

    // --- Status Bar ---
    g_hStatusBar = CreateWindowExW(
        0, STATUSCLASSNAME, L"",
        WS_CHILD | WS_VISIBLE,
        0, 0, 0, 0,
        hWnd, (HMENU)IDC_STATUSBAR, g_hInstance, NULL
    );
    SetControlFont(g_hStatusBar, g_hFontMono);

    // 3 parts: [left text (160px) | VU meter | CPU % (fixed 90px right pane)]
    // -1 means the last pane stretches to the window edge.
    // We anchor the second pane so the CPU pane is always >= 90px wide.
    int statwidths[] = { 160, WINDOW_WIDTH - 92, -1 };
    SendMessageW(g_hStatusBar, SB_SETPARTS, 3, (LPARAM)statwidths);
    SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.ready"));
    SendMessageW(g_hStatusBar, SB_SETTEXTW, 2, (LPARAM)L" CPU: 0%");

    // VU meter — owner-draw static that lives over the middle status bar pane
    g_hVuBgBrush = CreateSolidBrush(RGB(30,30,30));
    g_hVuWnd = CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
        163, 0, WINDOW_WIDTH - 88 - 163, 20,   // positioned over middle pane; y/h adjusted after SB sizes
        hWnd, (HMENU)IDC_VU_METER, g_hInstance, NULL
    );

    // Apply DPI-aware layout (positions, status bar widths, VU meter) for the actual window DPI
    LayoutControls(hWnd, DpiUtil::GetWindowDpi(hWnd));
}

void UpdateTabVisibility(int tabIndex) {
    g_activeTab = tabIndex;

    if (g_hMainWnd) {
        SendMessageW(g_hMainWnd, WM_SETREDRAW, FALSE, 0);
    }

    // Tab 0: Sounds
    int showSounds = (tabIndex == 0) ? SW_SHOW : SW_HIDE;
    ShowWindow(g_hKbGroup, showSounds);
    ShowWindow(g_hKbEnable, showSounds);
    ShowWindow(g_hKbNewBtn, showSounds);
    ShowWindow(g_hKbPresetLbl, showSounds);
    ShowWindow(g_hKbPresetCombo, showSounds);
    ShowWindow(g_hKbTestBtn, showSounds);
    ShowWindow(g_hKbInfoBtn, showSounds);
    ShowWindow(g_hKbExportBtn, showSounds);
    ShowWindow(g_hKbFavBtn, showSounds);
    ShowWindow(g_hKbCustomBtn, showSounds);
    ShowWindow(g_hKbVolLbl, showSounds);
    ShowWindow(g_hKbVolSlider, showSounds);

    ShowWindow(g_hMouseGroup, showSounds);
    ShowWindow(g_hMouseEnable, showSounds);
    ShowWindow(g_hMouseNewBtn, showSounds);
    ShowWindow(g_hMousePresetLbl, showSounds);
    ShowWindow(g_hMousePresetCombo, showSounds);
    ShowWindow(g_hMouseTestBtn, showSounds);
    ShowWindow(g_hMouseInfoBtn, showSounds);
    ShowWindow(g_hMouseExportBtn, showSounds);
    ShowWindow(g_hMouseFavBtn, showSounds);
    ShowWindow(g_hMouseCustomBtn, showSounds);
    ShowWindow(g_hMouseVolLbl, showSounds);
    ShowWindow(g_hMouseVolSlider, showSounds);

    // Tab 1: Settings
    int showSettings = (tabIndex == 1) ? SW_SHOW : SW_HIDE;
    ShowWindow(g_hGroupBehavior, showSettings);
    ShowWindow(g_hAutoStartChk, showSettings);
    ShowWindow(g_hStartupNotifChk, showSettings);
    ShowWindow(g_hIgnoreAutorepeatChk, showSettings);
    ShowWindow(g_hMuteFullscreenChk, showSettings);
    ShowWindow(g_hMuteExcludedChk, showSettings);
    ShowWindow(g_hManageExcludedBtn, showSettings);
    ShowWindow(g_hMuteMicChk, showSettings);
    ShowWindow(g_hAutoProfileChk, showSettings);
    ShowWindow(g_hManageAppProfilesBtn, showSettings);
    ShowWindow(g_hHotkeysBtn, showSettings);
    ShowWindow(g_hGroupAppearance, showSettings);
    ShowWindow(g_hThemeLbl, showSettings);
    ShowWindow(g_hThemeCombo, showSettings);
    ShowWindow(g_hLangLbl, showSettings);
    ShowWindow(g_hLangCombo, showSettings);
    ShowWindow(g_hGroupAudio, showSettings);
    ShowWindow(g_hAudioDeviceLbl, showSettings);
    ShowWindow(g_hAudioDeviceCombo, showSettings);
    ShowWindow(g_hGroupUpdates, showSettings);
    ShowWindow(g_hVersionLbl, showSettings);
    ShowWindow(g_hCheckUpdatesBtn, showSettings);
    ShowWindow(g_hUpdateStartupChk, showSettings);
    ShowWindow(g_hUpdateBgChk, showSettings);

    // Tab 2: About
    int showAbout = (tabIndex == 2) ? SW_SHOW : SW_HIDE;
    ShowWindow(g_hAboutLogo, showAbout);
    ShowWindow(g_hAboutTitle, showAbout);
    ShowWindow(g_hAboutDesc1, showAbout);
    ShowWindow(g_hAboutDesc2, showAbout);
    ShowWindow(g_hAboutCopy, showAbout);
    ShowWindow(g_hAboutGithubBtn, showAbout);
    ShowWindow(g_hAboutDiscordBtn, showAbout);
    ShowWindow(g_hAboutPatreonBtn, showAbout);

    FixControlZOrder();

    if (g_hMainWnd) {
        SendMessageW(g_hMainWnd, WM_SETREDRAW, TRUE, 0);
        RedrawWindow(g_hMainWnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

void PopulatePresets() {
    const auto& cfg = AppSettings::GetInstance().GetConfig();

    // ---- Keyboard ----
    SendMessageW(g_hKbPresetCombo, CB_RESETCONTENT, 0, 0);

    std::wstring currentKbPath = AudioEngine::GetInstance().GetCurrentKeyboardProfilePath();
    int selKbIndex = 0;
    int comboIdx = 0;

    // Favorites first (★ prefix)
    for (size_t i = 0; i < g_kbProfiles.size(); ++i) {
        const auto& p = g_kbProfiles[i];
        bool isFav = false;
        for (auto& f : cfg.kbFavorites)
            if (_wcsicmp(f.c_str(), p.profileJsonPath.c_str()) == 0) { isFav = true; break; }
        if (!isFav) continue;

        std::wstring label = L"\u2605 " + Utils::Utf8ToWide(p.name);
        SendMessageW(g_hKbPresetCombo, CB_ADDSTRING, 0, (LPARAM)label.c_str());
        // store original index so we can retrieve the profile later
        SendMessageW(g_hKbPresetCombo, CB_SETITEMDATA, comboIdx, (LPARAM)i);
        if (!currentKbPath.empty() && _wcsicmp(currentKbPath.c_str(), p.profileJsonPath.c_str()) == 0)
            selKbIndex = comboIdx;
        ++comboIdx;
    }

    // Rest (non-favorites)
    for (size_t i = 0; i < g_kbProfiles.size(); ++i) {
        const auto& p = g_kbProfiles[i];
        bool isFav = false;
        for (auto& f : cfg.kbFavorites)
            if (_wcsicmp(f.c_str(), p.profileJsonPath.c_str()) == 0) { isFav = true; break; }
        if (isFav) continue;

        std::wstring label = Utils::Utf8ToWide(p.name);
        SendMessageW(g_hKbPresetCombo, CB_ADDSTRING, 0, (LPARAM)label.c_str());
        SendMessageW(g_hKbPresetCombo, CB_SETITEMDATA, comboIdx, (LPARAM)i);
        if (!currentKbPath.empty() && _wcsicmp(currentKbPath.c_str(), p.profileJsonPath.c_str()) == 0)
            selKbIndex = comboIdx;
        ++comboIdx;
    }
    SendMessageW(g_hKbPresetCombo, CB_SETCURSEL, selKbIndex, 0);

    // ---- Mouse ----
    SendMessageW(g_hMousePresetCombo, CB_RESETCONTENT, 0, 0);

    std::wstring currentMousePath = AudioEngine::GetInstance().GetCurrentMouseProfilePath();
    int selMouseIndex = 0;
    comboIdx = 0;

    // Favorites first
    for (size_t i = 0; i < g_mouseProfiles.size(); ++i) {
        const auto& p = g_mouseProfiles[i];
        bool isFav = false;
        for (auto& f : cfg.mouseFavorites)
            if (_wcsicmp(f.c_str(), p.profileJsonPath.c_str()) == 0) { isFav = true; break; }
        if (!isFav) continue;

        std::wstring label = L"\u2605 " + Utils::Utf8ToWide(p.name);
        SendMessageW(g_hMousePresetCombo, CB_ADDSTRING, 0, (LPARAM)label.c_str());
        SendMessageW(g_hMousePresetCombo, CB_SETITEMDATA, comboIdx, (LPARAM)i);
        if (!currentMousePath.empty() && _wcsicmp(currentMousePath.c_str(), p.profileJsonPath.c_str()) == 0)
            selMouseIndex = comboIdx;
        ++comboIdx;
    }

    // Rest
    for (size_t i = 0; i < g_mouseProfiles.size(); ++i) {
        const auto& p = g_mouseProfiles[i];
        bool isFav = false;
        for (auto& f : cfg.mouseFavorites)
            if (_wcsicmp(f.c_str(), p.profileJsonPath.c_str()) == 0) { isFav = true; break; }
        if (isFav) continue;

        std::wstring label = Utils::Utf8ToWide(p.name);
        SendMessageW(g_hMousePresetCombo, CB_ADDSTRING, 0, (LPARAM)label.c_str());
        SendMessageW(g_hMousePresetCombo, CB_SETITEMDATA, comboIdx, (LPARAM)i);
        if (!currentMousePath.empty() && _wcsicmp(currentMousePath.c_str(), p.profileJsonPath.c_str()) == 0)
            selMouseIndex = comboIdx;
        ++comboIdx;
    }
    SendMessageW(g_hMousePresetCombo, CB_SETCURSEL, selMouseIndex, 0);

    // Sync the star buttons to reflect current selection
    UpdateFavoriteButton(true);
    UpdateFavoriteButton(false);
}

static void RefreshAppProfileState() {
    const auto& cfg = AppSettings::GetInstance().GetConfig();

    std::wstring targetKb    = g_baseKbProfilePath;
    std::wstring targetMouse = g_baseMouseProfilePath;
    bool ruleMatched = false;

    if (cfg.autoProfileSwitching && !cfg.appProfileRules.empty()) {
        HWND fg = GetForegroundWindow();
        if (fg) {
            DWORD pid = 0;
            GetWindowThreadProcessId(fg, &pid);
            if (pid != 0 && pid != GetCurrentProcessId()) {
                HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (hProc) {
                    WCHAR pathBuf[MAX_PATH] = {};
                    DWORD len = MAX_PATH;
                    if (QueryFullProcessImageNameW(hProc, 0, pathBuf, &len) && len > 0) {
                        std::wstring exe = fs::path(pathBuf).filename().wstring();
                        for (const auto& rule : cfg.appProfileRules) {
                            if (_wcsicmp(exe.c_str(), rule.processExe.c_str()) == 0) {
                                if (!rule.keyboardProfilePath.empty() && fs::exists(rule.keyboardProfilePath)) {
                                    targetKb = rule.keyboardProfilePath;
                                    ruleMatched = true;
                                }
                                if (!rule.mouseProfilePath.empty() && fs::exists(rule.mouseProfilePath)) {
                                    targetMouse = rule.mouseProfilePath;
                                    ruleMatched = true;
                                }
                                break;
                            }
                        }
                    }
                    CloseHandle(hProc);
                }
            }
        }
    }

    g_isAppProfileActive = ruleMatched;

    bool changed = false;
    if (!targetKb.empty() &&
        _wcsicmp(AudioEngine::GetInstance().GetCurrentKeyboardProfilePath().c_str(), targetKb.c_str()) != 0 &&
        fs::exists(targetKb)) {
        if (AudioEngine::GetInstance().LoadKeyboardProfile(targetKb)) {
            changed = true;
        }
    }
    if (!targetMouse.empty() &&
        _wcsicmp(AudioEngine::GetInstance().GetCurrentMouseProfilePath().c_str(), targetMouse.c_str()) != 0 &&
        fs::exists(targetMouse)) {
        if (AudioEngine::GetInstance().LoadMouseProfile(targetMouse)) {
            changed = true;
        }
    }

    if (changed && g_hMainWnd) {
        PopulatePresets();
    }
}

void PopulateAudioDevices() {
    if (!g_hAudioDeviceCombo) return;
    SendMessageW(g_hAudioDeviceCombo, CB_RESETCONTENT, 0, 0);
    SendMessageW(g_hAudioDeviceCombo, CB_ADDSTRING, 0, (LPARAM)TR("settings.audioDevice.default"));

    g_audioDevices = AudioEngine::GetInstance().EnumerateOutputDevices();
    const std::wstring& selectedId = AppSettings::GetInstance().GetConfig().audioDeviceId;
    int selIdx = 0;

    for (size_t i = 0; i < g_audioDevices.size(); ++i) {
        std::wstring wName = Utils::Utf8ToWide(g_audioDevices[i].name);
        SendMessageW(g_hAudioDeviceCombo, CB_ADDSTRING, 0, (LPARAM)wName.c_str());
        if (!selectedId.empty() && _wcsicmp(selectedId.c_str(), g_audioDevices[i].id.c_str()) == 0) {
            selIdx = static_cast<int>(i) + 1;
        }
    }
    SendMessageW(g_hAudioDeviceCombo, CB_SETCURSEL, selIdx, 0);
}

void LoadSettingsToUI() {
    const auto& config = AppSettings::GetInstance().GetConfig();

    Button_SetCheck(g_hKbEnable, config.keyboardEnabled ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hMouseEnable, config.mouseEnabled ? BST_CHECKED : BST_UNCHECKED);

    int kbVolInt = (int)(config.keyboardVolume * 100.0f + 0.5f);
    int mouseVolInt = (int)(config.mouseVolume * 100.0f + 0.5f);
    SendMessageW(g_hKbVolSlider, TBM_SETPOS, TRUE, kbVolInt);
    SendMessageW(g_hMouseVolSlider, TBM_SETPOS, TRUE, mouseVolInt);

    Button_SetCheck(g_hAutoStartChk, config.autoStart ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hStartupNotifChk, config.showStartupNotification ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hIgnoreAutorepeatChk, config.ignoreKeyAutorepeat ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hMuteFullscreenChk, config.muteOnFullscreen ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hMuteExcludedChk, config.muteOnExcludedApps ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hMuteMicChk,      config.muteOnMicActive    ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hAutoProfileChk,  config.autoProfileSwitching ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hUpdateStartupChk, config.checkUpdatesOnStartup ? BST_CHECKED : BST_UNCHECKED);
    Button_SetCheck(g_hUpdateBgChk, config.checkUpdatesInBackground ? BST_CHECKED : BST_UNCHECKED);

    int themeIdx = 0; // System
    if (config.theme == "light") themeIdx = 1;
    else if (config.theme == "dark") themeIdx = 2;
    SendMessageW(g_hThemeCombo, CB_SETCURSEL, themeIdx, 0);

    int langIdx = 0; // English
    for (int i = 0; i < Lang::kLocaleCount; ++i) {
        if (config.language == Lang::kSupportedLocales[i]) {
            langIdx = i;
            break;
        }
    }
    SendMessageW(g_hLangCombo, CB_SETCURSEL, langIdx, 0);

    PopulateAudioDevices();
    PopulatePresets(); // also calls UpdateFavoriteButton for both
}

void SaveCurrentSettings() {
    auto& cfg = AppSettings::GetInstance().GetConfig();
    cfg.keyboardEnabled = (Button_GetCheck(g_hKbEnable) == BST_CHECKED);
    cfg.mouseEnabled = (Button_GetCheck(g_hMouseEnable) == BST_CHECKED);
    cfg.keyboardVolume = (float)SendMessageW(g_hKbVolSlider, TBM_GETPOS, 0, 0) / 100.0f;
    cfg.mouseVolume = (float)SendMessageW(g_hMouseVolSlider, TBM_GETPOS, 0, 0) / 100.0f;
    if (!g_isAppProfileActive) {
        g_baseKbProfilePath    = AudioEngine::GetInstance().GetCurrentKeyboardProfilePath();
        g_baseMouseProfilePath = AudioEngine::GetInstance().GetCurrentMouseProfilePath();
    }
    cfg.keyboardProfilePath = g_baseKbProfilePath;
    cfg.mouseProfilePath    = g_baseMouseProfilePath;
    cfg.autoStart = (Button_GetCheck(g_hAutoStartChk) == BST_CHECKED);
    cfg.showStartupNotification = (Button_GetCheck(g_hStartupNotifChk) == BST_CHECKED);
    cfg.ignoreKeyAutorepeat = (Button_GetCheck(g_hIgnoreAutorepeatChk) == BST_CHECKED);
    cfg.muteOnFullscreen = (Button_GetCheck(g_hMuteFullscreenChk) == BST_CHECKED);
    cfg.muteOnExcludedApps = (Button_GetCheck(g_hMuteExcludedChk) == BST_CHECKED);
    cfg.muteOnMicActive    = (Button_GetCheck(g_hMuteMicChk)      == BST_CHECKED);
    cfg.autoProfileSwitching = (Button_GetCheck(g_hAutoProfileChk) == BST_CHECKED);
    cfg.checkUpdatesOnStartup = (Button_GetCheck(g_hUpdateStartupChk) == BST_CHECKED);
    cfg.checkUpdatesInBackground = (Button_GetCheck(g_hUpdateBgChk) == BST_CHECKED);

    int themeIdx = (int)SendMessageW(g_hThemeCombo, CB_GETCURSEL, 0, 0);
    if (themeIdx == 1) cfg.theme = "light";
    else if (themeIdx == 2) cfg.theme = "dark";
    else cfg.theme = "system";

    int langIdx = (int)SendMessageW(g_hLangCombo, CB_GETCURSEL, 0, 0);
    if (langIdx < 0 || langIdx >= Lang::kLocaleCount) cfg.language = "en";
    else cfg.language = Lang::kSupportedLocales[langIdx];

    int devIdx = (int)SendMessageW(g_hAudioDeviceCombo, CB_GETCURSEL, 0, 0);
    if (devIdx > 0 && static_cast<size_t>(devIdx - 1) < g_audioDevices.size()) {
        cfg.audioDeviceId = g_audioDevices[devIdx - 1].id;
    } else {
        cfg.audioDeviceId.clear();
    }

    InputHook::GetInstance().SetIgnoreAutorepeat(cfg.ignoreKeyAutorepeat);
    AppSettings::GetInstance().Save();
}

void ChooseCustomProfile(bool isKeyboard) {
    WCHAR szFile[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = g_hMainWnd;
    ofn.lpstrFilter = L"Sound Pack ZIP (*.zip)\0*.zip\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = isKeyboard ? TR("import.title.keyboard")
                                : TR("import.title.mouse");

    if (!GetOpenFileNameW(&ofn)) return;

    // Determine destination: Keyboard or Mouse sounds directory
    std::wstring soundsRoot = Utils::GetSoundsDirectory();
    std::wstring subDir     = isKeyboard ? L"Keyboard\\Custom" : L"Mouse\\Custom";
    std::wstring destBase   = (fs::path(soundsRoot) / subDir).wstring();

    // Use the zip filename (without extension) as the profile folder name
    std::wstring zipName = fs::path(szFile).stem().wstring();
    std::wstring destDir = (fs::path(destBase) / zipName).wstring();

    // Extract
    SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.importing"));
    if (!ZipUtils::ExtractZip(szFile, destDir)) {
        { WindowsTheme::DialogHookScope _darkScope; MessageBoxW(g_hMainWnd,
            TR("import.error.extract"),
            TR("import.error.title"), MB_OK | MB_ICONERROR); }
        SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.importFailed"));
        return;
    }

    // Find profile.json inside extracted folder
    std::wstring profileJson = (fs::path(destDir) / L"profile.json").wstring();
    if (!fs::exists(profileJson)) {
        // Try one level deeper (zip might have a subfolder)
        for (const auto& entry : fs::directory_iterator(destDir)) {
            if (entry.is_directory()) {
                std::wstring candidate = (entry.path() / L"profile.json").wstring();
                if (fs::exists(candidate)) { profileJson = candidate; break; }
            }
        }
    }

    if (!fs::exists(profileJson)) {
        { WindowsTheme::DialogHookScope _darkScope; MessageBoxW(g_hMainWnd,
            TR("import.error.noJson"),
            TR("import.error.title"), MB_OK | MB_ICONERROR); }
        SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.importFailed"));
        return;
    }

    // Load the profile
    bool loaded = false;
    if (isKeyboard) {
        loaded = AudioEngine::GetInstance().LoadKeyboardProfile(profileJson);
        if (loaded) {
            g_kbProfiles = AudioEngine::GetInstance().ScanKeyboardProfiles();
            PopulatePresets();
            AudioEngine::GetInstance().PlayKey(VK_SPACE, true);
            SaveCurrentSettings();
        }
    } else {
        loaded = AudioEngine::GetInstance().LoadMouseProfile(profileJson);
        if (loaded) {
            g_mouseProfiles = AudioEngine::GetInstance().ScanMouseProfiles();
            PopulatePresets();
            AudioEngine::GetInstance().PlayMouse("left", true);
            SaveCurrentSettings();
        }
    }

    if (loaded) {
        SendMessageW(g_hStatusBar, SB_SETTEXTW, 0,
            (LPARAM)(std::wstring(L"  Imported: ") + zipName).c_str());
    } else {
        { WindowsTheme::DialogHookScope _darkScope; MessageBoxW(g_hMainWnd,
            TR("import.error.badJson"),
            TR("import.error.title"), MB_OK | MB_ICONERROR); }
        SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.importBadProf"));
    }
}

void ExportCurrentProfile(bool isKeyboard) {
    std::wstring profilePath = isKeyboard
        ? AudioEngine::GetInstance().GetCurrentKeyboardProfilePath()
        : AudioEngine::GetInstance().GetCurrentMouseProfilePath();

    if (profilePath.empty() || !fs::exists(profilePath)) {
        { WindowsTheme::DialogHookScope _darkScope; MessageBoxW(g_hMainWnd, TR("export.error.noProfile"),
                    TR("export.dialog.title"), MB_OK | MB_ICONWARNING); }
        return;
    }

    std::wstring profileDir = fs::path(profilePath).parent_path().wstring();
    std::wstring profileName = fs::path(profileDir).filename().wstring();
    std::wstring defaultFile = profileName + L".zip";

    WCHAR szFile[MAX_PATH] = {};
    wcscpy_s(szFile, defaultFile.c_str());

    OPENFILENAMEW ofn = {};
    ofn.lStructSize  = sizeof(OPENFILENAMEW);
    ofn.hwndOwner    = g_hMainWnd;
    ofn.lpstrFilter  = L"ZIP Archive (*.zip)\0*.zip\0";
    ofn.lpstrFile    = szFile;
    ofn.nMaxFile     = MAX_PATH;
    ofn.lpstrDefExt  = L"zip";
    ofn.Flags        = OFN_EXPLORER | OFN_OVERWRITEPROMPT;
    ofn.lpstrTitle   = isKeyboard ? TR("export.title.keyboard")
                                  : TR("export.title.mouse");

    if (!GetSaveFileNameW(&ofn)) return;

    SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.exporting"));

    if (ZipUtils::CreateZipFromDir(profileDir, szFile)) {
        SendMessageW(g_hStatusBar, SB_SETTEXTW, 0,
            (LPARAM)(std::wstring(L"  Exported: ") + fs::path(szFile).filename().wstring()).c_str());
    } else {
        { WindowsTheme::DialogHookScope _darkScope; MessageBoxW(g_hMainWnd, TR("export.error.failed"),
                    TR("export.error.title"), MB_OK | MB_ICONERROR); }
        SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.exportFailed"));
    }
}

static void SetButtonTextSafe(HWND hBtn, const wchar_t* text) {
    if (!hBtn) return;
    bool visible = ((GetWindowLongPtrW(hBtn, GWL_STYLE) & WS_VISIBLE) != 0) && IsWindowVisible(hBtn);
    if (!visible) SendMessageW(hBtn, WM_SETREDRAW, FALSE, 0);
    SetWindowTextW(hBtn, text);
    if (!visible) SendMessageW(hBtn, WM_SETREDRAW, TRUE, 0);
}

static void EnableControlSafe(HWND hCtrl, BOOL enable) {
    if (!hCtrl) return;
    bool visible = ((GetWindowLongPtrW(hCtrl, GWL_STYLE) & WS_VISIBLE) != 0) && IsWindowVisible(hCtrl);
    if (!visible) SendMessageW(hCtrl, WM_SETREDRAW, FALSE, 0);
    EnableWindow(hCtrl, enable);
    if (!visible) SendMessageW(hCtrl, WM_SETREDRAW, TRUE, 0);
}

void UpdateFavoriteButton(bool isKeyboard) {
    const auto& cfg = AppSettings::GetInstance().GetConfig();
    const auto& favList = isKeyboard ? cfg.kbFavorites : cfg.mouseFavorites;
    HWND hBtn = isKeyboard ? g_hKbFavBtn : g_hMouseFavBtn;
    if (!hBtn) return;

    std::wstring currentPath = isKeyboard
        ? AudioEngine::GetInstance().GetCurrentKeyboardProfilePath()
        : AudioEngine::GetInstance().GetCurrentMouseProfilePath();

    bool isFav = false;
    for (auto& f : favList)
        if (_wcsicmp(f.c_str(), currentPath.c_str()) == 0) { isFav = true; break; }

    // ★ filled = favorited, ☆ hollow = not favorited
    SetButtonTextSafe(hBtn, isFav ? L"\u2605" : L"\u2606");
}

void ToggleFavorite(bool isKeyboard) {
    auto& cfg = AppSettings::GetInstance().GetConfig();
    auto& favList = isKeyboard ? cfg.kbFavorites : cfg.mouseFavorites;

    std::wstring currentPath = isKeyboard
        ? AudioEngine::GetInstance().GetCurrentKeyboardProfilePath()
        : AudioEngine::GetInstance().GetCurrentMouseProfilePath();

    if (currentPath.empty()) return;

    // Check if already a favorite
    auto it = std::find_if(favList.begin(), favList.end(),
        [&](const std::wstring& f) {
            return _wcsicmp(f.c_str(), currentPath.c_str()) == 0;
        });

    if (it != favList.end()) {
        // Remove from favorites
        favList.erase(it);
        SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.removedFav"));
    } else {
        // Add to favorites
        favList.push_back(currentPath);
        SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.addedFav"));
    }

    AppSettings::GetInstance().Save();

    // Repopulate so the ★ prefix and ordering update immediately
    if (isKeyboard)
        g_kbProfiles = AudioEngine::GetInstance().ScanKeyboardProfiles();
    else
        g_mouseProfiles = AudioEngine::GetInstance().ScanMouseProfiles();

    PopulatePresets();
}

void ShowProfileInfo(bool isKeyboard) {
    std::string name, author, description;
    int soundCount = 0;

    if (isKeyboard) {
        const auto& p = AudioEngine::GetInstance().GetCurrentKeyboardProfile();
        name        = p.name;
        author      = p.author;
        description = p.description;
        soundCount  = (int)p.sources.size();
    } else {
        const auto& p = AudioEngine::GetInstance().GetCurrentMouseProfile();
        name        = p.name;
        author      = p.author;
        description = p.description;
        soundCount  = (int)p.sources.size();
    }

    // Build info string (wide)
    auto toW = [](const std::string& s) -> std::wstring {
        if (s.empty()) return L"—";
        int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
        if (!w.empty() && w.back() == L'\0') w.pop_back();
        return w;
    };

    std::wstring wName   = toW(name);
    std::wstring wAuthor = toW(author);
    std::wstring wDesc   = toW(description);

    WCHAR buf[1024];
    swprintf_s(buf,
        L"Name:         %s\n"
        L"Author:       %s\n"
        L"Sounds:       %d\n"
        L"\n"
        L"%s",
        wName.c_str(),
        wAuthor.c_str(),
        soundCount,
        wDesc.empty() ? L"" : wDesc.c_str()
    );

    const wchar_t* title = isKeyboard ? TR("profile.info.keyboard") : TR("profile.info.mouse");
    { WindowsTheme::DialogHookScope _darkScope; MessageBoxW(g_hMainWnd, buf, title, MB_OK | MB_ICONINFORMATION); }
}

void TestCurrentProfile(bool isKeyboard) {
    if (isKeyboard) {
        AudioEngine::GetInstance().PlayKey('A', true);
        AudioEngine::GetInstance().PlayKey(VK_SPACE, true);
        AudioEngine::GetInstance().PlayKey(VK_RETURN, true);
    } else {
        AudioEngine::GetInstance().PlayMouse("left", true);
        AudioEngine::GetInstance().PlayMouse("right", true);
    }
    VuPulse();
}

// ---------------------------------------------------------------------------
// VU Meter — pulse, decay, draw
// ---------------------------------------------------------------------------

void VuPulse() {
    // Spike bars to random heights, weighted towards centre for a bell shape
    for (int i = 0; i < NUM_VU_BARS; ++i) {
        // Distance from centre (0–1)
        float centre = (float)(NUM_VU_BARS - 1) / 2.0f;
        float dist   = fabsf((float)i - centre) / centre;        // 0 at centre, 1 at edges
        float weight = 1.0f - dist * 0.55f;                      // centre bars spike higher

        float spike = weight * (0.55f + (rand() % 100) / 220.0f); // 0.55–1.0 range at centre
        if (spike > 1.0f) spike = 1.0f;

        if (spike > g_vuLevels[i])
            g_vuLevels[i] = spike;

        // Per-bar decay speed: edge bars decay faster for a natural tail
        g_vuDecay[i] = 0.032f + dist * 0.018f;

        // Update peak hold
        if (g_vuLevels[i] > g_vuPeak[i])
            g_vuPeak[i] = g_vuLevels[i];
    }
    if (g_hVuWnd) InvalidateRect(g_hVuWnd, NULL, FALSE);
}

void VuDecay() {
    bool changed = false;
    for (int i = 0; i < NUM_VU_BARS; ++i) {
        if (g_vuLevels[i] > 0.0f) {
            g_vuLevels[i] -= g_vuDecay[i];
            if (g_vuLevels[i] < 0.0f) g_vuLevels[i] = 0.0f;
            changed = true;
        }
        // Peak hold decays slower
        if (g_vuPeak[i] > 0.0f) {
            g_vuPeak[i] -= g_vuDecay[i] * 0.35f;
            if (g_vuPeak[i] < 0.0f) g_vuPeak[i] = 0.0f;
            changed = true;
        }
    }
    if (changed && g_hVuWnd) InvalidateRect(g_hVuWnd, NULL, FALSE);
}

void VuDraw(HDC hdc, const RECT& rc) {
    int w = rc.right  - rc.left;
    int h = rc.bottom - rc.top;

    // Background — matches status bar in both light and dark mode
    COLORREF bgColor = WindowsTheme::IsUsingDarkMode() ? WindowsTheme::GetDarkBackgroundColor() : RGB(249, 249, 249);
    HBRUSH hBg = CreateSolidBrush(bgColor);
    FillRect(hdc, &rc, hBg);
    DeleteObject(hBg);

    if (w <= 0 || h <= 0) return;

    const int gap     = 2;                          // px between bars
    int barW = (w - gap * (NUM_VU_BARS + 1)) / NUM_VU_BARS;
    if (barW < 1) barW = 1;
    int totalW = NUM_VU_BARS * barW + gap * (NUM_VU_BARS + 1);
    int offsetX = rc.left + (w - totalW) / 2;       // centre the bar group

    for (int i = 0; i < NUM_VU_BARS; ++i) {
        float level = g_vuLevels[i];
        int barH    = (int)(level * (h - 2));
        int x       = offsetX + gap + i * (barW + gap);
        int y       = rc.top + (h - barH);

        if (barH > 0) {
            // Colour: green (low) → yellow (mid) → red (high)
            int r, g_c, b;
            if (level < 0.5f) {
                // green → yellow
                float t = level / 0.5f;
                r   = (int)(t * 255);
                g_c = 200;
                b   = 0;
            } else {
                // yellow → red
                float t = (level - 0.5f) / 0.5f;
                r   = 255;
                g_c = (int)((1.0f - t) * 200);
                b   = 0;
            }
            // Slight brightness boost at the top segment
            RECT rcBar = { x, y, x + barW, rc.bottom - 1 };
            HBRUSH hBar = CreateSolidBrush(RGB(r, g_c, b));
            FillRect(hdc, &rcBar, hBar);
            DeleteObject(hBar);

            // Bright top pixel on the bar
            RECT rcTop = { x, y, x + barW, y + 2 };
            HBRUSH hTop = CreateSolidBrush(RGB(
                std::min(r + 60, 255),
                std::min(g_c + 60, 255),
                std::min(b + 40, 255)));
            FillRect(hdc, &rcTop, hTop);
            DeleteObject(hTop);
        }

        // Peak hold marker — single bright line
        if (g_vuPeak[i] > 0.02f) {
            int peakY = rc.top + (h - (int)(g_vuPeak[i] * (h - 2))) - 1;
            RECT rcPeak = { x, peakY, x + barW, peakY + 2 };
            HBRUSH hPeak = CreateSolidBrush(RGB(255, 255, 180));
            FillRect(hdc, &rcPeak, hPeak);
            DeleteObject(hPeak);
        }
    }
}

void UpdateCpuUsage() {
    FILETIME idleTime, kernelTime, userTime;
    if (GetSystemTimes(&idleTime, &kernelTime, &userTime)) {
        ULONGLONG idle = Utils::FileTimeToULL(idleTime);
        ULONGLONG kernel = Utils::FileTimeToULL(kernelTime);
        ULONGLONG user = Utils::FileTimeToULL(userTime);

        if (g_lastKernelTime != 0 || g_lastUserTime != 0) {
            ULONGLONG idleDelta = idle - g_lastIdleTime;
            ULONGLONG kernelDelta = kernel - g_lastKernelTime;
            ULONGLONG userDelta = user - g_lastUserTime;
            ULONGLONG totalSystem = kernelDelta + userDelta;

            if (totalSystem > 0) {
                ULONGLONG usedSystem = totalSystem - idleDelta;
                int cpuPercent = (int)((usedSystem * 100) / totalSystem);
                if (cpuPercent < 0) cpuPercent = 0;
                if (cpuPercent > 100) cpuPercent = 100;

                WCHAR buf[32];
                swprintf_s(buf, L" CPU: %d%%", cpuPercent);
                SendMessageW(g_hStatusBar, SB_SETTEXTW, 2, (LPARAM)buf);
            }
        }

        g_lastIdleTime = idle;
        g_lastKernelTime = kernel;
        g_lastUserTime = user;
    }
}

namespace {
struct TrayProfileItem {
    bool isKeyboard;
    size_t profileIndex;
};

bool IsProfileInFavorites(const std::vector<std::wstring>& favList, const std::wstring& path) {
    for (const auto& f : favList) {
        if (_wcsicmp(f.c_str(), path.c_str()) == 0) return true;
    }
    return false;
}

void AppendProfileMenuEntries(
    HMENU hMenu,
    const std::vector<SoundProfileInfo>& profiles,
    const std::vector<std::wstring>& favList,
    const std::wstring& currentPath,
    bool isKeyboard,
    bool favoritesOnly,
    std::vector<TrayProfileItem>& outItems)
{
    auto appendPass = [&](bool wantFavorites) {
        for (size_t i = 0; i < profiles.size(); ++i) {
            const auto& p = profiles[i];
            const bool isFav = IsProfileInFavorites(favList, p.profileJsonPath);
            if (isFav != wantFavorites) continue;

            std::wstring label;
            if (favoritesOnly) {
                label = (isKeyboard ? L"[KB] " : L"[Mouse] ") + Utils::Utf8ToWide(p.name);
            } else {
                label = (isFav ? L"\u2605 " : L"") + Utils::Utf8ToWide(p.name);
            }

            UINT flags = MF_STRING;
            if (!currentPath.empty() && _wcsicmp(currentPath.c_str(), p.profileJsonPath.c_str()) == 0) {
                flags |= MF_CHECKED;
            }
            UINT id = IDM_TRAY_PROFILE_BASE + static_cast<UINT>(outItems.size());
            outItems.push_back({ isKeyboard, i });
            AppendMenuW(hMenu, flags, id, label.c_str());
        }
    };

    appendPass(true);
    if (!favoritesOnly) {
        appendPass(false);
    }
}
} // namespace

void ShowTrayMenu(HWND hWnd) {
    POINT pt;
    GetCursorPos(&pt);
    HMENU hMenu = LoadMenuW(g_hInstance, MAKEINTRESOURCEW(IDR_TRAY_MENU));
    if (hMenu) {
        HMENU hSubMenu = GetSubMenu(hMenu, 0);
        SetForegroundWindow(hWnd);

        // Localize tray menu strings
        ModifyMenuW(hSubMenu, IDM_TRAY_SHOW,       MF_BYCOMMAND | MF_STRING, IDM_TRAY_SHOW,       TR("tray.show"));
        ModifyMenuW(hSubMenu, IDM_TRAY_MUTE_KB,    MF_BYCOMMAND | MF_STRING, IDM_TRAY_MUTE_KB,    TR("tray.muteKb"));
        ModifyMenuW(hSubMenu, IDM_TRAY_MUTE_MOUSE, MF_BYCOMMAND | MF_STRING, IDM_TRAY_MUTE_MOUSE, TR("tray.muteMouse"));
        ModifyMenuW(hSubMenu, IDM_TRAY_EXIT,       MF_BYCOMMAND | MF_STRING, IDM_TRAY_EXIT,       TR("tray.exit"));

        // Build quick-switch submenus (Favorites, Keyboard Profiles, Mouse Profiles)
        const auto& cfg = AppSettings::GetInstance().GetConfig();
        std::wstring currentKbPath = AudioEngine::GetInstance().GetCurrentKeyboardProfilePath();
        std::wstring currentMousePath = AudioEngine::GetInstance().GetCurrentMouseProfilePath();
        std::vector<TrayProfileItem> trayItems;

        HMENU hFavMenu = CreatePopupMenu();
        AppendProfileMenuEntries(hFavMenu, g_kbProfiles, cfg.kbFavorites, currentKbPath, true, true, trayItems);
        size_t kbFavCount = trayItems.size();
        size_t mouseFavCount = 0;
        for (const auto& p : g_mouseProfiles) {
            if (IsProfileInFavorites(cfg.mouseFavorites, p.profileJsonPath)) { ++mouseFavCount; }
        }
        if (kbFavCount > 0 && mouseFavCount > 0) {
            AppendMenuW(hFavMenu, MF_SEPARATOR, 0, nullptr);
        }
        AppendProfileMenuEntries(hFavMenu, g_mouseProfiles, cfg.mouseFavorites, currentMousePath, false, true, trayItems);
        if (trayItems.empty()) {
            AppendMenuW(hFavMenu, MF_STRING | MF_GRAYED, 0, TR("tray.noFavorites"));
        }

        HMENU hKbMenu = CreatePopupMenu();
        AppendProfileMenuEntries(hKbMenu, g_kbProfiles, cfg.kbFavorites, currentKbPath, true, false, trayItems);
        if (g_kbProfiles.empty()) {
            AppendMenuW(hKbMenu, MF_STRING | MF_GRAYED, 0, TR("tray.noProfiles"));
        }

        HMENU hMouseMenu = CreatePopupMenu();
        AppendProfileMenuEntries(hMouseMenu, g_mouseProfiles, cfg.mouseFavorites, currentMousePath, false, false, trayItems);
        if (g_mouseProfiles.empty()) {
            AppendMenuW(hMouseMenu, MF_STRING | MF_GRAYED, 0, TR("tray.noProfiles"));
        }

        InsertMenuW(hSubMenu, IDM_TRAY_MUTE_KB, MF_BYCOMMAND | MF_POPUP | MF_STRING, (UINT_PTR)hFavMenu, TR("tray.favorites"));
        InsertMenuW(hSubMenu, IDM_TRAY_MUTE_KB, MF_BYCOMMAND | MF_POPUP | MF_STRING, (UINT_PTR)hKbMenu, TR("tray.keyboardProfiles"));
        InsertMenuW(hSubMenu, IDM_TRAY_MUTE_KB, MF_BYCOMMAND | MF_POPUP | MF_STRING, (UINT_PTR)hMouseMenu, TR("tray.mouseProfiles"));
        InsertMenuW(hSubMenu, IDM_TRAY_MUTE_KB, MF_BYCOMMAND | MF_SEPARATOR, 0, nullptr);

        // Update mute checkmarks
        CheckMenuItem(hSubMenu, IDM_TRAY_MUTE_KB, AudioEngine::GetInstance().IsKeyboardEnabled() ? MF_UNCHECKED : MF_CHECKED);
        CheckMenuItem(hSubMenu, IDM_TRAY_MUTE_MOUSE, AudioEngine::GetInstance().IsMouseEnabled() ? MF_UNCHECKED : MF_CHECKED);

        WindowsTheme::PrepareMenu(hWnd);
        UINT cmd = TrackPopupMenu(hSubMenu, TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, hWnd, NULL);
        PostMessage(hWnd, WM_NULL, 0, 0);
        DestroyMenu(hMenu);

        if (cmd == IDM_TRAY_SHOW) {
            SendMessageW(hWnd, WM_COMMAND, IDM_TRAY_SHOW, 0);
        } else if (cmd == IDM_TRAY_MUTE_KB) {
            bool nextState = !AudioEngine::GetInstance().IsKeyboardEnabled();
            AudioEngine::GetInstance().SetKeyboardEnabled(nextState);
            Button_SetCheck(g_hKbEnable, nextState ? BST_CHECKED : BST_UNCHECKED);
            SaveCurrentSettings();
        } else if (cmd == IDM_TRAY_MUTE_MOUSE) {
            bool nextState = !AudioEngine::GetInstance().IsMouseEnabled();
            AudioEngine::GetInstance().SetMouseEnabled(nextState);
            Button_SetCheck(g_hMouseEnable, nextState ? BST_CHECKED : BST_UNCHECKED);
            SaveCurrentSettings();
        } else if (cmd == IDM_TRAY_EXIT) {
            DestroyWindow(hWnd);
        } else if (cmd >= IDM_TRAY_PROFILE_BASE && (cmd - IDM_TRAY_PROFILE_BASE) < trayItems.size()) {
            const TrayProfileItem& selected = trayItems[cmd - IDM_TRAY_PROFILE_BASE];
            if (selected.isKeyboard && selected.profileIndex < g_kbProfiles.size()) {
                AudioEngine::GetInstance().LoadKeyboardProfile(g_kbProfiles[selected.profileIndex].profileJsonPath);
                PopulatePresets();
                AudioEngine::GetInstance().PlayKey(VK_SPACE, true);
                SaveCurrentSettings();
            } else if (!selected.isKeyboard && selected.profileIndex < g_mouseProfiles.size()) {
                AudioEngine::GetInstance().LoadMouseProfile(g_mouseProfiles[selected.profileIndex].profileJsonPath);
                PopulatePresets();
                AudioEngine::GetInstance().PlayMouse("left", true);
                SaveCurrentSettings();
            }
        }
    }
}

static std::vector<int> ParseVersion(const std::wstring& value) {
    std::wstring s = value;
    if (!s.empty() && (s[0] == L'v' || s[0] == L'V')) {
        s.erase(s.begin());
    }
    for (wchar_t& ch : s) {
        if (!(ch >= L'0' && ch <= L'9') && ch != L'.') {
            ch = L'.';
        }
    }
    std::vector<int> parts;
    std::wstringstream ss(s);
    std::wstring token;
    while (std::getline(ss, token, L'.')) {
        if (token.empty()) continue;
        try {
            parts.push_back(std::stoi(token));
        } catch (...) {
            parts.push_back(0);
        }
    }
    return parts;
}

static bool IsVersionNewer(const std::wstring& candidate, const std::wstring& current) {
    std::vector<int> a = ParseVersion(candidate);
    std::vector<int> b = ParseVersion(current);
    const size_t n = (a.size() > b.size()) ? a.size() : b.size();
    a.resize(n, 0);
    b.resize(n, 0);
    for (size_t i = 0; i < n; ++i) {
        if (a[i] > b[i]) return true;
        if (a[i] < b[i]) return false;
    }
    return false;
}

static std::string HttpGetUtf8(const std::wstring& url) {
    HINTERNET hInternet = InternetOpenW(L"MonkeySounds/1.0", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!hInternet) return "";

    HINTERNET hUrl = InternetOpenUrlW(
        hInternet, url.c_str(), nullptr, 0,
        INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
    if (!hUrl) {
        InternetCloseHandle(hInternet);
        return "";
    }

    std::string bytes;
    char buffer[4096];
    DWORD read = 0;
    while (InternetReadFile(hUrl, buffer, static_cast<DWORD>(sizeof(buffer)), &read) && read > 0) {
        bytes.append(buffer, buffer + read);
    }

    InternetCloseHandle(hUrl);
    InternetCloseHandle(hInternet);
    return bytes;
}

static bool GetLatestGithubRelease(std::wstring& outTag, std::wstring& outUrl) {
    outTag.clear();
    outUrl.clear();

    const std::string body = HttpGetUtf8(L"https://api.github.com/repos/NSTechBytes/MonkeySounds/releases/latest");
    if (body.empty()) return false;

    try {
        nlohmann::json doc = nlohmann::json::parse(body);
        if (doc.contains("tag_name") && doc["tag_name"].is_string()) {
            outTag = Utf8ToWide(doc["tag_name"].get<std::string>());
        }
        if (doc.contains("html_url") && doc["html_url"].is_string()) {
            outUrl = Utf8ToWide(doc["html_url"].get<std::string>());
        }
    } catch (...) {
        return false;
    }

    if (outTag.empty()) return false;
    if (outUrl.empty()) {
        outUrl = L"https://github.com/NSTechBytes/MonkeySounds/releases/tag/" + outTag;
    }
    return true;
}

struct UpdateCheckResult {
    HWND targetWnd = nullptr;
    bool silent = false;
    bool fetchOk = false;
    bool updateAvailable = false;
    std::wstring currentVersion;
    std::wstring latestTag;
    std::wstring releaseUrl;
};

static DWORD WINAPI CheckForUpdatesThreadProc(LPVOID lpParam) {
    UpdateCheckResult* res = static_cast<UpdateCheckResult*>(lpParam);
    if (!res) return 0;

    res->currentVersion = Utils::GetAppVersion();
    res->fetchOk = GetLatestGithubRelease(res->latestTag, res->releaseUrl);
    if (res->fetchOk) {
        res->updateAvailable = IsVersionNewer(res->latestTag, res->currentVersion);
    }

    HWND hTarget = res->targetWnd;
    if (hTarget && IsWindow(hTarget)) {
        PostMessageW(hTarget, WM_UPDATE_CHECK_RESULT, 0, reinterpret_cast<LPARAM>(res));
    } else {
        delete res;
    }
    g_isCheckingForUpdates = false;
    return 0;
}

static void StartAsyncUpdateCheck(HWND hWnd, bool silent) {
    if (!hWnd || !IsWindow(hWnd)) return;
    if (g_isCheckingForUpdates.exchange(true)) return;

    if (!silent && g_hCheckUpdatesBtn) {
        SetButtonTextSafe(g_hCheckUpdatesBtn, TR("update.checking"));
        EnableControlSafe(g_hCheckUpdatesBtn, FALSE);
    }

    UpdateCheckResult* params = new UpdateCheckResult();
    params->targetWnd = hWnd;
    params->silent = silent;

    HANDLE hThread = CreateThread(nullptr, 0, CheckForUpdatesThreadProc, params, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
    } else {
        delete params;
        g_isCheckingForUpdates = false;
        if (!silent && g_hCheckUpdatesBtn) {
            SetButtonTextSafe(g_hCheckUpdatesBtn, TR("update.checkUpdates"));
            EnableControlSafe(g_hCheckUpdatesBtn, TRUE);
        }
    }
}

static void ConfigureBackgroundUpdateTimer(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return;
    KillTimer(hWnd, TIMER_UPDATE_ID);
        KillTimer(hWnd, TIMER_RESUME_ID);
    if (AppSettings::GetInstance().GetConfig().checkUpdatesInBackground) {
        SetTimer(hWnd, TIMER_UPDATE_ID, UPDATE_CHECK_INTERVAL_MS, NULL);
    }
}

static void ShowMainWindow(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return;
    if (!IsWindowVisible(hWnd)) {
        // Cloak during initial show + synchronous repaint so DWM never presents an unpainted/white frame
        BOOL cloak = TRUE;
        DwmSetWindowAttribute(hWnd, DWMWA_CLOAK, &cloak, sizeof(cloak));
        ShowWindow(hWnd, SW_SHOW);
        UpdateTabVisibility(g_activeTab);
        RedrawWindow(hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        cloak = FALSE;
        DwmSetWindowAttribute(hWnd, DWMWA_CLOAK, &cloak, sizeof(cloak));
    } else if (IsIconic(hWnd)) {
        ShowWindow(hWnd, SW_RESTORE);
        UpdateTabVisibility(g_activeTab);
    }
    SetForegroundWindow(hWnd);
}

void ApplyThemeToMainWindow(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return;
    WindowsTheme::Refresh();
    SetClassLongPtrW(hWnd, GCLP_HBRBACKGROUND,
        (LONG_PTR)(WindowsTheme::IsUsingDarkMode() ? WindowsTheme::GetDarkBackgroundBrush() : g_hTabBgBrush));
    WindowsTheme::ApplyToDialog(hWnd);
    FixControlZOrder();
    RedrawWindow(hWnd, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

static void SetWindowRtl(HWND h, bool rtl) {
    if (!h) return;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    LONG_PTR next = rtl ? (ex | WS_EX_LAYOUTRTL) : (ex & ~WS_EX_LAYOUTRTL);
    if (next != ex) {
        SetWindowLongPtrW(h, GWL_EXSTYLE, next);
        SetWindowPos(h, NULL, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

static void ApplyLayoutDirection(HWND hWnd, bool rtl) {
    if (!hWnd || !IsWindow(hWnd)) return;
    SendMessageW(hWnd, WM_SETREDRAW, FALSE, 0);
    SetWindowRtl(hWnd, rtl);
    EnumChildWindows(hWnd, [](HWND child, LPARAM lParam) -> BOOL {
        if (child == g_hAboutLogo || child == g_hVuWnd) {
            SetWindowRtl(child, false);
            return TRUE;
        }
        SetWindowRtl(child, lParam != 0);
        return TRUE;
    }, rtl ? 1 : 0);
    LayoutControls(hWnd, DpiUtil::GetWindowDpi(hWnd));
    SendMessageW(hWnd, WM_SETREDRAW, TRUE, 0);
}

void ApplyLanguageToMainWindow(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return;

    SendMessageW(hWnd, WM_SETREDRAW, FALSE, 0);

    // Tab titles
    auto setTabText = [](int idx, const wchar_t* text) {
        TCITEMW tie = {};
        tie.mask = TCIF_TEXT;
        tie.pszText = (LPWSTR)text;
        SendMessageW(g_hTabCtrl, TCM_SETITEMW, idx, (LPARAM)&tie);
    };
    setTabText(0, TR("tab.sounds"));
    setTabText(1, TR("tab.settings"));
    setTabText(2, TR("tab.about"));

    // Sounds tab
    SetWindowTextW(g_hKbGroup,      TR("sounds.keyboard.group"));
    SetWindowTextW(g_hKbEnable,     TR("sounds.keyboard.enable"));
    SetWindowTextW(g_hKbNewBtn,     TR("sounds.keyboard.newprofile"));
    SetWindowTextW(g_hKbPresetLbl,  TR("sounds.keyboard.preset"));
    SetWindowTextW(g_hKbExportBtn,  TR("sounds.keyboard.export"));
    SetWindowTextW(g_hKbCustomBtn,  TR("sounds.keyboard.import"));
    SetWindowTextW(g_hKbVolLbl,     TR("sounds.keyboard.volume"));

    SetWindowTextW(g_hMouseGroup,     TR("sounds.mouse.group"));
    SetWindowTextW(g_hMouseEnable,    TR("sounds.mouse.enable"));
    SetWindowTextW(g_hMouseNewBtn,    TR("sounds.mouse.newprofile"));
    SetWindowTextW(g_hMousePresetLbl, TR("sounds.mouse.preset"));
    SetWindowTextW(g_hMouseExportBtn, TR("sounds.mouse.export"));
    SetWindowTextW(g_hMouseCustomBtn, TR("sounds.mouse.import"));
    SetWindowTextW(g_hMouseVolLbl,    TR("sounds.mouse.volume"));

    // Settings tab
    SetWindowTextW(g_hGroupBehavior,       TR("settings.group.behavior"));
    SetWindowTextW(g_hAutoStartChk,        TR("settings.autoStart"));
    SetWindowTextW(g_hStartupNotifChk,     TR("settings.startupNotif"));
    SetWindowTextW(g_hIgnoreAutorepeatChk, TR("settings.ignoreAutorepeat"));
    SetWindowTextW(g_hMuteFullscreenChk,   TR("settings.muteFullscreen"));
    SetWindowTextW(g_hMuteExcludedChk,     TR("settings.muteExcluded"));
    SetWindowTextW(g_hManageExcludedBtn,   TR("settings.manageExcluded"));
    SetWindowTextW(g_hMuteMicChk,          TR("settings.muteMic"));
    SetWindowTextW(g_hAutoProfileChk,      TR("settings.autoProfile"));
    SetWindowTextW(g_hManageAppProfilesBtn,TR("settings.manageAppProfiles"));
    SetWindowTextW(g_hHotkeysBtn,          TR("settings.hotkeys"));
    SetWindowTextW(g_hGroupAppearance,     TR("settings.group.appearance"));
    SetWindowTextW(g_hThemeLbl,            TR("settings.theme"));
    SetWindowTextW(g_hLangLbl,             TR("settings.language"));
    SetWindowTextW(g_hGroupAudio,          TR("settings.group.audio"));
    SetWindowTextW(g_hAudioDeviceLbl,      TR("settings.audioDevice"));
    PopulateAudioDevices();
    SetWindowTextW(g_hGroupUpdates,        TR("settings.group.updates"));
    SetWindowTextW(g_hVersionLbl,          (TRS("settings.version") + Utils::GetAppVersion()).c_str());
    SetButtonTextSafe(g_hCheckUpdatesBtn,  g_isCheckingForUpdates.load() ? TR("update.checking") : TR("settings.checkUpdates"));
    SetWindowTextW(g_hUpdateStartupChk,    TR("settings.updateOnStartup"));
    SetWindowTextW(g_hUpdateBgChk,         TR("settings.updateInBackground"));

    // Refresh Theme combo items while preserving selection
    int curTheme = (int)SendMessageW(g_hThemeCombo, CB_GETCURSEL, 0, 0);
    if (curTheme < 0) curTheme = 0;
    SendMessageW(g_hThemeCombo, CB_RESETCONTENT, 0, 0);
    SendMessageW(g_hThemeCombo, CB_ADDSTRING, 0, (LPARAM)TR("settings.theme.system"));
    SendMessageW(g_hThemeCombo, CB_ADDSTRING, 0, (LPARAM)TR("settings.theme.light"));
    SendMessageW(g_hThemeCombo, CB_ADDSTRING, 0, (LPARAM)TR("settings.theme.dark"));
    SendMessageW(g_hThemeCombo, CB_SETCURSEL, curTheme, 0);

    // About tab
    SetWindowTextW(g_hAboutTitle,      TR("about.title"));
    SetWindowTextW(g_hAboutDesc1,      TR("about.desc1"));
    SetWindowTextW(g_hAboutDesc2,      TR("about.desc2"));
    SetWindowTextW(g_hAboutCopy,       TR("about.copy"));
    SetWindowTextW(g_hAboutGithubBtn,  TR("about.github"));
    SetWindowTextW(g_hAboutDiscordBtn, TR("about.discord"));
    SetWindowTextW(g_hAboutPatreonBtn, TR("about.patreon"));

    // Status bar
    SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)TR("status.ready"));

    // Apply RTL / LTR direction and relayout, then re-apply active tab visibility & redraw
    ApplyLayoutDirection(hWnd, Lang::IsRTL());
    UpdateTabVisibility(g_activeTab);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        CreateScaledFonts(DpiUtil::GetWindowDpi(hWnd));
        CreateControls(hWnd);
        LoadSettingsToUI();
        UpdateTabVisibility(0);
        ApplyThemeToMainWindow(hWnd);
        SetTimer(hWnd, TIMER_CPU_ID, 1000, NULL);
        SetTimer(hWnd, TIMER_VU_ID,    30, NULL);   // ~33 fps decay
        SetTimer(hWnd, TIMER_AUTOMUTE_ID, 500, NULL);
        g_hFgWinEventHook = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            NULL, FgWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
        );
        RefreshAutoMuteState();
        RefreshAppProfileState();
        RegisterConfiguredHotkeys(hWnd, AppSettings::GetInstance().GetConfig());
        UpdateCpuUsage();
        ConfigureBackgroundUpdateTimer(hWnd);
        if (AppSettings::GetInstance().GetConfig().checkUpdatesOnStartup) {
            StartAsyncUpdateCheck(hWnd, true);
        }
        break;

    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc{};
        GetClientRect(hWnd, &rc);
        HBRUSH hBr = WindowsTheme::IsUsingDarkMode() ? WindowsTheme::GetDarkBackgroundBrush() : g_hTabBgBrush;
        if (hBr) FillRect(hdc, &rc, hBr);
        return TRUE;
    }

    case WM_DRAWITEM: {
        LPDRAWITEMSTRUCT pDIS = (LPDRAWITEMSTRUCT)lParam;
        if (pDIS->CtlID == IDC_VU_METER) {
            VuDraw(pDIS->hDC, pDIS->rcItem);
            return TRUE;
        }
        if (pDIS->CtlID == IDC_STATIC_ABOUT_LOGO) {
            HDC hdc = pDIS->hDC;
            RECT rc = pDIS->rcItem;
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;

            // Fill background with tab color
            HBRUSH hBg = WindowsTheme::IsUsingDarkMode() ? WindowsTheme::GetPageBackgroundBrush() : g_hTabBgBrush;
            FillRect(hdc, &rc, hBg);

            // Scale badge to current DPI
            UINT logoDpi = DpiUtil::GetWindowDpi(hWnd);
            int badgeW = DpiUtil::Scale(76, logoDpi);
            int badgeH = DpiUtil::Scale(76, logoDpi);
            int badgeX = (w - badgeW) / 2;
            int badgeY = (h - badgeH) / 2;

            if (g_pMonkeySoundsImage) {
                int oldLayout = SetLayout(hdc, 0);
                Gdiplus::Graphics graphics(hdc);
                graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                graphics.DrawImage(g_pMonkeySoundsImage, badgeX, badgeY, badgeW, badgeH);
                if (oldLayout != GDI_ERROR) SetLayout(hdc, oldLayout);
            } else if (g_hAppIcon) {
                int iconSz = DpiUtil::Scale(48, logoDpi);
                DrawIconEx(hdc, badgeX + (badgeW - iconSz) / 2, badgeY + (badgeH - iconSz) / 2, g_hAppIcon, iconSz, iconSz, 0, NULL, DI_NORMAL);
            }
            return TRUE;
        }
        break;
    }

    case WM_CTLCOLORSTATIC: {
        HDC hdcStatic = (HDC)wParam;
        HWND hwndStatic = (HWND)lParam;
        if (hwndStatic == g_hAboutTitle) {
            SetTextColor(hdcStatic, RGB(20, 20, 20));
        } else if (hwndStatic == g_hAboutDesc1 || hwndStatic == g_hAboutDesc2) {
            SetTextColor(hdcStatic, RGB(60, 60, 60));
        } else if (hwndStatic == g_hAboutCopy) {
            SetTextColor(hdcStatic, RGB(90, 90, 90));
        }
        SetBkColor(hdcStatic, RGB(249, 249, 249));
        SetBkMode(hdcStatic, TRANSPARENT);
        return (INT_PTR)g_hTabBgBrush;
    }

    case WM_CTLCOLORBTN:
    case WM_CTLCOLORDLG: {
        HDC hdcDlg = (HDC)wParam;
        SetBkColor(hdcDlg, RGB(249, 249, 249));
        SetBkMode(hdcDlg, TRANSPARENT);
        return (INT_PTR)g_hTabBgBrush;
    }

    case WM_TIMER:
        if (wParam == TIMER_CPU_ID) {
            UpdateCpuUsage();
        } else if (wParam == TIMER_VU_ID) {
            VuDecay();
        } else if (wParam == TIMER_AUTOMUTE_ID) {
            RefreshAutoMuteState();
            RefreshAppProfileState();
        } else if (wParam == TIMER_UPDATE_ID) {
            if (AppSettings::GetInstance().GetConfig().checkUpdatesInBackground) {
                StartAsyncUpdateCheck(hWnd, true);
            }
        } else if (wParam == TIMER_RESUME_ID) {
            KillTimer(hWnd, TIMER_RESUME_ID);
            AudioEngine::GetInstance().Reinitialize();
            InputHook::GetInstance().UninstallHooks();
            InputHook::GetInstance().InstallHooks(g_hInstance);
            InputHook::GetInstance().ResetKeyState();
        }
        break;

    case WM_POWERBROADCAST:
        if (wParam == PBT_APMSUSPEND) {
            InputHook::GetInstance().ResetKeyState();
        } else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
            SetTimer(hWnd, TIMER_RESUME_ID, 1500, NULL);
        }
        return TRUE;

    case WM_UPDATE_CHECK_RESULT: {
        UpdateCheckResult* res = reinterpret_cast<UpdateCheckResult*>(lParam);
        if (!res) break;

        if (g_hCheckUpdatesBtn) {
            SetButtonTextSafe(g_hCheckUpdatesBtn, TR("update.checkUpdates"));
            EnableControlSafe(g_hCheckUpdatesBtn, TRUE);
        }

        auto replaceToken = [](std::wstring str, const wchar_t* tok, const std::wstring& val) {
            size_t pos = str.find(tok);
            if (pos != std::wstring::npos) {
                str.replace(pos, wcslen(tok), val);
            }
            return str;
        };

        if (!res->fetchOk) {
            if (!res->silent) {
                WindowsTheme::DialogHookScope themeScope;
                MessageBoxW(hWnd,
                    TR("update.failed.body"),
                    TR("update.failed.title"), MB_OK | MB_ICONWARNING);
            }
        } else if (res->updateAvailable) {
            if (g_hStatusBar) {
                std::wstring sbMsg = L"  " + TRS("update.available.title") + L": " + res->latestTag;
                SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)sbMsg.c_str());
            }
            // Show at most one update dialog during the entire program run session
            if (!g_updateDialogOpen.load() && !g_updateDialogShownThisSession.exchange(true)) {
                g_updateDialogOpen = true;
                std::wstring msg = TRS("update.available.body");
                msg = replaceToken(msg, L"{0}", res->currentVersion);
                msg = replaceToken(msg, L"{1}", res->latestTag);
                WindowsTheme::DialogHookScope themeScope;
                int rc = MessageBoxW(hWnd, msg.c_str(), TR("update.available.title"), MB_YESNO | MB_ICONINFORMATION);
                g_updateDialogOpen = false;
                if (rc == IDYES) {
                    ShellExecuteW(hWnd, L"open", res->releaseUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
            } else if (!res->silent) {
                ShellExecuteW(hWnd, L"open", res->releaseUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        } else {
            if (!res->silent) {
                std::wstring msg = replaceToken(TRS("update.uptodate.body"), L"{0}", res->currentVersion);
                WindowsTheme::DialogHookScope themeScope;
                MessageBoxW(hWnd, msg.c_str(), TR("update.uptodate.title"), MB_OK | MB_ICONINFORMATION);
            }
        }

        delete res;
        break;
    }

    case WM_TRAYICON:
        if (lParam == WM_LBUTTONDBLCLK || lParam == WM_LBUTTONUP) {
            ShowMainWindow(hWnd);
        } else if (lParam == WM_RBUTTONUP) {
            ShowTrayMenu(hWnd);
        }
        break;

    case WM_NCHITTEST:
        return DefWindowProc(hWnd, message, wParam, lParam);

    case WM_CLOSE:
        ShowWindow(hWnd, SW_HIDE);
        return 0;

    case WM_NOTIFY: {
        LPNMHDR pnmh = (LPNMHDR)lParam;
        if (pnmh->idFrom == IDC_TAB_CONTROL && pnmh->code == TCN_SELCHANGE) {
            int curSel = TabCtrl_GetCurSel(g_hTabCtrl);
            UpdateTabVisibility(curSel);
        }
        break;
    }

    case WM_HSCROLL: {
        HWND hScrollBar = (HWND)lParam;
        if (hScrollBar == g_hKbVolSlider) {
            int pos = (int)SendMessageW(g_hKbVolSlider, TBM_GETPOS, 0, 0);
            AudioEngine::GetInstance().SetKeyboardVolume((float)pos / 100.0f);
            SaveCurrentSettings();
        } else if (hScrollBar == g_hMouseVolSlider) {
            int pos = (int)SendMessageW(g_hMouseVolSlider, TBM_GETPOS, 0, 0);
            AudioEngine::GetInstance().SetMouseVolume((float)pos / 100.0f);
            SaveCurrentSettings();
        }
        break;
    }

    case WM_COMMAND: {
        int wmId = LOWORD(wParam);
        int wmEvent = HIWORD(wParam);

        switch (wmId) {
        case IDC_CHK_KB_ENABLE:
            AudioEngine::GetInstance().SetKeyboardEnabled(Button_GetCheck(g_hKbEnable) == BST_CHECKED);
            SaveCurrentSettings();
            break;

        case IDC_CHK_MOUSE_ENABLE:
            AudioEngine::GetInstance().SetMouseEnabled(Button_GetCheck(g_hMouseEnable) == BST_CHECKED);
            SaveCurrentSettings();
            break;

        case IDC_COMBO_KB_PRESET:
            if (wmEvent == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(g_hKbPresetCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0) {
                    // CB_GETITEMDATA holds the original g_kbProfiles index
                    LRESULT profileIdx = SendMessageW(g_hKbPresetCombo, CB_GETITEMDATA, sel, 0);
                    if (profileIdx != CB_ERR && profileIdx < (LRESULT)g_kbProfiles.size()) {
                        AudioEngine::GetInstance().LoadKeyboardProfile(g_kbProfiles[profileIdx].profileJsonPath);
                        AudioEngine::GetInstance().PlayKey(VK_SPACE, true);
                        SaveCurrentSettings();
                        UpdateFavoriteButton(true);
                    }
                }
            }
            break;

        case IDC_COMBO_MOUSE_PRESET:
            if (wmEvent == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(g_hMousePresetCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0) {
                    LRESULT profileIdx = SendMessageW(g_hMousePresetCombo, CB_GETITEMDATA, sel, 0);
                    if (profileIdx != CB_ERR && profileIdx < (LRESULT)g_mouseProfiles.size()) {
                        AudioEngine::GetInstance().LoadMouseProfile(g_mouseProfiles[profileIdx].profileJsonPath);
                        AudioEngine::GetInstance().PlayMouse("left", true);
                        SaveCurrentSettings();
                        UpdateFavoriteButton(false);
                    }
                }
            }
            break;

        case IDC_BTN_KB_NEW: {
            std::wstring createdPath;
            if (ProfileWizard::Show(hWnd, true, createdPath)) {
                g_kbProfiles = AudioEngine::GetInstance().ScanKeyboardProfiles();
                if (!createdPath.empty() && fs::exists(createdPath)) {
                    AudioEngine::GetInstance().LoadKeyboardProfile(createdPath);
                    AudioEngine::GetInstance().PlayKey(VK_SPACE, true);
                }
                PopulatePresets();
                SaveCurrentSettings();
                SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)L"  New keyboard profile created!");
            }
            break;
        }

        case IDC_BTN_MOUSE_NEW: {
            std::wstring createdPath;
            if (ProfileWizard::Show(hWnd, false, createdPath)) {
                g_mouseProfiles = AudioEngine::GetInstance().ScanMouseProfiles();
                if (!createdPath.empty() && fs::exists(createdPath)) {
                    AudioEngine::GetInstance().LoadMouseProfile(createdPath);
                    AudioEngine::GetInstance().PlayMouse("left", true);
                }
                PopulatePresets();
                SaveCurrentSettings();
                SendMessageW(g_hStatusBar, SB_SETTEXTW, 0, (LPARAM)L"  New mouse profile created!");
            }
            break;
        }

        case IDC_BTN_KB_CUSTOM:
            ChooseCustomProfile(true);
            break;

        case IDC_BTN_MOUSE_CUSTOM:
            ChooseCustomProfile(false);
            break;

        case IDC_BTN_KB_TEST:
            TestCurrentProfile(true);
            break;

        case IDC_BTN_MOUSE_TEST:
            TestCurrentProfile(false);
            break;

        case IDC_BTN_KB_INFO:
            ShowProfileInfo(true);
            break;

        case IDC_BTN_MOUSE_INFO:
            ShowProfileInfo(false);
            break;

        case IDC_BTN_KB_EXPORT:
            ExportCurrentProfile(true);
            break;

        case IDC_BTN_MOUSE_EXPORT:
            ExportCurrentProfile(false);
            break;

        case IDC_BTN_KB_FAVORITE:
            ToggleFavorite(true);
            break;

        case IDC_BTN_MOUSE_FAVORITE:
            ToggleFavorite(false);
            break;

        case IDC_BTN_CHECK_UPDATES:
            StartAsyncUpdateCheck(hWnd, false);
            break;

        case IDC_BTN_GITHUB:
            ShellExecuteW(hWnd, L"open",
                L"https://github.com/NSTechBytes/MonkeySounds",
                nullptr, nullptr, SW_SHOWNORMAL);
            break;

        case IDC_BTN_DISCORD:
            ShellExecuteW(hWnd, L"open",
                L"https://discord.gg/fZejMxtMhf",
                nullptr, nullptr, SW_SHOWNORMAL);
            break;

        case IDC_BTN_PATREON:
            ShellExecuteW(hWnd, L"open",
                L"https://www.patreon.com/c/nstechbytes",
                nullptr, nullptr, SW_SHOWNORMAL);
            break;

        case IDC_CHK_AUTOSTART:
            SaveCurrentSettings();
            break;

        case IDC_CHK_STARTUP_NOTIF:
            SaveCurrentSettings();
            break;

        case IDC_CHK_IGNORE_AUTOREPEAT:
            SaveCurrentSettings();
            break;

        case IDC_CHK_MUTE_FULLSCREEN:
        case IDC_CHK_MUTE_EXCLUDED:
        case IDC_CHK_MUTE_MIC:
            SaveCurrentSettings();
            RefreshAutoMuteState();
            break;

        case IDC_BTN_EXCLUDED_APPS: {
            auto& excluded = AppSettings::GetInstance().GetConfig().excludedApps;
            if (ShowExcludedAppsDialog(hWnd, excluded)) {
                SaveCurrentSettings();
                RefreshAutoMuteState();
            }
            break;
        }

        case IDC_CHK_AUTO_PROFILE:
            SaveCurrentSettings();
            RefreshAppProfileState();
            break;

        case IDC_BTN_APP_PROFILES: {
            auto& rules = AppSettings::GetInstance().GetConfig().appProfileRules;
            if (ShowAppProfileDialog(hWnd, rules, g_kbProfiles, g_mouseProfiles)) {
                SaveCurrentSettings();
                RefreshAppProfileState();
            }
            break;
        }

        case IDC_BTN_GLOBAL_HOTKEYS: {
            if (ShowHotkeysDialog(hWnd, AppSettings::GetInstance().GetConfig())) {
                SaveCurrentSettings();
            }
            break;
        }

        case IDC_CHK_UPDATE_STARTUP:
            SaveCurrentSettings();
            break;

        case IDC_CHK_UPDATE_BG:
            SaveCurrentSettings();
            ConfigureBackgroundUpdateTimer(hWnd);
            if (AppSettings::GetInstance().GetConfig().checkUpdatesInBackground) {
                StartAsyncUpdateCheck(hWnd, true);
            }
            break;

        case IDC_COMBO_THEME:
            if (wmEvent == CBN_SELCHANGE) {
                SaveCurrentSettings();
                ApplyThemeToMainWindow(hWnd);
            }
            break;

        case IDC_COMBO_LANG:
            if (wmEvent == CBN_SELCHANGE) {
                SaveCurrentSettings();
                Lang::Load(AppSettings::GetInstance().GetConfig().language);
                ApplyLanguageToMainWindow(hWnd);
            }
            break;

        case IDC_COMBO_AUDIO_DEVICE:
            if (wmEvent == CBN_SELCHANGE) {
                SaveCurrentSettings();
                AudioEngine::GetInstance().SetOutputDevice(AppSettings::GetInstance().GetConfig().audioDeviceId);
            }
            break;

        // Tray menu commands
        case IDM_TRAY_SHOW:
            ShowMainWindow(hWnd);
            break;

        case IDM_TRAY_MUTE_KB: {
            bool nextState = !AudioEngine::GetInstance().IsKeyboardEnabled();
            AudioEngine::GetInstance().SetKeyboardEnabled(nextState);
            Button_SetCheck(g_hKbEnable, nextState ? BST_CHECKED : BST_UNCHECKED);
            SaveCurrentSettings();
            break;
        }

        case IDM_TRAY_MUTE_MOUSE: {
            bool nextState = !AudioEngine::GetInstance().IsMouseEnabled();
            AudioEngine::GetInstance().SetMouseEnabled(nextState);
            Button_SetCheck(g_hMouseEnable, nextState ? BST_CHECKED : BST_UNCHECKED);
            SaveCurrentSettings();
            break;
        }

        case IDM_TRAY_EXIT:
            DestroyWindow(hWnd);
            break;

        default:
            return DefWindowProc(hWnd, message, wParam, lParam);
        }
        break;
    }

    case WM_VU_PULSE:
        VuPulse();
        break;

    case WM_SETTINGCHANGE:
        ApplyThemeToMainWindow(hWnd);
        break;

    case WM_DPICHANGED: {
        UINT newDpi = HIWORD(wParam);
        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hWnd, nullptr,
            suggested->left, suggested->top,
            suggested->right  - suggested->left,
            suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        CreateScaledFonts(newDpi);
        LayoutControls(hWnd, newDpi);
        ApplyFontsToControls();
        ApplyThemeToMainWindow(hWnd);
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hWnd, &ps);
        EndPaint(hWnd, &ps);
        break;
    }

    case WM_HOTKEY: {
        int hkId = static_cast<int>(wParam);
        auto cycleFavorite = [](bool isKeyboard) {
            const auto& cfg = AppSettings::GetInstance().GetConfig();
            const auto& profiles = isKeyboard ? g_kbProfiles : g_mouseProfiles;
            const auto& favs = isKeyboard ? cfg.kbFavorites : cfg.mouseFavorites;
            std::vector<size_t> favIndices;
            for (size_t i = 0; i < profiles.size(); ++i) {
                for (const auto& f : favs) {
                    if (_wcsicmp(f.c_str(), profiles[i].profileJsonPath.c_str()) == 0) {
                        favIndices.push_back(i);
                        break;
                    }
                }
            }
            if (favIndices.empty()) return;

            std::wstring curPath = isKeyboard
                ? AudioEngine::GetInstance().GetCurrentKeyboardProfilePath()
                : AudioEngine::GetInstance().GetCurrentMouseProfilePath();
            size_t nextPos = 0;
            for (size_t k = 0; k < favIndices.size(); ++k) {
                if (_wcsicmp(curPath.c_str(), profiles[favIndices[k]].profileJsonPath.c_str()) == 0) {
                    nextPos = (k + 1) % favIndices.size();
                    break;
                }
            }

            const std::wstring& targetPath = profiles[favIndices[nextPos]].profileJsonPath;
            if (isKeyboard) {
                AudioEngine::GetInstance().LoadKeyboardProfile(targetPath);
                AudioEngine::GetInstance().PlayKey(VK_SPACE, true);
            } else {
                AudioEngine::GetInstance().LoadMouseProfile(targetPath);
                AudioEngine::GetInstance().PlayMouse("left", true);
            }
            PopulatePresets();
            SaveCurrentSettings();
        };

        if (hkId == HK_TOGGLE_KEYBOARD) {
            bool nextState = !AudioEngine::GetInstance().IsKeyboardEnabled();
            AudioEngine::GetInstance().SetKeyboardEnabled(nextState);
            Button_SetCheck(g_hKbEnable, nextState ? BST_CHECKED : BST_UNCHECKED);
            SaveCurrentSettings();
        } else if (hkId == HK_TOGGLE_MOUSE) {
            bool nextState = !AudioEngine::GetInstance().IsMouseEnabled();
            AudioEngine::GetInstance().SetMouseEnabled(nextState);
            Button_SetCheck(g_hMouseEnable, nextState ? BST_CHECKED : BST_UNCHECKED);
            SaveCurrentSettings();
        } else if (hkId == HK_MUTE_ALL) {
            bool anyEnabled = AudioEngine::GetInstance().IsKeyboardEnabled() || AudioEngine::GetInstance().IsMouseEnabled();
            bool nextState = !anyEnabled;
            AudioEngine::GetInstance().SetKeyboardEnabled(nextState);
            AudioEngine::GetInstance().SetMouseEnabled(nextState);
            Button_SetCheck(g_hKbEnable, nextState ? BST_CHECKED : BST_UNCHECKED);
            Button_SetCheck(g_hMouseEnable, nextState ? BST_CHECKED : BST_UNCHECKED);
            SaveCurrentSettings();
        } else if (hkId == HK_CYCLE_KB_FAV) {
            cycleFavorite(true);
        } else if (hkId == HK_CYCLE_MOUSE_FAV) {
            cycleFavorite(false);
        }
        break;
    }

    case WM_DESTROY: {
        NOTIFYICONDATA nid = {};
        nid.cbSize = sizeof(NOTIFYICONDATA);
        nid.hWnd = hWnd;
        nid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        InputHook::GetInstance().UninstallHooks();
        AudioEngine::GetInstance().Shutdown();
        if (g_hFgWinEventHook) { UnhookWinEvent(g_hFgWinEventHook); g_hFgWinEventHook = NULL; }
        UnregisterAllHotkeys(hWnd);
        KillTimer(hWnd, TIMER_CPU_ID);
        KillTimer(hWnd, TIMER_VU_ID);
        KillTimer(hWnd, TIMER_AUTOMUTE_ID);
        KillTimer(hWnd, TIMER_UPDATE_ID);
        KillTimer(hWnd, TIMER_RESUME_ID);
        if (g_hVuBgBrush) { DeleteObject(g_hVuBgBrush); g_hVuBgBrush = NULL; }
        CoUninitialize();
        PostQuitMessage(0);
        ExitProcess(0);
        break;
    }

    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}
