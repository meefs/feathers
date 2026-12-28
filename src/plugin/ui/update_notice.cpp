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
#include "plugin/ui/update_notice.h"

#include "plugin/ui/theme.h"

#include <algorithm>
#include <array>
#include <utility>

namespace feathers::ui {

namespace {

constexpr float kPad = 10.0f;
constexpr float kLineHeight = 14.0f;
constexpr float kBoxHeight = 22.0f;
constexpr float kButtonHeight = 20.0f;
constexpr float kCopyWidth = 56.0f;

} // namespace

UpdateNotice::UpdateNotice(update::Platform platform)
    : platform_(platform) {
	setVisible(false);
}

void UpdateNotice::show(const std::string& version) {
	if (shown_ && version_ == version) {
		return;
	}
	shown_ = true;
	version_ = version;
	copied_ = false;
	setVisible(true);
	redraw();
}

void UpdateNotice::hide() {
	if (!shown_) {
		return;
	}
	shown_ = false;
	setVisible(false);
	redraw();
}

std::vector<std::string> UpdateNotice::lines() const {
	return { "Feathers " + version_ + " is available. Close your DAW before running it.", "Run this in your command line to update:", command(), "View the script's source:", source() };
}

visage::Bounds UpdateNotice::commandBounds() const {
	return { kPad, kPad + 2.0f * kLineHeight + 4.0f, width() - 2.0f * kPad - kCopyWidth - 6.0f, kBoxHeight };
}

visage::Bounds UpdateNotice::copyBounds() const {
	const visage::Bounds box = commandBounds();
	return { box.right() + 6.0f, box.y(), kCopyWidth, kBoxHeight };
}

visage::Bounds UpdateNotice::linkBounds() const {
	const float labelWidth = 118.0f;
	const float y = commandBounds().bottom() + 6.0f;
	return { kPad + labelWidth, y, width() - 2.0f * kPad - labelWidth, kLineHeight };
}

visage::Bounds UpdateNotice::skipBounds() const {
	const float w = 120.0f;
	return { width() - kPad - 64.0f - 6.0f - w, height() - kPad - kButtonHeight + 2.0f, w, kButtonHeight };
}

visage::Bounds UpdateNotice::dismissBounds() const {
	return { width() - kPad - 64.0f, height() - kPad - kButtonHeight + 2.0f, 64.0f, kButtonHeight };
}

void UpdateNotice::draw(visage::Canvas& canvas) {
	if (!shown_) {
		return;
	}
	const float w = width();
	const float h = height();
	canvas.setColor(kSurfaceRaised);
	canvas.fill(0.0f, 0.0f, w, h);
	canvas.setColor(kLine);
	canvas.fill(0.0f, 0.0f, w, 1.0f);
	canvas.fill(0.0f, h - 1.0f, w, 1.0f);
	canvas.fill(0.0f, 0.0f, 1.0f, h);
	canvas.fill(w - 1.0f, 0.0f, 1.0f, h);
	const visage::Font& body = font(kReadoutSize);
	const visage::Font& small = font(kKnobLabelSize + 1.0f);
	const std::vector<std::string> text = lines();
	canvas.setColor(kInk);
	canvas.text(text[0], body, visage::Font::kLeft, kPad, kPad - 2.0f, w - 2.0f * kPad, kLineHeight);
	canvas.setColor(kMuted);
	canvas.text(text[1], body, visage::Font::kLeft, kPad, kPad - 2.0f + kLineHeight, w - 2.0f * kPad, kLineHeight);
	const visage::Bounds box = commandBounds();
	canvas.setColor(kVoid);
	canvas.fill(box.x(), box.y(), box.width(), box.height());
	canvas.setColor(kInk);
	canvas.text(text[2], small, visage::Font::kLeft, box.x() + 6.0f, box.y(), box.width() - 8.0f, box.height());
	const visage::Bounds copy = copyBounds();
	canvas.setColor(kSurface);
	canvas.fill(copy.x(), copy.y(), copy.width(), copy.height());
	canvas.setColor(copied_ ? kAccent : kInk);
	canvas.text(copied_ ? "COPIED" : "COPY", small, visage::Font::kCenter, copy.x(), copy.y(), copy.width(), copy.height());
	const visage::Bounds link = linkBounds();
	canvas.setColor(kMuted);
	canvas.text(text[3], body, visage::Font::kLeft, kPad, link.y(), 118.0f, kLineHeight);
	canvas.setColor(linkHovered_ ? kInk : kAccent);
	canvas.text(text[4], small, visage::Font::kLeft, link.x(), link.y() + 1.0f, link.width(), link.height());
	if (linkHovered_) {
		canvas.fill(link.x(), link.bottom() - 1.0f, std::min(link.width(), trackedWidth(small, text[4], 0.0f)), 1.0f);
	}
	for (const auto& [bounds, label] : { std::pair { skipBounds(), "SKIP THIS VERSION" }, std::pair { dismissBounds(), "DISMISS" } }) {
		canvas.setColor(kSurface);
		canvas.fill(bounds.x(), bounds.y(), bounds.width(), bounds.height());
		canvas.setColor(kInk);
		canvas.text(label, small, visage::Font::kCenter, bounds.x(), bounds.y(), bounds.width(), bounds.height());
	}
}

void UpdateNotice::mouseMove(const visage::MouseEvent& e) {
	const bool over = shown_ && linkBounds().contains(e.position);
	if (over != linkHovered_) {
		linkHovered_ = over;
		setCursorStyle(over ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
		redraw();
	}
}

void UpdateNotice::mouseExit(const visage::MouseEvent&) {
	if (linkHovered_) {
		linkHovered_ = false;
		setCursorStyle(visage::MouseCursor::Arrow);
		redraw();
	}
}

void UpdateNotice::mouseDown(const visage::MouseEvent& e) {
	if (!shown_) {
		return;
	}
	const visage::Point p = e.position;
	if (copyBounds().contains(p) || commandBounds().contains(p)) {
		if (onCopy) {
			onCopy(command());
		}
		copied_ = true;
		redraw();
	}
	else if (linkBounds().contains(p)) {
		if (onOpen) {
			onOpen(source());
		}
	}
	else if (skipBounds().contains(p)) {
		if (onSkip) {
			onSkip();
		}
	}
	else if (dismissBounds().contains(p)) {
		if (onDismiss) {
			onDismiss();
		}
	}
}

} // namespace feathers::ui
