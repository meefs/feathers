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

#include <cstdlib>

namespace feathers::toolhost {

/// **A TOOL THAT OPENS A REAL EDITOR MUST NOT ASK THE REAL SITE WHETHER A NEWER FEATHERS EXISTS.** Every editor that opens counts into the update check (update_check.h), and a tool built from a
/// release-versioned tree would send its request to the live site on each run. So each such tool's `main` calls this first: the off switch is set to 1 unless the caller has already said something
/// (`FEATHERS_NO_UPDATE_CHECK=0` is how a developer asks to see the check itself, and is believed).
inline void keepOffTheSite() {
#if defined(_WIN32)
	if (std::getenv("FEATHERS_NO_UPDATE_CHECK") == nullptr) { // MSVC has no setenv; _putenv_s overwrites, so only when nothing is set
		_putenv_s("FEATHERS_NO_UPDATE_CHECK", "1");
	}
#else
	::setenv("FEATHERS_NO_UPDATE_CHECK", "1", 0);
#endif
}

} // namespace feathers::toolhost
