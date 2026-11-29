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
#include "AppProfileDialog.h"
#include "AppSettings.h"
#include "AudioEngine.h"
#include "WindowsTheme.h"
#include "DpiUtil.h"
#include "Lang.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <set>
#include <filesystem>
#include <string>

#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif

namespace fs = std::filesystem;

namespace {

// ---------------------------------------------------------------------------
// Control IDs
// ---------------------------------------------------------------------------
constexpr int IDC_APD_DESC        = 3001;
constexpr int IDC_APD_LIST        = 3002;
constexpr int IDC_APD_BTN_REMOVE  = 3003;
constexpr int IDC_APD_LBL_APP     = 3004;
constexpr int IDC_APD_EDIT_APP    = 3005;
constexpr int IDC_APD_COMBO_RUN   = 3006;
constexpr int IDC_APD_LBL_KB      = 3007;
constexpr int IDC_APD_COMBO_KB    = 3008;
constexpr int IDC_APD_LBL_MOUSE   = 3009;
constexpr int IDC_APD_COMBO_MOUSE = 3010;
constexpr int IDC_APD_BTN_ADD     = 3011;
constexpr int IDC_APD_BTN_OK      = 3012;
constexpr int IDC_APD_BTN_CANCEL  = 3013;

// ---------------------------------------------------------------------------
// Helpers shared with ExcludedAppsDialog â€” duplicated to keep files independent
// ---------------------------------------------------------------------------
static std::wstring GetProcessExeForHwnd(HWND hwnd) {
    if (!hwnd) return {};
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return {};
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return {};
    WCHAR path[MAX_PATH] = {};
    DWORD len = MAX_PATH;
    std::wstring name;
    if (QueryFullProcessImageNameW(hProc, 0, path, &len) && len > 0)
        name = fs::path(path).filename().wstring();
    CloseHandle(hProc);
    return name;
}

static bool IsShellWindow(HWND hwnd) {
    WCHAR cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    return (_wcsicmp(cls, L"Progman") == 0 || _wcsicmp(cls, L"WorkerW") == 0 ||
            _wcsicmp(cls, L"Shell_TrayWnd") == 0 || _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0);
}

struct RunningCollector { std::set<std::wstring> seen; std::vector<std::wstring> names; };

static BOOL CALLBACK EnumRunningForApdProc(HWND hwnd, LPARAM lp) {
    if (!IsWindowVisible(hwnd) || IsShellWindow(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER)) return TRUE;
    if (!GetWindowTextLengthW(hwnd)) return TRUE;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    std::wstring exe = GetProcessExeForHwnd(hwnd);
    if (exe.empty()) return TRUE;
    std::wstring lo = exe; std::transform(lo.begin(), lo.end(), lo.begin(), ::towlower);
    auto* c = reinterpret_cast<RunningCollector*>(lp);
    if (c->seen.insert(lo).second) c->names.push_back(std::move(exe));
    return TRUE;
}

static std::wstring NormalizeExe(std::wstring s) {
    size_t f = s.find_first_not_of(L" \t\r\n");
    if (f == std::wstring::npos) return {};
    s = s.substr(f, s.find_last_not_of(L" \t\r\n") - f + 1);
    size_t sl = s.find_last_of(L"\\/");
    if (sl != std::wstring::npos) s = s.substr(sl + 1);
    if (s.find(L'.') == std::wstring::npos) s += L".exe";
    return s;
}

// ---------------------------------------------------------------------------
// Profile name from path
// ---------------------------------------------------------------------------
static std::wstring ProfileDisplayName(const std::wstring& path,
                                       const std::vector<SoundProfileInfo>& profiles) {
    if (path.empty()) return TR("appProfile.noChange");
    for (const auto& p : profiles)
        if (_wcsicmp(p.profileJsonPath.c_str(), path.c_str()) == 0)
            return std::wstring(p.name.begin(), p.name.end());
    // Fall back to filename stem
    return fs::path(path).stem().wstring();
}

// ---------------------------------------------------------------------------
// Dialog state
// ---------------------------------------------------------------------------
struct ApdState {
    HWND hDesc     = NULL, hList     = NULL, hBtnRemove = NULL;
    HWND hLblApp   = NULL, hEditApp  = NULL, hComboRun  = NULL;
    HWND hLblKb    = NULL, hComboKb  = NULL;
    HWND hLblMouse = NULL, hComboMouse = NULL;
    HWND hBtnAdd   = NULL, hBtnOk   = NULL, hBtnCancel = NULL;
    HFONT hFont = NULL;
    std::vector<AppProfileRule> rules;
    const std::vector<SoundProfileInfo>* kbProfiles   = nullptr;
    const std::vector<SoundProfileInfo>* mouseProfiles = nullptr;
    bool accepted = false;
};

// ---------------------------------------------------------------------------
// List refresh
// ---------------------------------------------------------------------------
static void RefreshRuleList(ApdState* s) {
    SendMessageW(s->hList, LB_RESETCONTENT, 0, 0);
    for (const auto& r : s->rules) {
        std::wstring kbName    = ProfileDisplayName(r.keyboardProfilePath, *s->kbProfiles);
        std::wstring mouseName = ProfileDisplayName(r.mouseProfilePath,    *s->mouseProfiles);
        std::wstring entry = r.processExe + L"  â†’  KB: " + kbName + L"   Mouse: " + mouseName;
        SendMessageW(s->hList, LB_ADDSTRING, 0, (LPARAM)entry.c_str());
    }
}

// ---------------------------------------------------------------------------
// Populate running apps combo
// ---------------------------------------------------------------------------
static void PopulateRunningApps(HWND hCombo) {
    SendMessageW(hCombo, CB_RESETCONTENT, 0, 0);
    SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)TR("appProfile.pickApp"));
    RunningCollector col;
    EnumWindows(EnumRunningForApdProc, (LPARAM)&col);
    std::sort(col.names.begin(), col.names.end(),
              [](const std::wstring& a, const std::wstring& b) {
                  std::wstring la = a, lb = b;
                  std::transform(la.begin(), la.end(), la.begin(), ::towlower);
                  std::transform(lb.begin(), lb.end(), lb.begin(), ::towlower);
                  return la < lb;
              });
    for (const auto& n : col.names)
        SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)n.c_str());
    SendMessageW(hCombo, CB_SETCURSEL, 0, 0);
}

