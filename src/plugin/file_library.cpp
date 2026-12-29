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

#include "plugin/file_library.h"

#include "device/utf8_path.h"
#include "fx/conv/ir_browse.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace feathers::library {

namespace fs = std::filesystem;

namespace {

/// A folder of somebody's whole disk must not freeze the editor or make a menu nobody can use.
constexpr size_t kMaxFiles = 4000;
constexpr size_t kMaxDepth = 6;

fs::path listFile(Kind kind) {
	const std::string dir = directory();
	return dir.empty() ? fs::path() : feathers::pathFromUtf8(dir) / (kind == Kind::Impulses ? "library-impulses.txt" : "library-wavetables.txt");
}

void write(Kind kind, const Saved& s) {
	const fs::path file = listFile(kind);
	if (file.empty()) {
		return;
	}
	std::error_code ec;
	fs::create_directories(file.parent_path(), ec);
	fs::path temp = file;
	temp += ".tmp";
	{
		std::ofstream out(temp, std::ios::binary | std::ios::trunc);
		for (const std::string& f : s.files) {
			out << "F\t" << f << '\n';
		}
		for (const std::string& d : s.folders) {
			out << "D\t" << d << '\n';
		}
		if (!out) {
			return; // the old list stands
		}
	}
	fs::rename(temp, file, ec);
}

std::string nameOf(const std::string& path) {
	const fs::path p = feathers::pathFromUtf8(path);
	const std::string n = feathers::utf8Of(p.filename());
	return n.empty() ? path : n;
}

bool byName(const std::string& a, const std::string& b) {
	return fx::conv::naturalLess(nameOf(a), nameOf(b));
}

void walk(Kind kind, const std::string& folder, std::vector<std::string>& section, std::vector<Entry>& out) {
	std::vector<std::string> files;
	std::error_code ec;
	for (fs::directory_iterator it(feathers::pathFromUtf8(folder), ec), end; !ec && it != end; it.increment(ec)) {
		std::error_code fe;
		if (it->is_regular_file(fe) && !fe && reads(kind, feathers::utf8Of(it->path()))) {
			files.push_back(feathers::utf8Of(it->path()));
		}
	}
	std::sort(files.begin(), files.end(), byName);
	for (std::string& f : files) {
		if (out.size() >= kMaxFiles) {
			return;
		}
		out.push_back({ std::move(f), section });
	}
	if (section.size() >= kMaxDepth) {
		return;
	}
	for (const std::string& sub : fx::conv::subfoldersIn(folder)) {
		section.push_back(nameOf(sub));
		walk(kind, sub, section, out);
		section.pop_back();
	}
}

void add(std::vector<std::string>& list, const std::string& path) {
	if (!path.empty() && path.find('\n') == std::string::npos && std::find(list.begin(), list.end(), path) == list.end()) {
		list.push_back(path);
	}
}

} // namespace

std::string directory() {
	for (const char* name : { "FEATHERS_LIBRARY_DIR", "FEATHERS_PRESET_ROOT" }) {
		if (const char* over = std::getenv(name); over != nullptr && *over != '\0') {
			return over;
		}
	}
#if defined(_WIN32)
	const char* home = std::getenv("USERPROFILE");
#else
	const char* home = std::getenv("HOME");
#endif
	return home == nullptr || *home == '\0' ? std::string() : feathers::utf8Of(fs::path(home) / "Documents" / "Owlet" / "Feathers");
}

bool reads(Kind kind, const std::string& path) {
	if (kind == Kind::Impulses) {
		return fx::conv::isIrFileName(path);
	}
	std::string ext = feathers::utf8Of(feathers::pathFromUtf8(path).extension());
	for (char& c : ext) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return ext == ".wav";
}

Saved saved(Kind kind) {
	Saved s;
	std::ifstream in(listFile(kind), std::ios::binary);
	for (std::string line; std::getline(in, line);) {
		if (line.size() > 2 && line[1] == '\t') {
			if (line[0] == 'F') {
				add(s.files, line.substr(2));
			}
			else if (line[0] == 'D') {
				add(s.folders, line.substr(2));
			}
		}
	}
	return s;
}

void addFile(Kind kind, const std::string& path) {
	Saved s = saved(kind);
	add(s.files, path);
	write(kind, s);
}

void removeFile(Kind kind, const std::string& path) {
	Saved s = saved(kind);
	std::erase(s.files, path);
	write(kind, s);
}

void addFolder(Kind kind, const std::string& path) {
	Saved s = saved(kind);
	add(s.folders, path);
	write(kind, s);
}

void removeFolder(Kind kind, const std::string& path) {
	Saved s = saved(kind);
	std::erase(s.folders, path);
	write(kind, s);
}

std::vector<Entry> entries(Kind kind, const std::string& extraFolder) {
	Saved s = saved(kind);
	add(s.folders, extraFolder);
	std::sort(s.folders.begin(), s.folders.end(), byName);
	std::vector<Entry> foldered;
	std::vector<std::string> labels { kFactory }; // the built-ins' own submenu
	for (const std::string& folder : s.folders) {
		// TWO FOLDERS OF ONE NAME are two submenus.
		std::string label = nameOf(folder);
		for (int n = 2; std::find(labels.begin(), labels.end(), label) != labels.end(); ++n) {
			label = nameOf(folder) + " (" + std::to_string(n) + ")";
		}
		labels.push_back(label);
		std::vector<std::string> section { label };
		walk(kind, folder, section, foldered);
	}
	std::sort(s.files.begin(), s.files.end(), byName);
	std::vector<Entry> out;
	for (const std::string& f : s.files) {
		if (std::none_of(foldered.begin(), foldered.end(), [&](const Entry& e) { return e.path == f; })) {
			out.push_back({ f, {} });
		}
	}
	out.insert(out.end(), foldered.begin(), foldered.end());
	return out;
}

} // namespace feathers::library
