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
#if defined(__linux__)

#include "plugin/update_fetch.h"

#include "hosting/fetch_child.h"
#include "hosting/process_run.h"
#include "hosting/process_scanner.h"

namespace feathers::update {

bool systemFetchAvailable() {
	size_t size = 0;
	return hosting::embeddedScanHelper(&size) != nullptr && size > 0;
}

FetchResult fetchResultFromRun(const hosting::ProcessResult& run) {
	if (run.started && !run.cancelled && !run.timedOut && !run.tooMuchOutput && !run.signalled && !run.statusUnknown && run.exitCode == hosting::kFetchNoCurl) {
		FetchResult none;
		none.unavailable = true; // the helper found no libcurl: say so, instead of failing without a word
		return none;
	}
	if (!run.started || run.cancelled || run.timedOut || run.tooMuchOutput || run.signalled || (!run.statusUnknown && run.exitCode != 0)) {
		return {};
	}
	std::string line = run.out;
	while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
		line.pop_back();
	}
	return { true, line };
}

Fetcher makeSystemFetcher() {
	return [](Cancel& cancel) -> FetchResult {
		size_t size = 0;
		const unsigned char* image = hosting::embeddedScanHelper(&size);
		if (image == nullptr || size == 0) {
			return {};
		}
		hosting::ProcessSpec spec;
		spec.image = image;
		spec.imageSize = size;
		spec.args = { "--fetch", kVersionUrl };
		spec.timeout = std::chrono::milliseconds(8000); // the child ends itself at 5 s; this is the backstop
		spec.maxOutput = 64;
		spec.cancel = &cancel.flag();
		return fetchResultFromRun(hosting::runProcess(spec));
	};
}

} // namespace feathers::update

#endif