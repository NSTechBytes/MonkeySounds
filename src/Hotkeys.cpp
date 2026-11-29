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
#include "Hotkeys.h"
#include "AppSettings.h"
#include "WindowsTheme.h"
#include "DpiUtil.h"
#include "Lang.h"
#include <commctrl.h>
#include <algorithm>
#include <sstream>
#include <vector>

namespace {

constexpr int kHotkeyCount = 5;

constexpr int IDC_HK_DESC       = 2101;
constexpr int IDC_HK_BTN_BASE   = 2110; // 2110..2114
constexpr int IDC_HK_CLR_BASE   = 2120; // 2120..2124
constexpr int IDC_HK_OK         = 2130;
constexpr int IDC_HK_CANCEL     = 2131;

std::string ToLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(::tolower(c)); });
    return s;
}

std::string VkToString(UINT vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num" + std::to_string(vk - VK_NUMPAD0);

    switch (vk) {
    case VK_SPACE:  return "Space";
    case VK_RETURN: return "Enter";
    case VK_TAB:    return "Tab";
    case VK_INSERT: return "Insert";
    case VK_DELETE: return "Delete";
    case VK_HOME:   return "Home";
    case VK_END:    return "End";
    case VK_PRIOR:  return "PageUp";
    case VK_NEXT:   return "PageDown";
    case VK_UP:     return "Up";
    case VK_DOWN:   return "Down";
    case VK_LEFT:   return "Left";
    case VK_RIGHT:  return "Right";
    case VK_PAUSE:  return "Pause";
    case VK_OEM_3:  return "`";
    case VK_OEM_MINUS: return "-";
    case VK_OEM_PLUS:  return "=";
    case VK_OEM_4:  return "[";
    case VK_OEM_6:  return "]";
    case VK_OEM_1:  return ";";
    case VK_OEM_7:  return "'";
    case VK_OEM_COMMA:  return ",";
    case VK_OEM_PERIOD: return ".";
    case VK_OEM_2:  return "/";
    case VK_OEM_5:  return "\\";
    default: break;
    }

    UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    WCHAR buf[64] = {};
    if (GetKeyNameTextW(static_cast<LONG>(scan << 16), buf, 64) > 0) {
        int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
        if (n > 1) {
            std::string out(n - 1, '\0');
            WideCharToMultiByte(CP_UTF8, 0, buf, -1, &out[0], n, nullptr, nullptr);
            return out;
        }
    }
    return {};
}

UINT StringToVk(const std::string& token) {
    std::string low = ToLowerAscii(token);
    if (low.size() == 1) {
        char c = low[0];
        if (c >= 'a' && c <= 'z') return static_cast<UINT>(c - 'a' + 'A');
        if (c >= '0' && c <= '9') return static_cast<UINT>(c);
        switch (c) {
        case '`': return VK_OEM_3;
        case '-': return VK_OEM_MINUS;
        case '=': return VK_OEM_PLUS;
        case '[': return VK_OEM_4;
        case ']': return VK_OEM_6;
        case ';': return VK_OEM_1;
        case '\'': return VK_OEM_7;
        case ',': return VK_OEM_COMMA;
        case '.': return VK_OEM_PERIOD;
        case '/': return VK_OEM_2;
        case '\\': return VK_OEM_5;
        default: break;
        }
    }
    if (low.size() >= 2 && low[0] == 'f') {
        int num = std::atoi(low.c_str() + 1);
        if (num >= 1 && num <= 24) return static_cast<UINT>(VK_F1 + num - 1);
    }
    if (low.rfind("num", 0) == 0 && low.size() == 4 && low[3] >= '0' && low[3] <= '9') {
        return static_cast<UINT>(VK_NUMPAD0 + (low[3] - '0'));
    }
    if (low == "space") return VK_SPACE;
    if (low == "enter" || low == "return") return VK_RETURN;
    if (low == "tab") return VK_TAB;
    if (low == "insert") return VK_INSERT;
    if (low == "delete" || low == "del") return VK_DELETE;
    if (low == "home") return VK_HOME;
    if (low == "end") return VK_END;
    if (low == "pageup" || low == "pgup") return VK_PRIOR;
    if (low == "pagedown" || low == "pgdn") return VK_NEXT;
    if (low == "up") return VK_UP;
    if (low == "down") return VK_DOWN;
    if (low == "left") return VK_LEFT;
    if (low == "right") return VK_RIGHT;
    if (low == "pause") return VK_PAUSE;
    return 0;
}

