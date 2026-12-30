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
#include "hosting/fetch_child.h"

#include "plugin/update_check.h"

#include <cstring>
#include <string>

#include <dlfcn.h>
#include <unistd.h>

namespace feathers::hosting {

namespace {

// libcurl's ABI constants, copied from its public header (they are part of its stable ABI), so no libcurl header is needed to build.
constexpr int kOptUrl = 10002, kOptWriteData = 10001, kOptWriteFunction = 20011, kOptTimeout = 13, kOptConnectTimeout = 78, kOptFollow = 52;
constexpr int kOptUserAgent = 10018, kOptNoSignal = 99, kOptProtocols = 181, kOptProtocolsStr = 10318, kOptVerifyPeer = 64, kOptVerifyHost = 81;
constexpr int kInfoResponseCode = 0x200002;
constexpr long kProtoHttp = 1, kProtoHttps = 2;

struct Curl {
	void* handle = nullptr;
	int (*global)(long) = nullptr;
	void* (*init)() = nullptr;
	int (*setopt)(void*, int, ...) = nullptr;
	int (*perform)(void*) = nullptr;
	int (*getinfo)(void*, int, ...) = nullptr;
	void (*cleanup)(void*) = nullptr;
};

bool load(Curl* c) {
	for (const char* name : { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" }) {
		c->handle = ::dlopen(name, RTLD_NOW | RTLD_LOCAL);
		if (c->handle != nullptr) {
			break;
		}
	}
	if (c->handle == nullptr) {
		return false;
	}
	c->global = reinterpret_cast<int (*)(long)>(::dlsym(c->handle, "curl_global_init"));
	c->init = reinterpret_cast<void* (*)()>(::dlsym(c->handle, "curl_easy_init"));
	c->setopt = reinterpret_cast<int (*)(void*, int, ...)>(::dlsym(c->handle, "curl_easy_setopt"));
	c->perform = reinterpret_cast<int (*)(void*)>(::dlsym(c->handle, "curl_easy_perform"));
	c->getinfo = reinterpret_cast<int (*)(void*, int, ...)>(::dlsym(c->handle, "curl_easy_getinfo"));
	c->cleanup = reinterpret_cast<void (*)(void*)>(::dlsym(c->handle, "curl_easy_cleanup"));
	return c->global && c->init && c->setopt && c->perform && c->getinfo && c->cleanup;
}

size_t collect(char* data, size_t size, size_t count, void* user) {
	auto* body = static_cast<std::string*>(user);
	const size_t n = size * count;
	if (body->size() + n > update::kMaxBody) {
		return 0; // too much: libcurl stops the transfer
	}
	body->append(data, n);
	return n;
}

// PLAIN HTTP TO 127.0.0.1 EXISTS ONLY IN THE HELPER THE TESTS BUILD (FEATHERS_FETCH_ALLOW_LOOPBACK, set on that one target): the shipped helper has no http road at all.
bool loopback(const char* url) {
#if !defined(FEATHERS_FETCH_ALLOW_LOOPBACK)
	(void)url;
	return false;
#else
	return std::strncmp(url, "http://127.0.0.1:", 17) == 0 || std::strncmp(url, "http://127.0.0.1/", 17) == 0;
#endif
}

void say(int fd, const std::string& text) {
	size_t done = 0;
	while (done < text.size()) {
		const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
		if (n <= 0) {
			return;
		}
		done += static_cast<size_t>(n);
	}
}

} // namespace

int fetchVersionMain(const char* url, int answerFd) {
	Curl curl;
	if (!load(&curl)) {
		return kFetchNoCurl;
	}
	const bool plain = loopback(url);
	if (!plain && std::strncmp(url, "https://", 8) != 0) {
		return kFetchFailed;
	}
	curl.global(3L);
	void* easy = curl.init();
	if (easy == nullptr) {
		return kFetchFailed;
	}
	std::string body;
	curl.setopt(easy, kOptUrl, url);
	curl.setopt(easy, kOptWriteFunction, &collect);
	curl.setopt(easy, kOptWriteData, &body);
	curl.setopt(easy, kOptFollow, 0L);
	curl.setopt(easy, kOptTimeout, 5L);
	curl.setopt(easy, kOptConnectTimeout, 5L);
	curl.setopt(easy, kOptNoSignal, 1L);
	curl.setopt(easy, kOptUserAgent, "feathers-update-check");
	curl.setopt(easy, kOptVerifyPeer, 1L);
	curl.setopt(easy, kOptVerifyHost, 2L);
	// Both spellings: the string one is newer than the number one, and an old libcurl answers only the number.
	curl.setopt(easy, kOptProtocols, plain ? (kProtoHttp | kProtoHttps) : kProtoHttps);
	curl.setopt(easy, kOptProtocolsStr, plain ? "http,https" : "https");
	const int rc = curl.perform(easy);
	long status = 0;
	curl.getinfo(easy, kInfoResponseCode, &status);
	curl.cleanup(easy);
	if (rc != 0 || status != 200) {
		return kFetchFailed;
	}
	const auto version = update::versionFromFile(body);
	if (!version) {
		return kFetchBadAnswer;
	}
	say(answerFd, update::toString(*version) + "\n");
	return 0;
}

} // namespace feathers::hosting
