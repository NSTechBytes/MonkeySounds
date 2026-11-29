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

namespace ZipUtils {

    // Extract a .zip file into destDir (creates destDir if needed).
    // Returns true on success.
    bool ExtractZip(const std::wstring& zipPath, const std::wstring& destDir);

    // Pack all files in srcDir (flat — no subdirs) into a .zip at zipPath.
    // Returns true on success.
    bool CreateZipFromDir(const std::wstring& srcDir, const std::wstring& zipPath);

} // namespace ZipUtils