bool IsModifierVk(UINT vk) {
    return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_MENU    || vk == VK_LMENU    || vk == VK_RMENU    ||
           vk == VK_SHIFT   || vk == VK_LSHIFT   || vk == VK_RSHIFT   ||
           vk == VK_LWIN    || vk == VK_RWIN;
}

std::wstring Utf8ToWideLocal(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring w(n - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    return w;
}

struct HotkeysDialogState {
    HWND hWnd = NULL;
    HWND hDesc = NULL;
    HWND hLabels[kHotkeyCount] = {};
    HWND hButtons[kHotkeyCount] = {};
    HWND hClearBtns[kHotkeyCount] = {};
    HWND hOk = NULL;
    HWND hCancel = NULL;
    HFONT hFont = NULL;
    std::string bindings[kHotkeyCount];
    int capturingRow = -1;
    bool accepted = false;
};

void UpdateHotkeyButtonText(HotkeysDialogState* state, int row) {
    if (state->capturingRow == row) {
        SetWindowTextW(state->hButtons[row], TR("hotkeys.pressKeys"));
    } else if (state->bindings[row].empty()) {
        SetWindowTextW(state->hButtons[row], TR("hotkeys.none"));
    } else {
        SetWindowTextW(state->hButtons[row], Utf8ToWideLocal(state->bindings[row]).c_str());
    }
}

LRESULT CALLBACK CaptureButtonSubclassProc(HWND hBtn, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* state = reinterpret_cast<HotkeysDialogState*>(dwRefData);
    int row = static_cast<int>(uIdSubclass);

    if (state && state->capturingRow == row) {
        if (msg == WM_GETDLGCODE) {
            return DLGC_WANTALLKEYS;
        }
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
            UINT vk = static_cast<UINT>(wParam);
            if (vk == VK_ESCAPE) {
                state->capturingRow = -1;
                UpdateHotkeyButtonText(state, row);
                return 0;
            }
            if (vk == VK_BACK && !(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
                state->bindings[row].clear();
                state->capturingRow = -1;
                UpdateHotkeyButtonText(state, row);
                return 0;
            }
            if (IsModifierVk(vk)) {
                return 0;
            }

            UINT mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
            if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;
            if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;

            // Require at least one modifier (or F1..F12) so single letters don't hijack typing
            if (mods == 0 && !(vk >= VK_F1 && vk <= VK_F24)) {
                return 0;
            }

            HotkeySpec spec{ mods, vk };
            std::string formatted = FormatHotkeyString(spec);
            if (!formatted.empty()) {
                // Clear duplicate assignment on another row
                for (int i = 0; i < kHotkeyCount; ++i) {
                    if (i != row && state->bindings[i] == formatted) {
                        state->bindings[i].clear();
                        UpdateHotkeyButtonText(state, i);
                    }
                }
                state->bindings[row] = formatted;
            }
            state->capturingRow = -1;
            UpdateHotkeyButtonText(state, row);
            return 0;
        }
        if (msg == WM_KILLFOCUS) {
            state->capturingRow = -1;
            UpdateHotkeyButtonText(state, row);
        }
    }

    return DefSubclassProc(hBtn, msg, wParam, lParam);
}

LRESULT CALLBACK HotkeysWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<HotkeysDialogState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));

    switch (message) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        state = reinterpret_cast<HotkeysDialogState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        state->hWnd = hWnd;

        UINT dpi = DpiUtil::GetWindowDpi(hWnd);
        auto S = [dpi](int v) { return DpiUtil::Scale(v, dpi); };

        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(ncm);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        ncm.lfMessageFont.lfHeight = -MulDiv(9, static_cast<int>(dpi), 72);
        state->hFont = CreateFontIndirectW(&ncm.lfMessageFont);

        HINSTANCE hInst = cs->hInstance;
        RECT rc{};
        GetClientRect(hWnd, &rc);
        int W = rc.right;
        int H = rc.bottom;
        int pad = S(14);

        state->hDesc = CreateWindowExW(0, L"STATIC", TR("hotkeys.desc"),
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            pad, pad, W - 2 * pad, S(32), hWnd, (HMENU)(INT_PTR)IDC_HK_DESC, hInst, NULL);
        SendMessageW(state->hDesc, WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);

        const char* labelKeys[kHotkeyCount] = {
            "hotkeys.toggleKb",
            "hotkeys.toggleMouse",
            "hotkeys.muteAll",
            "hotkeys.cycleKbFav",
            "hotkeys.cycleMouseFav"
        };

        int rowY = pad + S(40);
        int rowStep = S(32);
        int lblW = S(195);
        int clrW = S(28);
        int btnW = W - 2 * pad - lblW - clrW - S(12);

        for (int i = 0; i < kHotkeyCount; ++i) {
            int y = rowY + i * rowStep;
            state->hLabels[i] = CreateWindowExW(0, L"STATIC", TR(labelKeys[i]),
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                pad, y + S(4), lblW, S(20), hWnd, NULL, hInst, NULL);
            SendMessageW(state->hLabels[i], WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);

            state->hButtons[i] = CreateWindowExW(0, L"BUTTON", L"",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                pad + lblW + S(6), y, btnW, S(25), hWnd, (HMENU)(INT_PTR)(IDC_HK_BTN_BASE + i), hInst, NULL);
            SendMessageW(state->hButtons[i], WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);
            SetWindowSubclass(state->hButtons[i], CaptureButtonSubclassProc, static_cast<UINT_PTR>(i), reinterpret_cast<DWORD_PTR>(state));
            UpdateHotkeyButtonText(state, i);

            state->hClearBtns[i] = CreateWindowExW(0, L"BUTTON", L"\u2715",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                W - pad - clrW, y, clrW, S(25), hWnd, (HMENU)(INT_PTR)(IDC_HK_CLR_BASE + i), hInst, NULL);
            SendMessageW(state->hClearBtns[i], WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);
        }

        int okBtnW = S(86);
        int btnY = H - pad - S(28);
        state->hCancel = CreateWindowExW(0, L"BUTTON", TR("wizard.btn.cancel"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            W - pad - okBtnW, btnY, okBtnW, S(28), hWnd, (HMENU)(INT_PTR)IDC_HK_CANCEL, hInst, NULL);
        SendMessageW(state->hCancel, WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);

        state->hOk = CreateWindowExW(0, L"BUTTON", TR("common.ok"),
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
            W - pad - 2 * okBtnW - S(8), btnY, okBtnW, S(28), hWnd, (HMENU)(INT_PTR)IDC_HK_OK, hInst, NULL);
        SendMessageW(state->hOk, WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);

        WindowsTheme::ApplyToControlTree(hWnd);
        return 0;
    }

    case WM_ERASEBKGND:
        if (WindowsTheme::IsUsingDarkMode()) {
            RECT rc{};
            GetClientRect(hWnd, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, WindowsTheme::GetDarkBackgroundBrush());
            return 1;
        }
        break;

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        if (WindowsTheme::IsUsingDarkMode()) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, WindowsTheme::GetTextColor());
            SetBkColor(hdc, WindowsTheme::GetDarkBackgroundColor());
            return reinterpret_cast<INT_PTR>(WindowsTheme::GetDarkBackgroundBrush());
        }
        break;

    case WM_COMMAND: {
        if (!state) break;
        int id = LOWORD(wParam);
        if (id >= IDC_HK_BTN_BASE && id < IDC_HK_BTN_BASE + kHotkeyCount) {
            int row = id - IDC_HK_BTN_BASE;
            int prev = state->capturingRow;
            state->capturingRow = (prev == row) ? -1 : row;
            if (prev >= 0 && prev < kHotkeyCount) UpdateHotkeyButtonText(state, prev);
            UpdateHotkeyButtonText(state, row);
            if (state->capturingRow == row) SetFocus(state->hButtons[row]);
        } else if (id >= IDC_HK_CLR_BASE && id < IDC_HK_CLR_BASE + kHotkeyCount) {
            int row = id - IDC_HK_CLR_BASE;
            state->capturingRow = -1;
            state->bindings[row].clear();
            UpdateHotkeyButtonText(state, row);
        } else if (id == IDC_HK_OK) {
            state->accepted = true;
            DestroyWindow(hWnd);
        } else if (id == IDC_HK_CANCEL) {
            state->accepted = false;
            DestroyWindow(hWnd);
        }
        break;
    }

    case WM_CLOSE:
        if (state) state->accepted = false;
        DestroyWindow(hWnd);
        return 0;

    case WM_DESTROY:
        if (state && state->hFont) {
            DeleteObject(state->hFont);
            state->hFont = NULL;
        }
        return 0;
    }

    return DefWindowProcW(hWnd, message, wParam, lParam);
}

} // namespace

