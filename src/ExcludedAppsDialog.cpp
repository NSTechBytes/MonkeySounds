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
#include "ExcludedAppsDialog.h"
#include "AppSettings.h"
#include "WindowsTheme.h"
#include "DpiUtil.h"
#include "Lang.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <set>
#include <filesystem>
// WASAPI mic detection
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#pragma comment(lib, "ole32.lib")

#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED 14
#endif

namespace fs = std::filesystem;

namespace {

constexpr int IDC_EXCL_LBL_DESC   = 2001;
constexpr int IDC_EXCL_LIST       = 2002;
constexpr int IDC_EXCL_LBL_ADD    = 2003;
constexpr int IDC_EXCL_EDIT       = 2004;
constexpr int IDC_EXCL_COMBO_RUN  = 2005;
constexpr int IDC_EXCL_BTN_ADD    = 2006;
constexpr int IDC_EXCL_BTN_REMOVE = 2007;
constexpr int IDC_EXCL_BTN_OK     = 2008;
constexpr int IDC_EXCL_BTN_CANCEL = 2009;

std::wstring GetProcessExeNameForHwnd(HWND hwnd) {
    if (!hwnd) return {};
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == GetCurrentProcessId()) return {};

    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return {};

    WCHAR path[MAX_PATH] = {};
    DWORD len = MAX_PATH;
    std::wstring exeName;
    if (QueryFullProcessImageNameW(hProc, 0, path, &len) && len > 0) {
        exeName = fs::path(path).filename().wstring();
    }
    CloseHandle(hProc);
    return exeName;
}

bool IsShellDesktopWindow(HWND hwnd) {
    WCHAR cls[64] = {};
    if (!GetClassNameW(hwnd, cls, 64)) return false;
    return (_wcsicmp(cls, L"Progman") == 0 ||
            _wcsicmp(cls, L"WorkerW") == 0 ||
            _wcsicmp(cls, L"Shell_TrayWnd") == 0 ||
            _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0);
}

bool IsWindowFullscreen(HWND hwnd) {
    if (!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return false;
    if (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) return false;
    if (IsShellDesktopWindow(hwnd)) return false;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) return false;

    RECT rcWin{};
    if (!GetWindowRect(hwnd, &rcWin)) return false;

    HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (!hMon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return false;

    return rcWin.left   <= mi.rcMonitor.left &&
           rcWin.top    <= mi.rcMonitor.top &&
           rcWin.right  >= mi.rcMonitor.right &&
           rcWin.bottom >= mi.rcMonitor.bottom;
}

std::wstring NormalizeExeName(std::wstring name) {
    size_t first = name.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return {};
    size_t last = name.find_last_not_of(L" \t\r\n");
    name = name.substr(first, last - first + 1);
    if (name.empty()) return {};

    // Extract filename if user pasted a full path
    size_t slash = name.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        name = name.substr(slash + 1);
    }
    if (name.find(L'.') == std::wstring::npos) {
        name += L".exe";
    }
    return name;
}

struct RunningAppsCollector {
    std::set<std::wstring> seenLower;
    std::vector<std::wstring> names;
};

BOOL CALLBACK EnumRunningAppsProc(HWND hwnd, LPARAM lParam) {
    if (!IsWindowVisible(hwnd) || IsShellDesktopWindow(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != NULL) return TRUE;
    if (GetWindowTextLengthW(hwnd) == 0) return TRUE;

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return TRUE;
    }

    std::wstring exe = GetProcessExeNameForHwnd(hwnd);
    if (exe.empty()) return TRUE;

    std::wstring lower = exe;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    auto* collector = reinterpret_cast<RunningAppsCollector*>(lParam);
    if (collector->seenLower.insert(lower).second) {
        collector->names.push_back(std::move(exe));
    }
    return TRUE;
}

struct ExcludedDialogState {
    HWND hWnd = NULL;
    HWND hDescLbl = NULL;
    HWND hList = NULL;
    HWND hAddLbl = NULL;
    HWND hEdit = NULL;
    HWND hComboRun = NULL;
    HWND hBtnAdd = NULL;
    HWND hBtnRemove = NULL;
    HWND hBtnOk = NULL;
    HWND hBtnCancel = NULL;
    HFONT hFont = NULL;
    std::vector<std::wstring> apps;
    bool accepted = false;
};

void RefreshExcludedListBox(ExcludedDialogState* state) {
    SendMessageW(state->hList, LB_RESETCONTENT, 0, 0);
    for (const auto& app : state->apps) {
        SendMessageW(state->hList, LB_ADDSTRING, 0, (LPARAM)app.c_str());
    }
}

void AddAppToExcludedList(ExcludedDialogState* state, const std::wstring& rawName) {
    std::wstring norm = NormalizeExeName(rawName);
    if (norm.empty()) return;

    for (const auto& existing : state->apps) {
        if (_wcsicmp(existing.c_str(), norm.c_str()) == 0) {
            return;
        }
    }
    state->apps.push_back(norm);
    RefreshExcludedListBox(state);
}

