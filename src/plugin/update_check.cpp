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
#include "plugin/update_check.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <system_error>

namespace feathers::update {

namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// A file of key=value lines, the shape editor.conf has; a line that is not one is skipped.
std::string trim(std::string s) {
	while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
		s.pop_back();
	}
	size_t i = 0;
	while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) {
		++i;
	}
	return s.substr(i);
}

int64_t systemNow() {
	return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

} // namespace

std::optional<Version> parseVersion(std::string_view text) {
	unsigned parts[3] = { 0, 0, 0 };
	size_t at = 0;
	for (int part = 0; part < 3; ++part) {
		size_t digits = 0;
		unsigned value = 0;
		while (at < text.size() && isDigit(text[at])) {
			value = value * 10 + static_cast<unsigned>(text[at] - '0');
			++at;
			if (++digits > 5) {
				return std::nullopt;
			}
		}
		if (digits == 0) {
			return std::nullopt;
		}
		parts[part] = value;
		if (part < 2) {
			if (at >= text.size() || text[at] != '.') {
				return std::nullopt;
			}
			++at;
		}
	}
	if (at != text.size()) {
		return std::nullopt;
	}
	return Version { parts[0], parts[1], parts[2] };
}

std::string toString(Version v) {
	return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.patch);
}

bool isNewer(Version c, Version r) {
	if (c.major != r.major) {
		return c.major > r.major;
	}
	if (c.minor != r.minor) {
		return c.minor > r.minor;
	}
	return c.patch > r.patch;
}

std::optional<Version> versionFromFile(std::string_view body) {
	if (body.size() > kMaxBody || body.find('\0') != std::string_view::npos) {
		return std::nullopt;
	}
	constexpr std::string_view key = "\"version\"";
	const size_t at = body.find(key);
	if (at == std::string_view::npos) {
		return std::nullopt;
	}
	size_t i = at + key.size();
	const auto skipSpace = [&] {
		while (i < body.size() && (body[i] == ' ' || body[i] == '\t' || body[i] == '\r' || body[i] == '\n')) {
			++i;
		}
	};
	skipSpace();
	if (i >= body.size() || body[i] != ':') {
		return std::nullopt;
	}
	++i;
	skipSpace();
	if (i >= body.size() || body[i] != '"') {
		return std::nullopt;
	}
	++i;
	const size_t begin = i;
	while (i < body.size() && body[i] != '"') {
		++i;
	}
	if (i >= body.size()) {
		return std::nullopt;
	}
	return parseVersion(body.substr(begin, i - begin));
}

std::string installSource(Platform p) {
	return p == Platform::Windows ? kInstallPs1Url : kInstallShUrl;
}

std::string installCommand(Platform p) {
	return p == Platform::Windows ? std::string("irm ") + kInstallPs1Url + " | iex" : std::string("curl -fsSL ") + kInstallShUrl + " | bash";
}

void Cancel::request() {
	std::function<void()> abort;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		requested_.store(true);
		abort = abort_;
	}
	if (abort) {
		abort();
	}
}

void Cancel::reset() {
	std::lock_guard<std::mutex> lock(mutex_);
	requested_.store(false);
	abort_ = nullptr;
}

void Cancel::onCancel(std::function<void()> abort) {
	bool already = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		abort_ = abort;
		already = requested_.load();
	}
	if (already && abort) {
		abort();
	}
}

State loadState(const std::filesystem::path& file) {
	State state;
	if (file.empty()) {
		return state;
	}
	std::ifstream in(file);
	std::string line;
	while (in && std::getline(in, line) && line.size() < 256) {
		const size_t eq = line.find('=');
		if (eq == std::string::npos || line.empty() || line[0] == '#') {
			continue;
		}
		const std::string key = trim(line.substr(0, eq));
		const std::string value = trim(line.substr(eq + 1));
		if (key == "last_attempt") {
			char* end = nullptr;
			const long long n = std::strtoll(value.c_str(), &end, 10);
			if (end != value.c_str() && *end == '\0' && n > 0) {
				state.lastAttempt = n;
			}
		}
		else if (key == "latest" && parseVersion(value)) {
			state.latest = value;
		}
		else if (key == "skipped" && parseVersion(value)) {
			state.skipped = value;
		}
	}
	return state;
}