// ---------------------------------------------------------------------------
// Populate profile combos (index 0 = "No change", then profiles)
// ---------------------------------------------------------------------------
static void PopulateProfileCombo(HWND hCombo, const std::vector<SoundProfileInfo>& profiles) {
    SendMessageW(hCombo, CB_RESETCONTENT, 0, 0);
    SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)TR("appProfile.noChange"));
    for (const auto& p : profiles) {
        std::wstring name(p.name.begin(), p.name.end());
        SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)name.c_str());
    }
    SendMessageW(hCombo, CB_SETCURSEL, 0, 0);
}

// ---------------------------------------------------------------------------
// Get selected profile path from combo (index 0 = empty = no change)
// ---------------------------------------------------------------------------
static std::wstring GetComboProfilePath(HWND hCombo,
                                        const std::vector<SoundProfileInfo>& profiles) {
    int sel = (int)SendMessageW(hCombo, CB_GETCURSEL, 0, 0);
    if (sel <= 0 || sel - 1 >= (int)profiles.size()) return {};
    return profiles[sel - 1].profileJsonPath;
}

// ---------------------------------------------------------------------------
// WndProc
// ---------------------------------------------------------------------------
static LRESULT CALLBACK ApdWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ApdState* state = reinterpret_cast<ApdState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lParam);
        state = reinterpret_cast<ApdState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)state);

        UINT dpi = DpiUtil::GetWindowDpi(hWnd);
        auto S = [&](int v) { return DpiUtil::Scale(v, dpi); };

        HINSTANCE hI = (HINSTANCE)GetWindowLongPtrW(hWnd, GWLP_HINSTANCE);

        // Create font
        LOGFONTW lf{}; lf.lfHeight = -MulDiv(9, dpi, 72); lf.lfQuality = CLEARTYPE_QUALITY;
        wcscpy_s(lf.lfFaceName, L"Segoe UI");
        state->hFont = CreateFontIndirectW(&lf);
        auto sf = [&](HWND h) { SendMessageW(h, WM_SETFONT, (WPARAM)state->hFont, TRUE); };

        int W = 480, pH = 24, py = 10;

        state->hDesc = CreateWindowExW(0, L"STATIC", TR("appProfile.desc"),
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            S(10), S(py), S(460), S(32), hWnd, (HMENU)(INT_PTR)IDC_APD_DESC, hI, NULL);
        sf(state->hDesc); py += 36;

        // List box
        state->hList = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", NULL,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            S(10), S(py), S(W - 115), S(130), hWnd, (HMENU)(INT_PTR)IDC_APD_LIST, hI, NULL);
        sf(state->hList);

        state->hBtnRemove = CreateWindowExW(0, L"BUTTON", TR("appProfile.removeBtn"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            S(W - 100), S(py), S(90), S(pH), hWnd, (HMENU)(INT_PTR)IDC_APD_BTN_REMOVE, hI, NULL);
        sf(state->hBtnRemove); py += 134;

        // Separator label: pick app
        state->hLblApp = CreateWindowExW(0, L"STATIC", TR("appProfile.addLbl"),
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            S(10), S(py), S(460), S(18), hWnd, (HMENU)(INT_PTR)IDC_APD_LBL_APP, hI, NULL);
        sf(state->hLblApp); py += 20;

        state->hEditApp = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", NULL,
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            S(10), S(py), S(W - 115), S(pH), hWnd, (HMENU)(INT_PTR)IDC_APD_EDIT_APP, hI, NULL);
        sf(state->hEditApp);

        state->hBtnAdd = CreateWindowExW(0, L"BUTTON", TR("appProfile.addBtn"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            S(W - 100), S(py), S(90), S(pH), hWnd, (HMENU)(INT_PTR)IDC_APD_BTN_ADD, hI, NULL);
        sf(state->hBtnAdd); py += 28;

        // Running apps combo
        state->hComboRun = CreateWindowExW(0, L"COMBOBOX", NULL,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL,
            S(10), S(py), S(W - 115), S(200), hWnd, (HMENU)(INT_PTR)IDC_APD_COMBO_RUN, hI, NULL);
        sf(state->hComboRun);
        PopulateRunningApps(state->hComboRun); py += 30;

        // Keyboard profile (left column)
        state->hLblKb = CreateWindowExW(0, L"STATIC", TR("appProfile.kbLbl"),
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            S(10), S(py), S(225), S(18), hWnd, (HMENU)(INT_PTR)IDC_APD_LBL_KB, hI, NULL);
        sf(state->hLblKb);

        // Mouse profile (right column)
        state->hLblMouse = CreateWindowExW(0, L"STATIC", TR("appProfile.mouseLbl"),
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            S(245), S(py), S(225), S(18), hWnd, (HMENU)(INT_PTR)IDC_APD_LBL_MOUSE, hI, NULL);
        sf(state->hLblMouse); py += 20;

        state->hComboKb = CreateWindowExW(0, L"COMBOBOX", NULL,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL,
            S(10), S(py), S(225), S(200), hWnd, (HMENU)(INT_PTR)IDC_APD_COMBO_KB, hI, NULL);
        sf(state->hComboKb);
        PopulateProfileCombo(state->hComboKb, *state->kbProfiles);

        state->hComboMouse = CreateWindowExW(0, L"COMBOBOX", NULL,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL,
            S(245), S(py), S(225), S(200), hWnd, (HMENU)(INT_PTR)IDC_APD_COMBO_MOUSE, hI, NULL);
        sf(state->hComboMouse);
        PopulateProfileCombo(state->hComboMouse, *state->mouseProfiles); py += 30;

        // OK / Cancel
        py += 6;
        state->hBtnOk = CreateWindowExW(0, L"BUTTON", TR("common.ok"),
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            S(W - 200), S(py), S(90), S(pH), hWnd, (HMENU)(INT_PTR)IDC_APD_BTN_OK, hI, NULL);
        sf(state->hBtnOk);
        state->hBtnCancel = CreateWindowExW(0, L"BUTTON", TR("wizard.btn.cancel"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            S(W - 100), S(py), S(90), S(pH), hWnd, (HMENU)(INT_PTR)IDC_APD_BTN_CANCEL, hI, NULL);
        sf(state->hBtnCancel);

        RefreshRuleList(state);
        WindowsTheme::ApplyToControlTree(hWnd);
        break;
    }

    case WM_ERASEBKGND:
        if (WindowsTheme::IsUsingDarkMode()) {
            RECT rc{};
            GetClientRect(hWnd, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, WindowsTheme::GetDarkBackgroundBrush());
            return 1;
        }
        break;

    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORBTN:
        if (WindowsTheme::IsUsingDarkMode()) {
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, WindowsTheme::GetTextColor());
            SetBkColor(hdc, WindowsTheme::GetDarkBackgroundColor());
            return reinterpret_cast<INT_PTR>(WindowsTheme::GetDarkBackgroundBrush());
        }
        break;

    case WM_COMMAND: {
        if (!state) break;
        int id = LOWORD(wParam), code = HIWORD(wParam);

        if (id == IDC_APD_COMBO_RUN && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageW(state->hComboRun, CB_GETCURSEL, 0, 0);
            if (sel > 0) {
                int len = (int)SendMessageW(state->hComboRun, CB_GETLBTEXTLEN, sel, 0);
                if (len > 0) {
                    std::wstring buf(len + 1, L'\0');
                    SendMessageW(state->hComboRun, CB_GETLBTEXT, sel, (LPARAM)buf.data());
                    buf.resize(len);
                    SetWindowTextW(state->hEditApp, buf.c_str());
                }
            }
        } else if (id == IDC_APD_BTN_ADD) {
            WCHAR buf[MAX_PATH] = {};
            GetWindowTextW(state->hEditApp, buf, MAX_PATH);
            std::wstring exe = NormalizeExe(buf);
            if (exe.empty()) break;

            std::wstring kbPath    = GetComboProfilePath(state->hComboKb,    *state->kbProfiles);
            std::wstring mousePath = GetComboProfilePath(state->hComboMouse, *state->mouseProfiles);
            if (kbPath.empty() && mousePath.empty()) break; // require at least one profile

            // Avoid duplicates for same process
            bool found = false;
            for (auto& r : state->rules) {
                if (_wcsicmp(r.processExe.c_str(), exe.c_str()) == 0) {
                    r.keyboardProfilePath = kbPath;
                    r.mouseProfilePath    = mousePath;
                    found = true; break;
                }
            }
            if (!found) state->rules.push_back({ exe, kbPath, mousePath });
            RefreshRuleList(state);
            SetWindowTextW(state->hEditApp, L"");
            SendMessageW(state->hComboRun,   CB_SETCURSEL, 0, 0);
            SendMessageW(state->hComboKb,    CB_SETCURSEL, 0, 0);
            SendMessageW(state->hComboMouse, CB_SETCURSEL, 0, 0);
        } else if (id == IDC_APD_BTN_REMOVE) {
            int sel = (int)SendMessageW(state->hList, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && (size_t)sel < state->rules.size()) {
                state->rules.erase(state->rules.begin() + sel);
                RefreshRuleList(state);
            }
        } else if (id == IDC_APD_BTN_OK) {
            state->accepted = true;
            DestroyWindow(hWnd);
        } else if (id == IDC_APD_BTN_CANCEL) {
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
        if (state && state->hFont) { DeleteObject(state->hFont); state->hFont = NULL; }
        return 0;
    }

    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

} // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
bool ShowAppProfileDialog(HWND hParent,
                          std::vector<AppProfileRule>& inOutRules,
                          const std::vector<SoundProfileInfo>& kbProfiles,
                          const std::vector<SoundProfileInfo>& mouseProfiles)
{
    static const wchar_t* kClass = L"MonkeySoundsAppProfileDialog";
    static bool registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize        = sizeof(wc);
        wc.lpfnWndProc   = ApdWndProc;
        wc.hInstance     = hInst;
        wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    ApdState state;
    state.rules        = inOutRules;
    state.kbProfiles   = &kbProfiles;
    state.mouseProfiles = &mouseProfiles;

    UINT dpi  = DpiUtil::GetWindowDpi(hParent);
    DWORD style   = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | (Lang::IsRTL() ? WS_EX_LAYOUTRTL : 0);
    // Client area: 490 x 350 logical pixels
    RECT rc{ 0, 0, DpiUtil::Scale(490, dpi), DpiUtil::Scale(350, dpi) };
    AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;

    RECT rp{};
    GetWindowRect(hParent, &rp);
    int x = rp.left + ((rp.right - rp.left) - w) / 2;
    int y = rp.top  + ((rp.bottom - rp.top) - h) / 2;

    EnableWindow(hParent, FALSE);
    HWND hDlg = CreateWindowExW(exStyle, kClass, TR("appProfile.title"),
        style, x, y, w, h, hParent, NULL, hInst, &state);

    if (!hDlg) { EnableWindow(hParent, TRUE); return false; }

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
        inOutRules = std::move(state.rules);
        return true;
    }
    return false;
}

