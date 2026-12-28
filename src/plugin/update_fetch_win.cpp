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
#if defined(_WIN32)

#include "plugin/update_fetch.h"

#include <windows.h>
// The test build's force-included compat header undefines `far` (a K&R relic that breaks locals of that name), which leaves FAR expanding to a bare `far` and
// winhttp.h's `LPCWSTR FAR *` unparseable. FAR means nothing on a flat address space, so it is emptied here.
#ifdef FAR
#undef FAR
#endif
#define FAR
#include <winhttp.h>

#include <memory>
#include <mutex>

// WinHTTP, synchronous, on the worker's thread: WINHTTP_FLAG_SECURE (certificate checked against the system store), no redirect, 5 s per stage, a fixed
// User-Agent, no cookies (WinHTTP keeps none unless asked), at most update::kMaxBody bytes. Cancel closes the request handle from the other thread, which ends
// a pending call with an error (WinHTTP documents this).

namespace feathers::update {

namespace {

struct Handles {
	std::mutex mutex;
	HINTERNET session = nullptr, connect = nullptr, request = nullptr;
	void closeAll() {
		std::lock_guard<std::mutex> lock(mutex);
		if (request != nullptr) { WinHttpCloseHandle(request); request = nullptr; }
		if (connect != nullptr) { WinHttpCloseHandle(connect); connect = nullptr; }
		if (session != nullptr) { WinHttpCloseHandle(session); session = nullptr; }
	}
};

std::wstring widen(const std::string& ascii) {
	return std::wstring(ascii.begin(), ascii.end()); // our literals are ASCII
}

} // namespace

bool systemFetchAvailable() {
	return true;
}

Fetcher makeSystemFetcher() {
	return [](Cancel& cancel) -> FetchResult {
		FetchResult out;
		// kVersionUrl is "https://host/path": split it.
		const std::string full = kVersionUrl;
		const std::string rest = full.substr(8);
		const size_t slash = rest.find('/');
		if (slash == std::string::npos) {
			return out;
		}
		const std::wstring host = widen(rest.substr(0, slash));
		const std::wstring path = widen(rest.substr(slash));
		auto handles = std::make_shared<Handles>();
		cancel.onCancel([handles] { handles->closeAll(); });
		struct Guard {
			Cancel& cancel;
			std::shared_ptr<Handles> handles;
			~Guard() {
				cancel.onCancel(nullptr);
				handles->closeAll();
			}
		} guard { cancel, handles };

		HINTERNET session = WinHttpOpen(L"feathers-update-check", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		if (session == nullptr) {
			return out;
		}
		{
			std::lock_guard<std::mutex> lock(handles->mutex);
			handles->session = session;
		}
		WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
		HINTERNET connect = WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
		if (connect == nullptr) {
			return out;
		}
		{
			std::lock_guard<std::mutex> lock(handles->mutex);
			handles->connect = connect;
		}
		HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
		if (request == nullptr) {
			return out;
		}
		{
			std::lock_guard<std::mutex> lock(handles->mutex);
			handles->request = request;
		}
		DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
		WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
		if (cancel.requested() || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr)) {
			return out;
		}
		DWORD status = 0;
		DWORD size = sizeof status;
		if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) || status != 200) {
			return out;
		}
		std::string body;
		for (;;) {
			char buffer[256];
			DWORD got = 0;
			if (!WinHttpReadData(request, buffer, sizeof buffer, &got)) {
				return out;
			}
			if (got == 0) {
				break;
			}
			if (body.size() + got > kMaxBody) {
				return out;
			}
			body.append(buffer, got);
		}
		if (cancel.requested()) {
			return out;
		}
		if (const auto version = versionFromFile(body)) {
			out.ok = true;
			out.version = toString(*version);
		}
		return out;
	};
}

} // namespace feathers::update

#endif
