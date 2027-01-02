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

#include "backplane/device_host.h"
#include "device/modulatable.h"
#include "plugin/ui/edit_history.h"
#include "plugin/ui/item_stepper.h"
#include "plugin/ui/tooltip.h"

#include "fx/sampler/sample_data.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// THE LAYERS OF A SAMPLE, AS A LIST: ◀ 2  snare.wav ▶ on the Oscillator's plot, the same list wherever a layer is chosen. It chooses what is SHOWN, never what plays (that is Layer's).
// The list's foot moves the shown layer up or down and removes it, each one undo step.

namespace feathers::ui {

/// THE LIST'S CONTENT (`ItemSource`). MESSAGE THREAD.
class SampleLayerList final : public ItemSource {
public:
	struct Roads {
		backplane::DeviceHost* host = nullptr; ///< where the Oscillator is, which an undo step keeps (never the surface: it may be gone by then)
		DeviceInstanceId device = kNoInstance;
		std::function<int()> shown;           ///< the layer shown now
		std::function<void(int)> show;        ///< show another (and look again at what there is)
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
	[[nodiscard]] void* storage() const { return roads_.host->containerSurfaceOf(roads_.device); }
	Roads roads_;
};

/// **ONE OF A LAYER'S OWN SETTINGS, AS A CONTROL** (`sampler::LayerSettings`). It is no parameter of the device: no modulation reaches it and no DAW sees it. A gesture is one undo step,
/// and goes back to the layer it began on.
class SampleLayerControl final : public device::Modulatable, public RecordsEdits {
public:
	enum class Field : uint8_t {
		Start, End, LoopStart, LoopEnd,
		FadeIn, FadeOut, ///< log2 seconds, the range's bottom none, as the device's are
		Level, Semitones, Cents, Speed,
		Loop,     ///< Card (the device's), then Off, Forward, Ping-pong
		LoopMode, ///< the loop the layer has itself (Off while it follows the card), for the plot
		Reverse,
		kCount
	};
	struct Roads {
		backplane::DeviceHost* host = nullptr;
		DeviceInstanceId device = kNoInstance;
		std::function<int()> layer; ///< the one edited
		std::function<EditHistory*()> history;
	};
	SampleLayerControl(const Roads& roads, Field field) : roads_(roads), field_(field) {}
	[[nodiscard]] const device::ParamDesc& desc() const override;
	[[nodiscard]] double value() const override;
	void setValue(double value) override;
	[[nodiscard]] device::ModDisplay display() const override;
	void setAmount(float) override {}
	void beginGesture() override;
	void endGesture() override;
	[[nodiscard]] std::string text() const override;
	[[nodiscard]] EditHistory* recordsInto() const override { return roads_.history ? roads_.history() : nullptr; }

private:
	Roads roads_;
	Field field_;
	int held_ = -1; ///< the layer a gesture is on
	fx::sampler::LayerSettings before_;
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