HotkeySpec ParseHotkeyString(const std::string& str) {
    HotkeySpec spec;
    if (str.empty()) return spec;

    std::stringstream ss(str);
    std::string part;
    while (std::getline(ss, part, '+')) {
        size_t f = part.find_first_not_of(" \t");
        if (f == std::string::npos) continue;
        size_t l = part.find_last_not_of(" \t");
        part = part.substr(f, l - f + 1);

        std::string low = ToLowerAscii(part);
        if (low == "ctrl" || low == "control") {
            spec.modifiers |= MOD_CONTROL;
        } else if (low == "alt") {
            spec.modifiers |= MOD_ALT;
        } else if (low == "shift") {
            spec.modifiers |= MOD_SHIFT;
        } else if (low == "win") {
            spec.modifiers |= MOD_WIN;
        } else {
            UINT vk = StringToVk(part);
            if (vk != 0) spec.vk = vk;
        }
    }
    if (spec.vk == 0) spec.modifiers = 0;
    return spec;
}

std::string FormatHotkeyString(const HotkeySpec& spec) {
    if (spec.vk == 0) return {};
    std::string keyName = VkToString(spec.vk);
    if (keyName.empty()) return {};

    std::string out;
    if (spec.modifiers & MOD_CONTROL) out += "Ctrl+";
    if (spec.modifiers & MOD_ALT)     out += "Alt+";
    if (spec.modifiers & MOD_SHIFT)   out += "Shift+";
    if (spec.modifiers & MOD_WIN)     out += "Win+";
    out += keyName;
    return out;
}

