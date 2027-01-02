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

#include "plugin/ui/expanded_overlay.h"
#include "plugin/ui/fm_source_card.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// THE OSCILLATOR'S WINDOW. The card's controls, laid out for a window: the kind along the top, a larger picture, the rest in named groups under it, Level at the bottom right.
//
//   [Sample v] [All layers | Edit layers]  < 3  snare.wav v >            [+ Add]
//   ┌──────────────────────────────────────────────────────────────────────────┐
//   │ the file, with its handles                                               │
//   └──────────────────────────────────────────────────────────────────────────┘
//   SAMPLE            LAYER        PITCH             WARP
//   ...                                                                   (Level)
//
// A SAMPLE WITH A FILE HAS TWO VIEWS. All layers: the device's controls, which apply on top of every layer. Edit layers: the settings of the one in the list, its own and not modulated, the
// plot's handles among them. However many layers there are, they are one list and never a tab each.

namespace feathers::ui {

/// A SMALL BUTTON OR TAB OF THE WINDOW'S TOP ROW: it edits no control of the device.
class WindowChip final : public visage::Frame, public TooltipSource {
public:
	WindowChip(std::string text, const char* tip, std::function<void()> press);
	void draw(visage::Canvas& canvas) override;
	const char* tooltipAt(visage::Point) const override { return why_ != nullptr ? why_ : tip_; }
	void offeredControls(std::vector<Offered>&) const override {}
	/// A TAB is filled while it is the one shown; a plain button never is.
	void setSelected(bool selected);
	[[nodiscard]] bool selected() const noexcept { return selected_; }
	[[nodiscard]] float wantedWidth() const;
	/// GREYED, and saying why, where a press could do nothing (no file dialog here).
	void setUnavailable(const char* why);
	[[nodiscard]] bool available() const noexcept { return why_ == nullptr; }
	void press() const {
		if (available()) {
			press_();
		}
	}

private:
	std::string text_;
	const char* tip_;
	const char* why_ = nullptr;
	std::function<void()> press_;
	bool selected_ = false;
};

class FmSourceExpanded final : public ExpandedView {
public:
	FmSourceExpanded(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier = nullptr);
	FmSourceExpanded(backplane::DeviceHost&, WidgetRegistry&, size_t, Notifier* = nullptr) = delete;
	~FmSourceExpanded() override;

	void draw(visage::Canvas& canvas) override;
	void resized() override { layOut(); }
	[[nodiscard]] visage::Point minimumSize() const override;
	[[nodiscard]] visage::Point maximumSize() const override;
	[[nodiscard]] std::string title() const override { return fx::fmsource::kTraits.name; }
	bool updateContent() override;
	void modulationBound(ModState* mod, EditHistory* history) override;
	void followPlace(PlaceHook hook) override { place_ = std::move(hook); }

	enum class View : uint8_t { AllLayers, EditLayers };
	/// WHICH VIEW IS SHOWN: the one asked for, or All layers where there is no layer to edit.
	[[nodiscard]] View view() const;
	void setView(View v);

	static constexpr float kPad = 14.0f;
	static constexpr float kGap = 10.0f;
	static constexpr float kRowGap = 6.0f; ///< between the rows of one group
	static constexpr float kWidth = 640.0f;
	static constexpr float kTopRow = 18.0f;
	static constexpr float kHero = 190.0f; ///< the picture's least height: what a larger window adds goes to it
	static constexpr float kCaption = 14.0f;
	static constexpr float kRow = 18.0f;
	static constexpr float kCell = Knob::columnHeight(Knob::kEngineRailDiameter);

	//-- test seams --//
	[[nodiscard]] FmSourceCard& bodyForTest() const { return *body_; }
	[[nodiscard]] WindowChip& tabForTest(View v) const { return *tabs_[static_cast<size_t>(v)]; }
	[[nodiscard]] WindowChip& addForTest() const { return *add_; }
	[[nodiscard]] WindowChip& replaceForTest() const { return *replace_; }
	[[nodiscard]] SampleStrip& layerStripForTest() const { return *strip_; }
	[[nodiscard]] std::vector<visage::Bounds> captionsForTest() const;
	[[nodiscard]] visage::Frame& layerWidgetForTest(SampleLayerControl::Field f) const;
	[[nodiscard]] SampleLayerControl& layerControlForTest(SampleLayerControl::Field f) const { return layer(f); }

private:
	struct Caption {
		std::string text;
		float x = 0.0f;
		float y = 0.0f;
	};
	[[nodiscard]] SampleLayerControl& layer(SampleLayerControl::Field f) const { return *layer_[static_cast<size_t>(f)]; }
	[[nodiscard]] bool hasHero() const;
	[[nodiscard]] float groupsHeight() const;
	void layOut();
	void layOutGroups(float y);
	void layOutLayer(float y);
	/// `frame` AT A PLACE, and shown: what the layout does not place is hidden when it is done.
	void put(visage::Frame* frame, float x, float y, float w, float h);
	void addFile();

	backplane::DeviceHost& host_;
	DeviceInstanceId device_;
	EditHistory* history_ = nullptr;
	PlaceHook place_;
	View asked_ = View::AllLayers;
	std::unique_ptr<FmSourceCard> body_;
	std::array<std::unique_ptr<WindowChip>, 2> tabs_;
	std::unique_ptr<WindowChip> add_, replace_;
	std::array<std::unique_ptr<SampleLayerControl>, static_cast<size_t>(SampleLayerControl::Field::kCount)> layer_;
	std::unique_ptr<SampleStrip> strip_; ///< the edited layer's plot
	std::unique_ptr<Knob> level_;
	std::unique_ptr<ValueBox> semitones_, cents_, speed_, loop_;
	std::unique_ptr<SwitchChip> reverse_;
	FileDialog dialog_; ///< the window's own: gone with it
	std::vector<Caption> captions_;
	std::vector<visage::Frame*> placed_;
	bool laying_ = false; ///< the body, given its bounds by the layout, asks for a layout
	float ruleY_ = 0.0f; ///< the line over the bottom strip (0: none)
	/// WHAT THE LAYOUT AND THE LAYER'S CONTROLS LAST SHOWED.
	int laidKind_ = -1;
	int laidLayers_ = -1;
	View laidView_ = View::AllLayers;
	struct Shown {
		int layer = -1;
		uint64_t serial = 0;
		fx::sampler::LayerSettings settings;
		friend bool operator==(const Shown&, const Shown&) = default;
	};
	Shown shown_;
};

} // namespace feathers::ui