LRESULT CALLBACK ExcludedAppsWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<ExcludedDialogState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));

    switch (message) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        state = reinterpret_cast<ExcludedDialogState*>(cs->lpCreateParams);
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

        state->hDescLbl = CreateWindowExW(0, L"STATIC", TR("excluded.desc"),
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            pad, pad, W - 2 * pad, S(32), hWnd, (HMENU)(INT_PTR)IDC_EXCL_LBL_DESC, hInst, NULL);

        int listY = pad + S(36);
        int listW = W - 2 * pad - S(94);
        int listH = S(140);
        state->hList = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP,
            pad, listY, listW, listH, hWnd, (HMENU)(INT_PTR)IDC_EXCL_LIST, hInst, NULL);

        state->hBtnRemove = CreateWindowExW(0, L"BUTTON", TR("wizard.btn.remove"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            pad + listW + S(8), listY, S(86), S(26), hWnd, (HMENU)(INT_PTR)IDC_EXCL_BTN_REMOVE, hInst, NULL);

        int addLblY = listY + listH + S(10);
        state->hAddLbl = CreateWindowExW(0, L"STATIC", TR("excluded.addLabel"),
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            pad, addLblY, W - 2 * pad, S(18), hWnd, (HMENU)(INT_PTR)IDC_EXCL_LBL_ADD, hInst, NULL);

        int editY = addLblY + S(20);
        state->hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
            pad, editY, listW, S(24), hWnd, (HMENU)(INT_PTR)IDC_EXCL_EDIT, hInst, NULL);

        state->hBtnAdd = CreateWindowExW(0, L"BUTTON", TR("wizard.btn.add"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            pad + listW + S(8), editY - S(1), S(86), S(26), hWnd, (HMENU)(INT_PTR)IDC_EXCL_BTN_ADD, hInst, NULL);

        int comboY = editY + S(30);
        state->hComboRun = CreateWindowExW(0, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
            pad, comboY, listW, S(180), hWnd, (HMENU)(INT_PTR)IDC_EXCL_COMBO_RUN, hInst, NULL);

        int btnY = H - pad - S(28);
        int btnW = S(86);
        state->hBtnCancel = CreateWindowExW(0, L"BUTTON", TR("wizard.btn.cancel"),
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
            W - pad - btnW, btnY, btnW, S(28), hWnd, (HMENU)(INT_PTR)IDC_EXCL_BTN_CANCEL, hInst, NULL);

        state->hBtnOk = CreateWindowExW(0, L"BUTTON", TR("common.ok"),
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
            W - pad - 2 * btnW - S(8), btnY, btnW, S(28), hWnd, (HMENU)(INT_PTR)IDC_EXCL_BTN_OK, hInst, NULL);

        HWND ctrls[] = {
            state->hDescLbl, state->hList, state->hAddLbl, state->hEdit,
            state->hComboRun, state->hBtnAdd, state->hBtnRemove, state->hBtnOk, state->hBtnCancel
        };
        for (HWND c : ctrls) {
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(state->hFont), TRUE);
        }

        // Populate running apps combo
        SendMessageW(state->hComboRun, CB_ADDSTRING, 0, (LPARAM)TR("excluded.pickRunning"));
        RunningAppsCollector collector;
        EnumWindows(EnumRunningAppsProc, reinterpret_cast<LPARAM>(&collector));
        std::sort(collector.names.begin(), collector.names.end(),
            [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
        for (const auto& name : collector.names) {
            SendMessageW(state->hComboRun, CB_ADDSTRING, 0, (LPARAM)name.c_str());
        }
        SendMessageW(state->hComboRun, CB_SETCURSEL, 0, 0);

        RefreshExcludedListBox(state);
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
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT:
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
        int code = HIWORD(wParam);

        if (id == IDC_EXCL_COMBO_RUN && code == CBN_SELCHANGE) {
            int sel = static_cast<int>(SendMessageW(state->hComboRun, CB_GETCURSEL, 0, 0));
            if (sel > 0) {
                int len = static_cast<int>(SendMessageW(state->hComboRun, CB_GETLBTEXTLEN, sel, 0));
                if (len > 0) {
                    std::wstring buf(len + 1, L'\0');
                    SendMessageW(state->hComboRun, CB_GETLBTEXT, sel, reinterpret_cast<LPARAM>(buf.data()));
                    buf.resize(len);
                    SetWindowTextW(state->hEdit, buf.c_str());
                }
            }
        } else if (id == IDC_EXCL_BTN_ADD) {
            WCHAR buf[MAX_PATH] = {};
            GetWindowTextW(state->hEdit, buf, MAX_PATH);
            AddAppToExcludedList(state, buf);
            SetWindowTextW(state->hEdit, L"");
            SendMessageW(state->hComboRun, CB_SETCURSEL, 0, 0);
        } else if (id == IDC_EXCL_BTN_REMOVE) {
            int sel = static_cast<int>(SendMessageW(state->hList, LB_GETCURSEL, 0, 0));
            if (sel >= 0 && static_cast<size_t>(sel) < state->apps.size()) {
                state->apps.erase(state->apps.begin() + sel);
                RefreshExcludedListBox(state);
            }
        } else if (id == IDC_EXCL_BTN_OK) {
            state->accepted = true;
            DestroyWindow(hWnd);
        } else if (id == IDC_EXCL_BTN_CANCEL) {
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

bool ShouldAutoMuteForeground() {
    const auto& cfg = AppSettings::GetInstance().GetConfig();

    // --- Mic-active mute (WASAPI) ---
    // Check early: enumerate capture-device sessions and look for a non-zero peak.
    if (cfg.muteOnMicActive) {
        IMMDeviceEnumerator* pEnum = nullptr;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&pEnum))) {
            IMMDevice* pDev = nullptr;
            if (SUCCEEDED(pEnum->GetDefaultAudioEndpoint(eCapture, eCommunications, &pDev))) {
                IAudioSessionManager2* pMgr = nullptr;
                if (SUCCEEDED(pDev->Activate(__uuidof(IAudioSessionManager2),
                        CLSCTX_ALL, nullptr, (void**)&pMgr))) {
                    IAudioSessionEnumerator* pSessEnum = nullptr;
                    if (SUCCEEDED(pMgr->GetSessionEnumerator(&pSessEnum))) {
                        int count = 0;
                        pSessEnum->GetCount(&count);
                        for (int i = 0; i < count; ++i) {
                            IAudioSessionControl* pCtrl = nullptr;
                            if (FAILED(pSessEnum->GetSession(i, &pCtrl))) continue;
                            IAudioMeterInformation* pMeter = nullptr;
                            if (SUCCEEDED(pCtrl->QueryInterface(__uuidof(IAudioMeterInformation),
                                    (void**)&pMeter))) {
                                float peak = 0.f;
                                if (SUCCEEDED(pMeter->GetPeakValue(&peak)) && peak > 0.001f) {
                                    pMeter->Release();
                                    pCtrl->Release();
                                    pSessEnum->Release();
                                    pMgr->Release();
                                    pDev->Release();
                                    pEnum->Release();
                                    return true;
                                }
                                pMeter->Release();
                            }
                            pCtrl->Release();
                        }
                        pSessEnum->Release();
                    }
                    pMgr->Release();
                }
                pDev->Release();
            }
            pEnum->Release();
        }
    }

    // --- Fullscreen / excluded-apps mute ---
    if (!cfg.muteOnFullscreen && (!cfg.muteOnExcludedApps || cfg.excludedApps.empty())) {
        return false;
    }

    HWND fg = GetForegroundWindow();
    if (!fg) return false;

    if (cfg.muteOnFullscreen && IsWindowFullscreen(fg)) {
        return true;
    }

    if (cfg.muteOnExcludedApps && !cfg.excludedApps.empty()) {
        std::wstring exe = GetProcessExeNameForHwnd(fg);
        if (!exe.empty()) {
            for (const auto& excluded : cfg.excludedApps) {
                if (_wcsicmp(exe.c_str(), excluded.c_str()) == 0) {
                    return true;
                }
            }
        }
    }

    return false;
}

