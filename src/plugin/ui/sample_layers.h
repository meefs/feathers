/*
 * Copyright © 2026 Owlet Records
 *
 * This file is part of Feathers.
 *
 * Feathers is free software: you can redistribute it and/or modify it under the terms of the GNU
 * General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * Feathers is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with Feathers. If not, see
 * <https://www.gnu.org/licenses/>.
 */

#pragma once

#include "plugin/ui/item_stepper.h"
#include "plugin/ui/tooltip.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// THE LAYERS OF A SAMPLE, AS A LIST: ◀ 2  snare.wav ▶ on the Oscillator's plot, the same list wherever a layer is chosen. It chooses what is SHOWN, never what plays (that is Layer's).
// The list's foot moves the shown layer up or down and removes it, each one undo step.

namespace feathers::ui {

class EditHistory;

/// THE LIST'S CONTENT (`ItemSource`). MESSAGE THREAD.
class SampleLayerList final : public ItemSource {
public:
	struct Roads {
		std::function<void*()> storage;       ///< the Oscillator's own storage, or null
		std::function<int()> shown;           ///< the layer shown now
		std::function<void(int)> show;        ///< show another
		std::function<void()> edited;         ///< the layers changed: tell the host, and lay out again
		std::function<EditHistory*()> history;
	};
	enum Action : int { kMoveUp, kMoveDown, kRemove };
	explicit SampleLayerList(Roads roads) : roads_(std::move(roads)) {}

	[[nodiscard]] size_t itemCount() const override;
	/// "2  snare.wav": its place, so two layers of one file are told apart; and "(missing)" where the file cannot be read.
	[[nodiscard]] std::string itemLabel(size_t index) const override;
	[[nodiscard]] int currentItem() const override;
	bool selectItem(size_t index) override;
	[[nodiscard]] bool itemsWrap() const override { return true; }
	[[nodiscard]] std::vector<ItemAction> itemActions() const override;
	void itemAct(int id) override;

private:
	Roads roads_;
};

/// ITS FACE, sized to the room it is given; a long name is cut from its start, as the file's name line is, and its number is kept.
class SampleLayerStepper final : public ItemStepper, public TooltipSource {
public:
	static constexpr float kHeight = 14.0f;
	static constexpr float kArrowWidth = 14.0f;
	explicit SampleLayerStepper(SampleLayerList& list);
	void draw(visage::Canvas& canvas) override;
	void resized() override { setNameWidth(width() - 2.0f * kArrowWidth); }
	/// THE WIDTH THE WHOLE NAME WANTS, arrows and caret included.
	[[nodiscard]] float wantedWidth() const;
	/// THE NAME AS DRAWN.
	[[nodiscard]] std::string shownForTest() const;
	const char* tooltipAt(visage::Point) const override;
	/// A FILE HELD OVER THE LIST IS OVER WHAT LIES UNDER IT (`surface`, the plot): the list steps out of the way and hands it the drag, so the plot has no dead place.
	void setDropSurface(visage::Frame* surface) { surface_ = surface; }
	bool receivesDragDropFiles() override { return surface_ != nullptr; }
	bool receivesMultipleDragDropFiles() override { return surface_ != nullptr && surface_->receivesMultipleDragDropFiles(); }
	std::string dragDropFileExtensionRegex() override { return surface_ != nullptr ? surface_->dragDropFileExtensionRegex() : std::string {}; }
	void dragFilesEnter(const std::vector<std::string>& paths) override;
	void dragFilesExit() override;
	void dropFiles(const std::vector<std::string>& paths) override;
	void offeredControls(std::vector<Offered>&) const override {} // it edits no control of the device

private:
	[[nodiscard]] std::string label() const;
	visage::Frame* surface_ = nullptr;
	mutable std::string tip_;
};

/// `text`, or its longest end that fits `room` behind "...", on a character boundary.
[[nodiscard]] std::string cutFromStart(const std::string& text, const visage::Font& face, float room);

} // namespace feathers::ui
