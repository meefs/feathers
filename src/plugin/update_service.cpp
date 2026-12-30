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
#include "plugin/editor_prefs.h"
#include "plugin/update_check.h"
#include "plugin/update_fetch.h"

#include <cstdlib>
#include <memory>

#ifndef FEATHERS_VERSION
#define FEATHERS_VERSION "dev"
#endif

namespace feathers::update {

namespace {

std::mutex gMutex;
std::unique_ptr<Checker> gChecker;
int gEditors = 0;
Fetcher gTestFetcher;

bool environmentOff() {
	const char* v = std::getenv("FEATHERS_NO_UPDATE_CHECK");
	return v != nullptr && v[0] != '\0' && !(v[0] == '0' && v[1] == '\0');
}

} // namespace

void editorOpened(bool settingOn) {
	std::lock_guard<std::mutex> lock(gMutex);
	++gEditors;
	if (!gChecker) {
		Options options;
		options.statePath = stateFileBeside(EditorPrefs::path());
		options.running = FEATHERS_VERSION;
		options.environmentOff = environmentOff();
		// The fetcher is handed over whatever the setting says: it is only ever CALLED by maybeStart(true), so with the setting off it is never invoked.
		if (gTestFetcher) {
			options.fetcher = gTestFetcher;
		}
		else if (!options.environmentOff && systemFetchAvailable()) {
			options.fetcher = makeSystemFetcher();
		}
		gChecker = std::make_unique<Checker>(std::move(options));
	}
	if (settingOn) {
		gChecker->maybeStart(true);
	}
}

void setFetcherForTest(Fetcher fetcher) {
	std::lock_guard<std::mutex> lock(gMutex);
	gTestFetcher = std::move(fetcher);
}

void settingChanged(bool on) {
	std::lock_guard<std::mutex> lock(gMutex);
	if (gChecker && on) {
		gChecker->maybeStart(true);
	}
}

void editorClosed() {
	std::unique_ptr<Checker> doomed;
	{
		std::lock_guard<std::mutex> lock(gMutex);
		if (gEditors > 0 && --gEditors == 0) {
			doomed = std::move(gChecker);
		}
	}
	// Destroyed outside the lock: cancels a fetch in flight and joins, so the last editor's close never waits on the network.
}

std::optional<std::string> currentNotice() {
	std::lock_guard<std::mutex> lock(gMutex);
	return gChecker ? gChecker->notice() : std::nullopt;
}

void skipCurrent() {
	std::lock_guard<std::mutex> lock(gMutex);
	if (gChecker) {
		gChecker->skip();
	}
}

uint64_t currentChanges() {
	std::lock_guard<std::mutex> lock(gMutex);
	return gChecker ? gChecker->changeCount() : 0;
}

bool canCheck() {
	return systemFetchAvailable();
}

bool checkUnavailable() {
	std::lock_guard<std::mutex> lock(gMutex);
	return gChecker && gChecker->unavailable();
}

std::string settingTooltipText(bool canCheckHere, bool unavailable) {
	std::string text = "Once a day, while an editor is open: one HTTPS request to labs.owletrecords.com/feathers/version.json to see whether a newer Feathers exists. "
	                   "No query, cookies or identifiers; the site sees the address it came from, as for any page. Nothing is downloaded or run. Off: no request is ever made.";
	if (!canCheckHere) {
		text += " This build cannot check for updates on this system.";
	}
	else if (unavailable) {
		text += " The check could not run: libcurl was not found on this system.";
	}
	return text;
}

std::string settingTooltip() {
	return settingTooltipText(canCheck(), checkUnavailable()); // checkUnavailable() takes the service lock itself
}

} // namespace feathers::update