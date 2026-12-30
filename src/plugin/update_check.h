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

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

// **THE UPDATE CHECK: ONE SMALL QUESTION, ASKED AT MOST ONCE A DAY PER MACHINE, ANSWERED BY A DIGITS-AND-DOTS VERSION.** "Is there a newer Feathers than
// this one?" The answer is a file on our own site (kVersionUrl). Nothing is downloaded, nothing is run, no link is taken from the file: what the editor
// shows and opens are literals compiled in below.
//
// THIS FILE IS THE PART THAT IS THE SAME ON EVERY PLATFORM AND THE ONLY PART THE TESTS NEED A NETWORK-FREE WORLD FOR. How the bytes are fetched is a
// `Fetcher` handed in: Linux runs a child process (the plugin scan helper, so libcurl is never loaded into a DAW), macOS NSURLSession, Windows WinHTTP
// (update_fetch_*.cpp). The tests hand in a counting fake, and no test ever reaches the real site.
//
// WHAT THE REQUEST CONTAINS: one HTTPS GET of kVersionUrl. No query string, no cookies, no identifier of the machine, the install or the version
// (the User-Agent is a fixed word). The server sees what any server sees: the address the request came from. That sentence is the setting's tooltip.
//
// OFF MEANS NO CALL AT ALL: with the setting off, or FEATHERS_NO_UPDATE_CHECK=1 in the environment, no thread is started and the fetcher is never invoked.

namespace feathers::update {

inline constexpr const char* kVersionUrl = "https://labs.owletrecords.com/feathers/version.json";
inline constexpr const char* kInstallShUrl = "https://raw.githubusercontent.com/owlet-labs/feathers/main/scripts/install.sh";
inline constexpr const char* kInstallPs1Url = "https://raw.githubusercontent.com/owlet-labs/feathers/main/scripts/install.ps1";
/// What the version file may weigh: a larger answer is refused unread.
inline constexpr size_t kMaxBody = 1024;
inline constexpr int64_t kIntervalSeconds = 24 * 60 * 60;

struct Version {
	unsigned major = 0, minor = 0, patch = 0;
	bool operator==(const Version&) const = default;
};

/// "1.2.3": three groups of one to five digits and two dots, nothing else (no sign, no space, no suffix, no leading text).
std::optional<Version> parseVersion(std::string_view text);
std::string toString(Version v);
/// Strictly newer.
bool isNewer(Version candidate, Version running);
/// The version file's text -> its "version" value, or nothing. Refused: more than kMaxBody bytes, a NUL, no "version" key, a value that is not parseVersion's grammar. The rest of the file (a "url", anything) is IGNORED, never read.
std::optional<Version> versionFromFile(std::string_view body);

enum class Platform { Posix, Windows };
/// The one-line installer for a platform, and the address of the script it runs (the SAME literal sits inside the command, so the two cannot differ).
std::string installCommand(Platform p);
std::string installSource(Platform p);
constexpr Platform thisPlatform() {
#if defined(_WIN32)
	return Platform::Windows;
#else
	return Platform::Posix;
#endif
}

/// Asked of a fetch in flight; a fetcher registers what stops its request, and shutdown calls it. Thread-safe.
class Cancel {
public:
	bool requested() const noexcept { return requested_.load(); }
	const std::atomic<bool>& flag() const noexcept { return requested_; }
	void request();
	void onCancel(std::function<void()> abort);
	/// For the next fetch, once the last has ended.
	void reset();
private:
	std::atomic<bool> requested_ { false };
	std::mutex mutex_;
	std::function<void()> abort_;
};

struct FetchResult {
	bool ok = false;
	std::string version; ///< the version as the fetcher read it (still checked here, by parseVersion)
	bool unavailable = false; ///< this system cannot ask at all (Linux: no libcurl), as against a request that failed
};
using Fetcher = std::function<FetchResult(Cancel&)>;

/// What is kept between runs, beside editor.conf: update.conf.
struct State {
	int64_t lastAttempt = 0;  ///< epoch seconds of the last time a check was STARTED (a failure waits a day too)
	std::string latest;       ///< the newest version the site named, if any
	std::string skipped;      ///< the version the musician asked not to hear about again
};
State loadState(const std::filesystem::path& file);
bool saveState(const std::filesystem::path& file, const State& state);
std::filesystem::path stateFileBeside(const std::filesystem::path& editorConf);

struct Options {
	std::filesystem::path statePath;      ///< empty: nothing can be remembered, so nothing is asked
	std::string running;                  ///< this build's version; one that is not digits.digits.digits ("dev") never asks
	Fetcher fetcher;
	std::function<int64_t()> now;         ///< epoch seconds; the system clock when empty
	bool environmentOff = false;          ///< FEATHERS_NO_UPDATE_CHECK=1
};

/// The checker: holds the state, starts at most one worker. MESSAGE THREAD for every call but the worker's own.
class Checker {
public:
	explicit Checker(Options options);
	~Checker(); ///< cancels a fetch in flight and joins: returns promptly whatever the network is doing

	/// Start a check if the setting is on, the day is up and nothing is running. Returns whether a fetch was started.
	bool maybeStart(bool settingOn);
	/// The version to tell the musician about (newer than this build, not skipped), or nothing.
	std::optional<std::string> notice() const;
	/// "Skip this version": remembered, in every instance.
	void skip();
	/// Bumps when a check finished with an answer, so an editor knows to look again.
	uint64_t changeCount() const noexcept { return changes_.load(); }
	/// A fetch said this system cannot ask at all (Linux without libcurl). Set by the worker, read by the settings text.
	bool unavailable() const noexcept { return unavailable_.load(); }
	/// The number of fetches started over this object's life (tests).
	int started() const noexcept { return started_.load(); }
	/// Wait for a running fetch to end (tests).
	void waitIdle();

private:
	void run();
	void stop();

	Options options_;
	mutable std::mutex mutex_;
	State state_;
	std::thread worker_;
	Cancel cancel_;
	std::atomic<bool> busy_ { false };
	std::atomic<uint64_t> changes_ { 0 };
	std::atomic<int> started_ { 0 };
	std::atomic<bool> unavailable_ { false };
};

/// THE PROCESS'S ONE CHECKER, counted by open editors: the first editor to open makes it (and may start the day's check), the last to close takes it down
/// (joined, prompt). Message thread. Not called from init, activate or a scan: only an editor that is actually open asks.
void editorOpened(bool settingOn);
void editorClosed();
/// The setting was switched on while an editor is open: ask now if the day is up.
void settingChanged(bool on);
std::optional<std::string> currentNotice();
void skipCurrent();
uint64_t currentChanges();

/// A TEST SEAM: the fetcher the process's checker is given instead of the platform's, set BEFORE the first editor opens and cleared with an empty Fetcher. It is how a case runs the real editor road without a network.
void setFetcherForTest(Fetcher fetcher);

/// The setting's key in editor.conf, and its default.
inline constexpr const char* kSettingKey = "update_check";
inline constexpr bool kSettingDefault = true;
/// The text of the setting's tooltip: exactly what is sent. A Linux build without the helper says it cannot check.
std::string settingTooltip();
/// The same text from its two facts (tests): this build can ask at all, and a check found the system unable to.
std::string settingTooltipText(bool canCheckHere, bool unavailable);
/// Whether this build can ask at all (Linux without the embedded helper cannot).
bool canCheck();
/// A check ran and found this system unable to ask (Linux without libcurl); the setting's text then says so.
bool checkUnavailable();

} // namespace feathers::update
