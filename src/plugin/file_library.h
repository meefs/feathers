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

#include <string>
#include <vector>

// THE FILES A PERSON HAS BROUGHT IN, shared by every patch and instance: each file once loaded, and each folder added. One text file
// per kind ("F<tab>path" or "D<tab>path" a line), read and rewritten whole. MESSAGE THREAD: it reads the disk.

namespace feathers::library {

enum class Kind { Impulses, Wavetables };

/// The submenu the built-ins sit under, ahead of the added folders.
inline constexpr const char* kFactory = "Factory";

struct Saved {
	std::vector<std::string> files;
	std::vector<std::string> folders;
};

/// Where the lists live: FEATHERS_LIBRARY_DIR, else the preset root when it is overridden, else ~/Documents/Owlet/Feathers.
[[nodiscard]] std::string directory();
[[nodiscard]] Saved saved(Kind kind);
void addFile(Kind kind, const std::string& path);
void removeFile(Kind kind, const std::string& path);
void addFolder(Kind kind, const std::string& path);
void removeFolder(Kind kind, const std::string& path);

struct Entry {
	std::string path;
	/// The submenus it sits under, outermost first; empty for a file at the top level.
	std::vector<std::string> section;
};

/// THE MENU'S FILES, IN THE MENU'S OWN ORDER (what Next and Prev walk): the loaded files by name, then each folder by name,
/// its own files before its subfolders. A loaded file inside a listed folder appears there only. `extraFolder` is listed like
/// an added one (the fixed impulse folder); empty for none.
[[nodiscard]] std::vector<Entry> entries(Kind kind, const std::string& extraFolder = {});

/// Whether `path`'s extension is one the kind reads.
[[nodiscard]] bool reads(Kind kind, const std::string& path);

} // namespace feathers::library
