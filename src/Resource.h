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

#define IDS_APP_TITLE               103
#define IDR_MAINFRAME               128
#define IDI_APP_ICON                107
#define IDI_SMALL                   108
#define IDC_MONKEYSOUNDS            109
#define IDR_TRAY_MENU               110
#define IDR_PNG_LOGO                150

// Tray menu commands
#define IDM_TRAY_SHOW               201
#define IDM_TRAY_MUTE_KB            202
#define IDM_TRAY_MUTE_MOUSE         203
#define IDM_TRAY_EXIT               204
#define IDM_TRAY_PROFILE_BASE       3000

// Control IDs
#define IDC_TAB_CONTROL             1001
#define IDC_STATUSBAR               1002
#define IDC_VU_METER                1003

// Sounds tab controls
#define IDC_GB_KEYBOARD             1101
#define IDC_CHK_KB_ENABLE           1102
#define IDC_LBL_KB_PRESET           1103
#define IDC_COMBO_KB_PRESET         1104
#define IDC_BTN_KB_CUSTOM           1105
#define IDC_LBL_KB_VOLUME           1106
#define IDC_SLIDER_KB_VOLUME        1107
#define IDC_BTN_KB_TEST             1108
#define IDC_BTN_KB_EXPORT           1109
#define IDC_BTN_KB_FAVORITE         1110
#define IDC_BTN_KB_INFO             1111
#define IDC_BTN_KB_NEW              1112

#define IDC_GB_MOUSE                1201
#define IDC_CHK_MOUSE_ENABLE        1202
#define IDC_LBL_MOUSE_PRESET        1203
#define IDC_COMBO_MOUSE_PRESET      1204
#define IDC_BTN_MOUSE_CUSTOM        1205
#define IDC_LBL_MOUSE_VOLUME        1206
#define IDC_SLIDER_MOUSE_VOLUME     1207
#define IDC_BTN_MOUSE_TEST          1208
#define IDC_BTN_MOUSE_EXPORT        1209
#define IDC_BTN_MOUSE_FAVORITE      1210
#define IDC_BTN_MOUSE_INFO          1211
#define IDC_BTN_MOUSE_NEW           1212

// Settings tab controls
#define IDC_GB_BEHAVIOR             1301
#define IDC_LBL_VERSION             1302
#define IDC_BTN_CHECK_UPDATES       1303
#define IDC_CHK_AUTOSTART           1304
#define IDC_CHK_STARTUP_NOTIF       1305
#define IDC_CHK_IGNORE_AUTOREPEAT   1306
#define IDC_LBL_THEME               1307
#define IDC_COMBO_THEME             1308
#define IDC_CHK_UPDATE_STARTUP      1309
#define IDC_CHK_UPDATE_BG           1318
#define IDC_LBL_LANG                1319
#define IDC_COMBO_LANG              1320
#define IDC_LBL_LANG_NOTE           1321
#define IDC_GB_APPEARANCE           1322
#define IDC_GB_UPDATES              1323
#define IDC_GB_AUDIO                1324
#define IDC_LBL_AUDIO_DEVICE        1325
#define IDC_COMBO_AUDIO_DEVICE      1326
#define IDC_CHK_MUTE_FULLSCREEN     1327
#define IDC_CHK_MUTE_EXCLUDED       1328
#define IDC_BTN_EXCLUDED_APPS       1329
#define IDC_BTN_GLOBAL_HOTKEYS      1330
#define IDC_CHK_MUTE_MIC            1331
#define IDC_CHK_AUTO_PROFILE        1332
#define IDC_BTN_APP_PROFILES        1333

// About tab controls
#define IDC_STATIC_ABOUT_LOGO       1310
#define IDC_STATIC_ABOUT_TITLE      1311
#define IDC_STATIC_ABOUT_DESC1      1312
#define IDC_STATIC_ABOUT_DESC2      1313
#define IDC_STATIC_ABOUT_COPY       1314
#define IDC_BTN_GITHUB              1315
#define IDC_BTN_DISCORD             1316
#define IDC_BTN_PATREON             1317

// Custom window messages
#define WM_TRAYICON                 (WM_USER + 1)
#define WM_VU_PULSE                 (WM_USER + 2)
#define WM_UPDATE_CHECK_RESULT      (WM_USER + 3)
