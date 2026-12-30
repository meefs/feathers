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

#include "plugin/update_check.h"

// THE PLATFORM'S WAY TO ASK THE SITE FOR THE VERSION FILE (one GET of update::kVersionUrl): update_fetch_linux.cpp (a child process, the scan helper's road),
// update_fetch_mac.mm (NSURLSession), update_fetch_win.cpp (WinHTTP). Each: HTTPS only, certificate checked, no redirect followed, no cookies, a fixed User-Agent,
// 5 s in all, at most update::kMaxBody bytes, and a `Cancel` that stops the request promptly.

namespace feathers::update {

/// The fetcher of this platform. It never throws; a failure is {ok=false}.
Fetcher makeSystemFetcher();
#if defined(__linux__)
} // namespace feathers::update
namespace feathers::hosting {
struct ProcessResult;
}
namespace feathers::update {
/// How the helper's end reads as a fetch result (Linux): its version line, a plain failure, or "this system has no libcurl" (exit 5). Exposed for the tests.
FetchResult fetchResultFromRun(const hosting::ProcessResult& run);
#endif
/// Whether this build can fetch at all (a Linux build without the embedded helper cannot).
bool systemFetchAvailable();

} // namespace feathers::update