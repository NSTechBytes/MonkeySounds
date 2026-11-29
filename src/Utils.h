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
#include <string>
#include <filesystem>
#include <windows.h>

namespace Utils {
    // String encoding helpers
    std::string WideToUtf8(const std::wstring& wstr);
    std::wstring Utf8ToWide(const std::string& str);

    // Performance & time helpers
    ULONGLONG FileTimeToULL(const FILETIME& ft);

    // Path resolution helpers
    std::wstring GetExeDirectory();
    bool IsPortableMode();
    std::wstring GetAppDataDirectory();
    std::wstring GetSettingsFilePath();
    std::wstring GetSoundsDirectory();
    std::wstring GetAssetPath(const std::wstring& filename);

    // Version helpers
    std::wstring GetAppVersion();
}