bool ShowExcludedAppsDialog(HWND hParent, std::vector<std::wstring>& inOutExcludedApps) {
    static const wchar_t* kClassName = L"MonkeySoundsExcludedAppsDialog";
    static bool registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ExcludedAppsWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    ExcludedDialogState state;
    state.apps = inOutExcludedApps;

    UINT dpi = DpiUtil::GetWindowDpi(hParent);
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD exStyle = WS_EX_DLGMODALFRAME | (Lang::IsRTL() ? WS_EX_LAYOUTRTL : 0);
    RECT rcDesired{ 0, 0, DpiUtil::Scale(410, dpi), DpiUtil::Scale(330, dpi) };
    AdjustWindowRectEx(&rcDesired, style, FALSE, exStyle);
    int w = rcDesired.right - rcDesired.left;
    int h = rcDesired.bottom - rcDesired.top;

    RECT rcParent{};
    GetWindowRect(hParent, &rcParent);
    int x = rcParent.left + ((rcParent.right - rcParent.left) - w) / 2;
    int y = rcParent.top + ((rcParent.bottom - rcParent.top) - h) / 2;

    EnableWindow(hParent, FALSE);
    HWND hDlg = CreateWindowExW(
        exStyle, kClassName, TR("excluded.title"),
        style,
        x, y, w, h, hParent, NULL, hInst, &state
    );

    if (!hDlg) {
        EnableWindow(hParent, TRUE);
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
        inOutExcludedApps = std::move(state.apps);
        return true;
    }
    return false;
}
