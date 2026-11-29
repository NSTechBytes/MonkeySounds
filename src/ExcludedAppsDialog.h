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
#include <vector>

/// Returns true if the current foreground window should trigger auto-mute
/// (either due to fullscreen mode or matching the excluded apps list).
bool ShouldAutoMuteForeground();

/// Opens a modal dialog to manage the list of excluded process names (e.g. discord.exe).
/// Returns true if the user clicked OK and modified the list.
bool ShowExcludedAppsDialog(HWND hParent, std::vector<std::wstring>& inOutExcludedApps);