bool saveState(const std::filesystem::path& file, const State& state) {
	if (file.empty()) {
		return false;
	}
	std::error_code code;
	std::filesystem::create_directories(file.parent_path(), code);
	// A TEMPORARY BESIDE IT, NAMED FOR THE PROCESS, THEN A RENAME: two processes cannot write through each other's file, and a reader sees the old or the new.
	std::filesystem::path temporary = file;
	temporary += ".tmp" + std::to_string(static_cast<long long>(systemNow() % 1000000)) + "." + std::to_string(reinterpret_cast<uintptr_t>(&state) & 0xffff);
	{
		std::ofstream out(temporary, std::ios::trunc);
		if (!out) {
			return false;
		}
		out << "# Written by the update check; safe to delete.\n";
		out << "last_attempt=" << state.lastAttempt << "\n";
		if (!state.latest.empty()) {
			out << "latest=" << state.latest << "\n";
		}
		if (!state.skipped.empty()) {
			out << "skipped=" << state.skipped << "\n";
		}
		out.flush();
		if (!out) {
			std::filesystem::remove(temporary, code);
			return false;
		}
	}
	std::filesystem::rename(temporary, file, code);
	if (code) {
		std::filesystem::remove(temporary, code);
		return false;
	}
	return true;
}

std::filesystem::path stateFileBeside(const std::filesystem::path& editorConf) {
	return editorConf.empty() ? std::filesystem::path {} : editorConf.parent_path() / "update.conf";
}

Checker::Checker(Options options)
    : options_(std::move(options)) {
	if (!options_.now) {
		options_.now = systemNow;
	}
	state_ = loadState(options_.statePath);
}

Checker::~Checker() {
	stop();
}

void Checker::stop() {
	cancel_.request();
	if (worker_.joinable()) {
		worker_.join();
	}
}

bool Checker::maybeStart(bool settingOn) {
	if (!settingOn || options_.environmentOff || !options_.fetcher || options_.statePath.empty() || !parseVersion(options_.running)) {
		return false;
	}
	if (busy_.load()) {
		return false;
	}
	if (worker_.joinable()) {
		worker_.join(); // the last one is over (busy_ is down)
	}
	const int64_t now = options_.now();
	{
		std::lock_guard<std::mutex> lock(mutex_);
		// Re-read: another instance in another process may have asked since this one looked.
		const State disk = loadState(options_.statePath);
		state_.lastAttempt = disk.lastAttempt;
		state_.skipped = disk.skipped.empty() ? state_.skipped : disk.skipped;
		if (!disk.latest.empty()) {
			state_.latest = disk.latest;
		}
		// A DAY MUST HAVE PASSED; a clock that went backwards waits. No record yet (0) is due.
		if (state_.lastAttempt != 0 && now < state_.lastAttempt + kIntervalSeconds) {
			return false;
		}
		// THE ATTEMPT IS WRITTEN BEFORE THE FETCH: a failed or slow one waits a day too, and a machine that cannot write its state does not ask at all.
		state_.lastAttempt = now;
		if (!saveState(options_.statePath, state_)) {
			return false;
		}
	}
	cancel_.reset();
	busy_.store(true);
	started_.fetch_add(1);
	worker_ = std::thread([this] { run(); });
	return true;
}

void Checker::run() {
	FetchResult result;
	try {
		result = options_.fetcher(cancel_);
	}
	catch (...) {
		result = {};
	}
	if (result.unavailable) {
		unavailable_.store(true);
	}
	if (result.ok && !cancel_.requested()) {
		if (const auto parsed = parseVersion(result.version)) {
			std::lock_guard<std::mutex> lock(mutex_);
			state_.latest = toString(*parsed);
			(void)saveState(options_.statePath, state_);
			changes_.fetch_add(1);
		}
	}
	busy_.store(false);
}

std::optional<std::string> Checker::notice() const {
	if (options_.environmentOff) {
		return std::nullopt;
	}
	std::lock_guard<std::mutex> lock(mutex_);
	const auto latest = parseVersion(state_.latest);
	const auto running = parseVersion(options_.running);
	if (!latest || !running || !isNewer(*latest, *running) || state_.latest == state_.skipped) {
		return std::nullopt;
	}
	return state_.latest;
}

void Checker::skip() {
	std::lock_guard<std::mutex> lock(mutex_);
	if (state_.latest.empty()) {
		return;
	}
	state_.skipped = state_.latest;
	(void)saveState(options_.statePath, state_);
	changes_.fetch_add(1);
}

void Checker::waitIdle() {
	if (worker_.joinable()) {
		worker_.join();
	}
}

} // namespace feathers::update
