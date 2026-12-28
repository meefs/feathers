/*
 * Copyright © 2026 Owlet Records
 *
 * This file is part of Feathers.
 *
 * Feathers is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * --- Additional terms under GNU GPL version 3 section 7 ---
 * This file requires preservation of the above copyright notice and author attribution
 * in all copies or substantial portions of this file.
 */
#pragma once

// **THE UPDATE CHECK'S FETCH, RUN IN THE SCAN HELPER'S PROCESS (Linux)**, so libcurl is never loaded into a DAW. `feathers-plugin-scan --fetch <url>`: GET the url over
// HTTPS and print the version it names, one line, on the answer descriptor. libcurl is opened with dlopen at run time, so the helper, and with it the plugin,
// gains no NEEDED entry (the runtime-deps test says so); a machine without libcurl answers exit 5 and the check does not happen.
//
// THE REQUEST: HTTPS only (http to the literal 127.0.0.1 exists only in the helper the tests build, FEATHERS_FETCH_ALLOW_LOOPBACK; the shipped one refuses it), no redirect followed, certificate and host always verified, no cookies,
// a fixed User-Agent, 5 s in all, at most kMaxBody + 1 bytes read.
// Exit 0: the version was printed. 5: no libcurl. 6: the request failed. 7: the answer was not a version.

namespace feathers::hosting {

inline constexpr int kFetchNoCurl = 5;
inline constexpr int kFetchFailed = 6;
inline constexpr int kFetchBadAnswer = 7;

/// Runs in the helper; `answerFd` is where the version line goes. Returns the exit status.
int fetchVersionMain(const char* url, int answerFd);

} // namespace feathers::hosting
