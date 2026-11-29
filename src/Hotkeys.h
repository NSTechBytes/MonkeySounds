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
