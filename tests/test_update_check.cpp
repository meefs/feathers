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
 * in all copies or substantial portions of this file. */

#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest.h"

#include "hosting/fetch_child.h"
#include "hosting/process_run.h"
#include "plugin/editor_prefs.h"
#include "plugin/update_check.h"
#include "plugin/update_fetch.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>

#if defined(__linux__) && defined(FEATHERS_TEST_HELPER)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace feathers::update;

namespace {

std::filesystem::path scratch(const char* name) {
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("feathers-update-test-" + std::to_string(::getpid())) / name;
	std::filesystem::remove_all(dir);
	std::filesystem::create_directories(dir);
	return dir;
}

struct Clock {
	std::atomic<int64_t> now { 1'800'000'000 };
	std::function<int64_t()> fn() { return [this] { return now.load(); }; }
};

Options options(const std::filesystem::path& dir, Clock& clock, Fetcher fetcher, const char* running = "0.5.1") {
	Options o;
	o.statePath = dir / "update.conf";
	o.running = running;
	o.fetcher = std::move(fetcher);
	o.now = clock.fn();
	return o;
}

/// A fetcher that counts its calls and answers `version` (or fails when empty).
struct Counting {
	std::shared_ptr<std::atomic<int>> calls = std::make_shared<std::atomic<int>>(0);
	std::string version = "0.5.2";
	Fetcher fetcher() const {
		auto count = calls;
		const std::string answer = version;
		return [count, answer](Cancel&) {
			count->fetch_add(1);
			return FetchResult { !answer.empty(), answer };
		};
	}
};

std::string readFile(const std::filesystem::path& p) {
	std::ifstream in(p);
	std::stringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

} // namespace

TEST_CASE("versions: the grammar, and which is newer") {
	CHECK(parseVersion("0.5.1").has_value());
	CHECK(*parseVersion("0.5.10") == Version { 0, 5, 10 });
	for (const char* bad : { "", "0.5", "0.5.1.2", "0.5.1-rc1", " 0.5.1", "0.5.1 ", "v0.5.1", "a.b.c", "0..1", "1.2.", "123456.0.0", "-1.0.0", "0.5.1\n", "dev" }) {
		CAPTURE(bad);
		CHECK_FALSE(parseVersion(bad).has_value());
	}
	CHECK(isNewer({ 0, 5, 10 }, { 0, 5, 9 })); // numeric, not text
	CHECK(isNewer({ 0, 6, 0 }, { 0, 5, 99 }));
	CHECK(isNewer({ 1, 0, 0 }, { 0, 99, 99 }));
	CHECK_FALSE(isNewer({ 0, 5, 1 }, { 0, 5, 1 }));
	CHECK_FALSE(isNewer({ 0, 5, 0 }, { 0, 5, 1 }));
}

TEST_CASE("the version file: a hostile or odd file gives nothing, never a crash") {
	CHECK(*versionFromFile(R"({"version":"0.5.2","url":"https://example.invalid/x"})") == Version { 0, 5, 2 });
	CHECK(*versionFromFile("{ \"version\" :\n \"1.2.3\" }") == Version { 1, 2, 3 });
	CHECK_FALSE(versionFromFile("").has_value());
	CHECK_FALSE(versionFromFile("{}").has_value());
	CHECK_FALSE(versionFromFile(R"({"version":"0.5.2)").has_value());                          // unterminated
	CHECK_FALSE(versionFromFile(R"({"version":"0.5.2-evil"})").has_value());                    // outside the grammar
	CHECK_FALSE(versionFromFile(R"({"version":99999999999999999999})").has_value());           // not a string
	CHECK_FALSE(versionFromFile(R"({"version":"999999.0.0"})").has_value());                   // a part longer than five digits
	std::string withNul = R"({"version":"0.5.2"})";
	withNul.insert(5, 1, '\0');
	CHECK_FALSE(versionFromFile(withNul).has_value());                                          // a NUL
	CHECK_FALSE(versionFromFile(std::string(2000, '{')).has_value());
	std::string big = R"({"version":"0.5.2","pad":")" + std::string(kMaxBody, 'x') + "\"}";
	CHECK_FALSE(versionFromFile(big).has_value());                                              // over the cap, though it begins well
	std::string exact = R"({"version":"0.5.2"})";
	exact.append(kMaxBody - exact.size(), ' ');
	CHECK(exact.size() == kMaxBody);
	CHECK(versionFromFile(exact).has_value());                                                  // exactly at the cap is fine
}

TEST_CASE("the installer lines are what the README tells people to run, and the link is the script inside the command") {
	std::ifstream in(std::string(FEATHERS_SOURCE_DIR) + "/README.md");
	REQUIRE(in);
	std::stringstream ss;
	ss << in.rdbuf();
	const std::string readme = ss.str();
	CHECK(readme.find(installCommand(Platform::Posix) + "\n") != std::string::npos);
	CHECK(readme.find(installCommand(Platform::Windows) + "\n") != std::string::npos);
	for (const Platform p : { Platform::Posix, Platform::Windows }) {
		CHECK(installCommand(p).find(installSource(p)) != std::string::npos);
		CHECK(installSource(p).rfind("https://raw.githubusercontent.com/owlet-labs/feathers/", 0) == 0);
	}
	CHECK(std::string(kVersionUrl).rfind("https://", 0) == 0);
}

TEST_CASE("off means no call at all: the setting, the environment, a dev build, no place to remember") {
	Clock clock;
	Counting fake;
	const auto dir = scratch("off");
	{
		Checker c(options(dir, clock, fake.fetcher()));
		CHECK_FALSE(c.maybeStart(false)); // the setting
		c.waitIdle();
	}
	{
		Options o = options(dir, clock, fake.fetcher());
		o.environmentOff = true;
		Checker c(std::move(o));
		CHECK_FALSE(c.maybeStart(true)); // FEATHERS_NO_UPDATE_CHECK
	}
	{
		Checker c(options(dir, clock, fake.fetcher(), "dev"));
		CHECK_FALSE(c.maybeStart(true)); // not a version: a build that is not a release never asks
	}
	{
		Options o = options(dir, clock, fake.fetcher());
		o.statePath.clear();
		Checker c(std::move(o));
		CHECK_FALSE(c.maybeStart(true)); // nowhere to remember the day: asking every open would be worse than not asking
	}
	CHECK(fake.calls->load() == 0);
	CHECK_FALSE(std::filesystem::exists(dir / "update.conf")); // and nothing was even written
}

TEST_CASE("create and destroy with no editor open sends nothing") {
	Clock clock;
	Counting fake;
	{
		Checker c(options(scratch("idle"), clock, fake.fetcher()));
		CHECK(c.started() == 0);
	}
	CHECK(fake.calls->load() == 0);
}

TEST_CASE("once a day per machine: the day, a failure, a clock gone backwards, a second instance") {
	Clock clock;
	Counting fake;
	const auto dir = scratch("day");
	{
		Checker c(options(dir, clock, fake.fetcher()));
		REQUIRE(c.maybeStart(true));
		c.waitIdle();
		CHECK(fake.calls->load() == 1);
		clock.now += 23 * 3600;
		CHECK_FALSE(c.maybeStart(true));
		clock.now += 2 * 3600; // 25 h
		REQUIRE(c.maybeStart(true));
		c.waitIdle();
		CHECK(fake.calls->load() == 2);
	}
	{
		// ANOTHER INSTANCE (a second Checker over the same file) does not ask again within the day.
		Checker other(options(dir, clock, fake.fetcher()));
		CHECK_FALSE(other.maybeStart(true));
		clock.now -= 3 * 24 * 3600; // the clock went backwards: wait, do not ask
		CHECK_FALSE(other.maybeStart(true));
		CHECK(fake.calls->load() == 2);
	}
	{
		// A FAILED CHECK WAITS A DAY TOO.
		Counting failing;
		failing.version.clear();
		const auto d2 = scratch("fail");
		Checker c(options(d2, clock, failing.fetcher()));
		REQUIRE(c.maybeStart(true));
		c.waitIdle();
		CHECK_FALSE(c.maybeStart(true));
		CHECK(failing.calls->load() == 1);
		CHECK_FALSE(c.notice().has_value());
	}
}

TEST_CASE("the attempt is written before the fetch, so a stuck or crashed fetch cannot be asked again at once") {
	Clock clock;
	const auto dir = scratch("before");
	std::string seen;
	Options o = options(dir, clock, [&](Cancel&) {
		seen = readFile(dir / "update.conf");
		return FetchResult { true, "0.5.2" };
	});
	Checker c(std::move(o));
	REQUIRE(c.maybeStart(true));
	c.waitIdle();
	CHECK(seen.find("last_attempt=1800000000") != std::string::npos);
	CHECK(seen.find("latest=") == std::string::npos); // and the answer was not yet in it
}

TEST_CASE("the notice: newer shows, the same or older does not, skip hides that version only, and it is remembered") {
	Clock clock;
	const auto dir = scratch("notice");
	Counting fake;
	{
		Checker c(options(dir, clock, fake.fetcher()));
		CHECK_FALSE(c.notice().has_value());
		REQUIRE(c.maybeStart(true));
		c.waitIdle();
		REQUIRE(c.notice().has_value());
		CHECK(*c.notice() == "0.5.2");
		CHECK(c.changeCount() == 1);
	}
	{
		// A NEW CHECKER (another instance, the next run) shows it from what was kept, without asking.
		Checker c(options(dir, clock, fake.fetcher()));
		REQUIRE(c.notice().has_value());
		c.skip();
		CHECK_FALSE(c.notice().has_value());
	}
	{
		fake.version = "0.5.3"; // what the site says by now
		Checker c(options(dir, clock, fake.fetcher()));
		CHECK_FALSE(c.notice().has_value()); // skipped stays skipped
		clock.now += 25 * 3600;
		REQUIRE(c.maybeStart(true));
		c.waitIdle();
		REQUIRE(c.notice().has_value()); // a later version is news again
		CHECK(*c.notice() == "0.5.3");
	}
	{
		Counting same;
		same.version = "0.5.1";
		Checker c(options(scratch("same"), clock, same.fetcher()));
		REQUIRE(c.maybeStart(true));
		c.waitIdle();
		CHECK_FALSE(c.notice().has_value());
		Counting older;
		older.version = "0.4.9";
		Checker d(options(scratch("older"), clock, older.fetcher()));
		REQUIRE(d.maybeStart(true));
		d.waitIdle();
		CHECK_FALSE(d.notice().has_value());
	}
}

TEST_CASE("a garbage answer from the fetcher is not a notice") {
	Clock clock;
	Counting fake;
	fake.version = "0.5.2; rm -rf";
	Checker c(options(scratch("garbage"), clock, fake.fetcher()));
	REQUIRE(c.maybeStart(true));
	c.waitIdle();
	CHECK_FALSE(c.notice().has_value());
	CHECK(c.changeCount() == 0);
}

TEST_CASE("destroying the checker during a fetch in flight returns promptly and leaves no thread") {
	Clock clock;
	std::atomic<bool> inside { false }, sawCancel { false }, returned { false };
	Options o = options(scratch("inflight"), clock, [&](Cancel& cancel) {
		inside = true;
		while (!cancel.requested()) {
			std::this_thread::sleep_for(std::chrono::milliseconds(5)); // a network that never answers
		}
		sawCancel = true;
		returned = true;
		return FetchResult {};
	});
	const auto begin = std::chrono::steady_clock::now();
	{
		Checker c(std::move(o));
		REQUIRE(c.maybeStart(true));
		while (!inside) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	} // ~Checker: cancel and join
	const auto took = std::chrono::steady_clock::now() - begin;
	CHECK(sawCancel.load());
	CHECK(returned.load()); // the worker had finished by the time the destructor returned: it was joined
	CHECK(took < std::chrono::milliseconds(1000));
}

TEST_CASE("a fetcher that registers an abort hook is aborted by the cancel, even if it never polls") {
	Clock clock;
	std::atomic<bool> aborted { false }, release { false }, inside { false };
	Options o = options(scratch("hook"), clock, [&](Cancel& cancel) {
		cancel.onCancel([&] {
			aborted = true;
			release = true;
		});
		inside = true;
		while (!release) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		cancel.onCancel(nullptr);
		return FetchResult {};
	});
	{
		Checker c(std::move(o));
		REQUIRE(c.maybeStart(true));
		while (!inside) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
	CHECK(aborted.load());
}

TEST_CASE("the service with the environment switch on asks nothing and shows nothing") {
	// main() sets FEATHERS_NO_UPDATE_CHECK=1: the process-wide checker is made, never given a fetcher.
	editorOpened(true);
	CHECK_FALSE(currentNotice().has_value());
	editorOpened(true);
	editorClosed();
	CHECK_FALSE(currentNotice().has_value());
	editorClosed();
	CHECK_FALSE(settingTooltip().empty());
	CHECK(settingTooltip().find("Off: no request is ever made") != std::string::npos);
}

TEST_CASE("a system without libcurl says so: the helper's exit 5 is 'unavailable', any other failure is only a failed check, and the setting's text carries it") {
#if defined(__linux__)
	feathers::hosting::ProcessResult run;
	run.started = true;
	run.exitCode = feathers::hosting::kFetchNoCurl;
	CHECK(fetchResultFromRun(run).unavailable);
	CHECK_FALSE(fetchResultFromRun(run).ok);
	run.exitCode = feathers::hosting::kFetchFailed;
	CHECK_FALSE(fetchResultFromRun(run).unavailable);
	run.exitCode = 0;
	run.out = "0.5.2\n";
	CHECK(fetchResultFromRun(run).ok);
	CHECK_FALSE(fetchResultFromRun(run).unavailable);
#endif
	// The checker keeps what the fetcher said, and the service's text names it (no real site: the fetcher is the seam).
	Clock clock;
	Checker checker(options(scratch("unavailable"), clock, [](Cancel&) {
		FetchResult none;
		none.unavailable = true;
		return none;
	}));
	CHECK_FALSE(checker.unavailable());
	REQUIRE(checker.maybeStart(true));
	checker.waitIdle();
	CHECK(checker.unavailable());
	CHECK_FALSE(checker.notice().has_value());

#if !defined(_WIN32)
	::unsetenv("FEATHERS_NO_UPDATE_CHECK"); // this case is about the check running
	std::filesystem::remove(stateFileBeside(EditorPrefs::path()));
	setFetcherForTest([](Cancel&) {
		FetchResult none;
		none.unavailable = true;
		return none;
	});
	const std::string before = settingTooltip();
	CHECK(before.find("libcurl") == std::string::npos);
	editorOpened(true);
	for (int i = 0; i < 400 && !checkUnavailable(); ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	const std::string after = settingTooltip();
	editorClosed();
	setFetcherForTest(nullptr);
	::setenv("FEATHERS_NO_UPDATE_CHECK", "1", 1);
	CHECK(after.find("libcurl was not found") != std::string::npos);
	CHECK(after.find("Off: no request is ever made") != std::string::npos);
#endif
}

#if defined(__linux__) && defined(FEATHERS_TEST_HELPER)
namespace {

/// A LOOPBACK SERVER FOR THE HELPER'S REAL REQUEST: one thread, one answer per mode. The real site is never touched.
class Server {
public:
	enum class Mode { Good, NotFound, Oversize, Redirect, Garbage, Hang, Evil };
	explicit Server(Mode mode)
	    : mode_(mode) {
		listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
		int one = 1;
		::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
		sockaddr_in a {};
		a.sin_family = AF_INET;
		a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		a.sin_port = 0;
		REQUIRE(::bind(listener_, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0);
		socklen_t len = sizeof a;
		::getsockname(listener_, reinterpret_cast<sockaddr*>(&a), &len);
		port_ = ntohs(a.sin_port);
		::listen(listener_, 4);
		thread_ = std::thread([this] { loop(); });
	}
	~Server() {
		stop_ = true;
		::shutdown(listener_, SHUT_RDWR);
		::close(listener_);
		thread_.join();
	}
	std::string url() const { return "http://127.0.0.1:" + std::to_string(port_) + "/feathers/version.json"; }
	int requests() const { return requests_.load(); }
	std::string lastRequest() const {
		std::lock_guard<std::mutex> lock(mutex_);
		return last_;
	}

private:
	void loop() {
		while (!stop_) {
			const int client = ::accept(listener_, nullptr, nullptr);
			if (client < 0) {
				return;
			}
			char buffer[4096];
			const ssize_t n = ::recv(client, buffer, sizeof buffer, 0);
			{
				std::lock_guard<std::mutex> lock(mutex_);
				last_.assign(buffer, n > 0 ? static_cast<size_t>(n) : 0);
			}
			requests_.fetch_add(1);
			std::string reply;
			const auto http = [](const char* status, const std::string& extra, const std::string& body) {
				return std::string("HTTP/1.1 ") + status + "\r\n" + extra + "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
			};
			switch (mode_) {
			case Mode::Good: reply = http("200 OK", "", R"({"version":"0.5.2","url":"https://example.invalid/x"})"); break;
			case Mode::NotFound: reply = http("404 Not Found", "", "no"); break;
			case Mode::Oversize: reply = http("200 OK", "", R"({"version":"0.5.2","pad":")" + std::string(5000, 'x') + "\"}"); break;
			case Mode::Redirect: reply = http("302 Found", "Location: /feathers/other.json\r\n", ""); break;
			case Mode::Garbage: reply = http("200 OK", "", "<html>not json</html>"); break;
			case Mode::Evil: reply = http("200 OK", "", R"({"version":"0.5.2; touch /tmp/pwned"})"); break;
			case Mode::Hang: while (!stop_) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); } break;
			}
			if (!reply.empty()) {
				::send(client, reply.data(), reply.size(), MSG_NOSIGNAL);
			}
			::close(client);
		}
	}
	Mode mode_;
	int listener_ = -1;
	unsigned short port_ = 0;
	std::thread thread_;
	std::atomic<bool> stop_ { false };
	std::atomic<int> requests_ { 0 };
	mutable std::mutex mutex_;
	std::string last_;
};

feathers::hosting::ProcessResult runFetch(const std::string& url, const std::atomic<bool>* cancel = nullptr, const char* program = FEATHERS_TEST_HELPER) {
	feathers::hosting::ProcessSpec spec;
	spec.program = program;
	spec.args = { "--fetch", url };
	spec.timeout = std::chrono::milliseconds(15000);
	spec.maxOutput = 64;
	spec.cancel = cancel;
	return feathers::hosting::runProcess(spec);
}

} // namespace

TEST_CASE("the helper's request against a local server: the version comes back, and only a version") {
	Server good(Server::Mode::Good);
	const auto r = runFetch(good.url());
	REQUIRE(r.started);
	CHECK(r.exitCode == 0);
	CHECK(r.out == "0.5.2\n");
	const std::string request = good.lastRequest();
	CHECK(request.rfind("GET /feathers/version.json HTTP/1.1", 0) == 0);
	CHECK(request.find("User-Agent: feathers-update-check") != std::string::npos);
	CHECK(request.find("Cookie") == std::string::npos);
	CHECK(request.find("Authorization") == std::string::npos);
	CHECK(request.find('?') == std::string::npos); // no query string anywhere in the request
}

TEST_CASE("the helper refuses what is not a clean 200 with a version in it") {
	for (const Server::Mode mode : { Server::Mode::NotFound, Server::Mode::Oversize, Server::Mode::Redirect, Server::Mode::Garbage, Server::Mode::Evil }) {
		Server server(mode);
		const auto r = runFetch(server.url());
		CAPTURE(static_cast<int>(mode));
		REQUIRE(r.started);
		CHECK(r.exitCode != 0);
		CHECK(r.out.empty());
	}
	{
		Server server(Server::Mode::Redirect);
		(void)runFetch(server.url());
		CHECK(server.requests() == 1); // the redirect was not followed
	}
}

TEST_CASE("the helper takes only https, or http to a loopback address") {
	CHECK(runFetch("http://example.invalid/feathers/version.json").exitCode != 0);
	CHECK(runFetch("ftp://127.0.0.1/x").exitCode != 0);
	CHECK(runFetch("file:///etc/passwd").exitCode != 0);
	CHECK(runFetch("http://127.0.0.1.example.invalid/x").exitCode != 0);
	CHECK(runFetch("http://127.0.0.1:1/x").exitCode != 0); // a closed port: refused
	// A NAME THAT MEANS LOOPBACK IS NOT A LOOPBACK ADDRESS: plain http is only for the literal 127.0.0.1, and the server must not even hear it.
	Server good(Server::Mode::Good);
	std::string byName = good.url();
	byName.replace(byName.find("127.0.0.1"), 9, "localhost");
	CHECK(runFetch(byName).exitCode != 0);
	CHECK(good.requests() == 0);
	CHECK(runFetch(good.url()).exitCode == 0); // and the literal address on the same port works, so the refusal above was the rule and not the server
}

#if defined(FEATHERS_SHIPPED_HELPER)
TEST_CASE("the SHIPPED helper has no http road at all: not even the loopback address the test helper allows") {
	Server good(Server::Mode::Good);
	CHECK(runFetch(good.url()).exitCode == 0); // the test helper answers it ...
	CHECK(good.requests() == 1);
	const auto r = runFetch(good.url(), nullptr, FEATHERS_SHIPPED_HELPER); // ... the shipped one refuses it, and the server does not even hear the attempt
	REQUIRE(r.started);
	CHECK(r.exitCode != 0);
	CHECK(r.out.empty());
	CHECK(good.requests() == 1);
}
#endif

TEST_CASE("a server that never answers: the cancel flag ends the child at once") {
	Server hang(Server::Mode::Hang);
	std::atomic<bool> cancel { false };
	std::thread later([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(400));
		cancel = true;
	});
	const auto begin = std::chrono::steady_clock::now();
	const auto r = runFetch(hang.url(), &cancel);
	const auto took = std::chrono::steady_clock::now() - begin;
	later.join();
	CHECK(r.cancelled);
	CHECK(took < std::chrono::milliseconds(2000));
	CHECK(r.out.empty());
}
#endif

int main(int argc, char** argv) {
	// NO TEST HERE MAY ASK THE REAL SITE, OR TOUCH THE DEVELOPER'S DESK: the service is switched off by the user's own switch, and the desk is scratch.
	::setenv("FEATHERS_NO_UPDATE_CHECK", "1", 1);
	const auto desk = scratch("desk");
	::setenv("XDG_CONFIG_HOME", desk.c_str(), 1);
	return doctest::Context(argc, argv).run();
}
