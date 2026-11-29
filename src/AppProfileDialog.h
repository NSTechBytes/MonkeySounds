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
