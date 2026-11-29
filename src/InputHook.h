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

class InputHook {
public:
    static InputHook& GetInstance();

    bool InstallHooks(HINSTANCE hInstance);
    void UninstallHooks();
    bool IsInstalled() const { return m_keyboardHook != NULL && m_mouseHook != NULL; }

    void SetIgnoreAutorepeat(bool ignore);
    bool GetIgnoreAutorepeat() const { return m_ignoreAutorepeat; }
    void ResetKeyState();

private:
    InputHook();
    ~InputHook();

    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);

    HHOOK m_keyboardHook = NULL;
    HHOOK m_mouseHook = NULL;

    bool m_ignoreAutorepeat = false;
    bool m_keyState[256] = {};
    DWORD m_lastKeyTime[256] = {};
};
