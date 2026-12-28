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
#pragma once

#include "plugin/update_check.h"

#include <functional>
#include <string>
#include <vector>
#include <visage/ui.h>

// **THE NOTICE THAT A NEWER FEATHERS EXISTS**: a small card over the editor, non-modal, that says what to run and where the script's source is, and runs NOTHING itself.
//
//   Feathers 0.5.2 is available. Close your DAW before running it.
//   Run this in your command line to update:
//   [ curl -fsSL https://raw.githubusercontent.com/.../install.sh | bash            ] [COPY]
//   View the script's source: https://raw.githubusercontent.com/.../install.sh
//                                                          [SKIP THIS VERSION] [DISMISS]
//
// EVERY STRING THAT CAN REACH THE CLIPBOARD OR THE BROWSER IS A LITERAL OF update_check.h: the command is installCommand(platform) and the link is installSource(platform), the
// same text that sits inside the command, so what is read is what is run. Nothing the site's file said (but its version number, as digits) is shown or used.
// The three actions are the owner's: copy puts the command on the clipboard, open opens the link, skip remembers the version, dismiss hides the card until the editor is next opened.

namespace feathers::ui {

class UpdateNotice : public visage::Frame {
public:
	static constexpr float kHeight = 118.0f;
	static constexpr float kMaxWidth = 600.0f;

	std::function<void(const std::string& text)> onCopy;
	std::function<void(const std::string& url)> onOpen;
	std::function<void()> onSkip;
	std::function<void()> onDismiss;

	explicit UpdateNotice(update::Platform platform = update::thisPlatform());

	/// Show the card for `version`; hide it with `hide`.
	void show(const std::string& version);
	void hide();
	bool shown() const noexcept { return shown_; }
	const std::string& version() const noexcept { return version_; }

	/// What it says, line by line (the words, so a case can read them rather than a picture of them).
	std::vector<std::string> lines() const;
	std::string command() const { return update::installCommand(platform_); }
	std::string source() const { return update::installSource(platform_); }
	bool copied() const noexcept { return copied_; }

	visage::Bounds commandBounds() const;
	visage::Bounds copyBounds() const;
	visage::Bounds linkBounds() const;
	visage::Bounds skipBounds() const;
	visage::Bounds dismissBounds() const;

	void draw(visage::Canvas& canvas) override;
	void mouseDown(const visage::MouseEvent& e) override;
	void mouseMove(const visage::MouseEvent& e) override;
	void mouseExit(const visage::MouseEvent& e) override;

private:
	update::Platform platform_;
	std::string version_;
	bool shown_ = false;
	bool copied_ = false;
	bool linkHovered_ = false;
};

} // namespace feathers::ui