void RegisterConfiguredHotkeys(HWND hWnd, const AppConfig& cfg) {
    if (!hWnd) return;
    UnregisterAllHotkeys(hWnd);

    struct Entry { int id; const std::string& str; };
    Entry entries[] = {
        { HK_TOGGLE_KEYBOARD, cfg.hkToggleKeyboard },
        { HK_TOGGLE_MOUSE,    cfg.hkToggleMouse },
        { HK_MUTE_ALL,        cfg.hkMuteAll },
        { HK_CYCLE_KB_FAV,    cfg.hkCycleKbFavorite },
        { HK_CYCLE_MOUSE_FAV, cfg.hkCycleMouseFavorite }
    };

    for (const auto& e : entries) {
        HotkeySpec spec = ParseHotkeyString(e.str);
        if (spec.vk != 0) {
            RegisterHotKey(hWnd, e.id, spec.modifiers | MOD_NOREPEAT, spec.vk);
        }
    }
}

void UnregisterAllHotkeys(HWND hWnd) {
    if (!hWnd) return;
    for (int id = HK_TOGGLE_KEYBOARD; id <= HK_CYCLE_MOUSE_FAV; ++id) {
        UnregisterHotKey(hWnd, id);
    }
}

bool ShowHotkeysDialog(HWND hParent, AppConfig& inOutCfg) {
    static const wchar_t* kClassName = L"MonkeySoundsHotkeysDialog";
    static bool registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = HotkeysWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    HotkeysDialogState state;
    state.bindings[0] = inOutCfg.hkToggleKeyboard;
    state.bindings[1] = inOutCfg.hkToggleMouse;
    state.bindings[2] = inOutCfg.hkMuteAll;
    state.bindings[3] = inOutCfg.hkCycleKbFavorite;
    state.bindings[4] = inOutCfg.hkCycleMouseFavorite;

    UINT dpi = DpiUtil::GetWindowDpi(hParent);
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | (Lang::IsRTL() ? WS_EX_LAYOUTRTL : 0);
    RECT rcDesired{ 0, 0, DpiUtil::Scale(430, dpi), DpiUtil::Scale(272, dpi) };
    AdjustWindowRectEx(&rcDesired, style, FALSE, exStyle);
    int w = rcDesired.right - rcDesired.left;
    int h = rcDesired.bottom - rcDesired.top;

    RECT rcParent{};
    GetWindowRect(hParent, &rcParent);
    int x = rcParent.left + ((rcParent.right - rcParent.left) - w) / 2;
    int y = rcParent.top + ((rcParent.bottom - rcParent.top) - h) / 2;

    UnregisterAllHotkeys(hParent);
    EnableWindow(hParent, FALSE);

    HWND hDlg = CreateWindowExW(
        exStyle, kClassName, TR("hotkeys.title"),
        style, x, y, w, h, hParent, NULL, hInst, &state
    );

    if (!hDlg) {
        EnableWindow(hParent, TRUE);
        RegisterConfiguredHotkeys(hParent, inOutCfg);
        return false;
    }

    MSG msg;
    while (IsWindow(hDlg) && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(hParent, TRUE);
    SetForegroundWindow(hParent);

    if (state.accepted) {
        inOutCfg.hkToggleKeyboard     = state.bindings[0];
        inOutCfg.hkToggleMouse        = state.bindings[1];
        inOutCfg.hkMuteAll            = state.bindings[2];
        inOutCfg.hkCycleKbFavorite    = state.bindings[3];
        inOutCfg.hkCycleMouseFavorite = state.bindings[4];
    }
    RegisterConfiguredHotkeys(hParent, inOutCfg);
    return state.accepted;
}
