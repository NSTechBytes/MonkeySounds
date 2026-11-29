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
#include <unordered_map>

struct KeySoundBinding {
    std::string keyName;        // e.g. "space", "enter", "backspace", "shift", "left", etc.
    std::wstring pressPath;     // absolute path to source audio file
    std::wstring releasePath;   // optional absolute path to source audio file
};

struct WizardProfileData {
    std::string deviceType = "keyboard"; // "keyboard" or "mouse"
    std::string name;
    std::string author;
    std::string description;

    // Default sounds (can have multiple press files for round-robin variation)
    std::vector<std::wstring> defaultPressFiles;
    std::vector<std::wstring> defaultReleaseFiles;

    // Specific key / button bindings
    std::vector<KeySoundBinding> specificBindings;

    // Options on save
    bool activateImmediately = true;
    bool exportZip = false;
    std::wstring exportZipPath;
};

class ProfileWizard {
public:
    // Launch the modal Profile Wizard. Returns true if profile was created successfully.
    // outCreatedProfilePath receives the path to the newly generated profile.json.
    static bool Show(HWND hParentWnd, bool isKeyboard, std::wstring& outCreatedProfilePath);
};
