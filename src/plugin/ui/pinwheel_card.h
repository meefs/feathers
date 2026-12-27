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

#include "backplane/device_host.h"
#include "fx/pinwheel/pinwheel_types.h"
#include "plugin/ui/controls.h"
#include "plugin/ui/device_control.h"
#include "plugin/ui/fader_pill.h"
#include "plugin/ui/fx_card.h"
#include "plugin/ui/knob.h"
#include "plugin/ui/mode_value_cell.h"
#include "plugin/ui/pinwheel_view.h"
#include "plugin/ui/switch_chip.h"
#include "plugin/ui/trig_pad.h"
#include "plugin/ui/value_box.h"
#include "plugin/ui/widget_registry.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// PINWHEEL'S CARD — the square flower is the hero, a column of the main controls beside it (round 3, approved
// 2026-12-25 after `docs/design/device-ui.md`).
//
//   ┌──────────────┐ [ Top ]          rotor 1's fastest turn
//   │   the flower │ [Drive]          rotor 1 motored to its Top (where the column fits it)
//   │   (square)   │  (◉)             the Trig, a gust on demand
//   │              │ [Hits ]          what gusts it
//   └──────────────┘ [Notes]
//                    [BRAKE]          the master Brake
//   (◦)Wind (◦)Depth (◦)Governor·Steps (◦)Mix·Dub   the overall Depth; rotor 1's Governor, its Steps the name chip
//   [1] [Petals] [Symmetry ▾ coord]                  rotor 1's On, Petals and Symmetry (the house mode cell)
//   Edge ▭▭▭▭▭▭▭▭▭▭▭▭▭▭▭                              rotor 1's Edge
//   [1]     [2]    [3]                               the outputs' foot, two rows of three, each rotor's in its colour
//   [Crown] [Spin] [Speed]
//
// THE CARD IS NARROWER THAN IT IS TALL, so the square's side is the body's width less the column; the rows below take
// the height it leaves. Rotor 1's controls are framed in its colour (`tokens::kSpin1`). Rotors 2 and 3 are the
// window's, but their Widths are still their rings' handles here.
//
// GREYED, each because a control on this face wakes it: rotor 1's petal controls while it is off (its "1" chip); its
// law (Top, Drive, Governor) while nothing hears it (`pinwheelLawHeard`); Steps with the Governor at 0.

namespace feathers::ui {

class PinwheelCard final : public FxCard {
public:
	PinwheelCard(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier = nullptr);
	PinwheelCard(backplane::DeviceHost&, WidgetRegistry&, size_t, Notifier* = nullptr) = delete;

	void drawContent(visage::Canvas& canvas) override;
	void drawHeadExtras(visage::Canvas& canvas) override;
	bool headEnabled() const override;
	void resized() override;
	float laneHeightAt(float cardWidth) const override;
	float laneExtent(float cross) const override;
	void setModulation(ModState* mod, EditHistory* history) override;
	void foldedChanged() override;
	bool updateContent() override;

	const device::Descriptor* descriptor() const override { return &fx::pinwheel::kDescriptor; }
	const backplane::DeviceHost* deviceHost() const override { return &host_; }
	DeviceInstanceId device() const override { return device_; }

	static constexpr float kPad = 8.0f;
	static constexpr float kRowGap = 6.0f;
	static constexpr float kStackGap = 4.0f;
	static constexpr float kColumnGap = 3.0f; ///< the column's: six controls in the square's height
	static constexpr float kKnobDiameter = 30.0f;
	static constexpr float kCellHeight = Knob::columnHeight(kKnobDiameter);
	static constexpr float kColumnWidth = 44.0f;
	static constexpr float kPillHeight = 18.0f;
	static constexpr size_t kCells = 4;

	/// THE ROTOR TABS, at the left of the bottom row, the shown rotor's Edge pill beside them: there they cost the flower
	/// nothing (at the top they took 24 px of it, under its floor, and pushed Drive out of its column).
	static constexpr float kTabsWidth = 72.0f;

	[[nodiscard]] static float openHeight() { return kCardUnitHeight; }
	[[nodiscard]] static constexpr float foldedHeight() { return kSlotHeadHeight; }

	//-- test seams ---------------------------------------------------------------------------------//
	/// THE WIDGET A CONTROL IS ON (every rotor's Width: the picture; the Symmetry coordinates: their boxes in the cell).
	/// The widget control `p` is on (every rotor's Width: the picture; a rotor's own controls: its tab's widget, shown or
	/// not; the Symmetry coordinates: their boxes in its cell).
	[[nodiscard]] visage::Frame* widgetForTest(fx::pinwheel::Param p) const;
	[[nodiscard]] PinwheelView* viewForTest() const { return view_.get(); }
	[[nodiscard]] ModeValueCell* symForTest() const { return rotors_[static_cast<size_t>(shown_)].sym.get(); }
	/// THE ROTOR TABS: which rotor's controls the rotor block shows (view state, not sound: stored nowhere), and the tabs.
	[[nodiscard]] int shownRotor() const noexcept { return shown_; }
	void showRotor(int rotor);
	[[nodiscard]] SegmentedControl* tabsForTest() const { return tabs_.get(); }

private:
	/// THE TABS' CONTROL — a view choice the card owns (Stereo Tool's and Twinfield's pattern): not a param, stored nowhere,
	/// nothing routes to it. Writes go to `showRotor`.
	class RotorChoice final : public device::Modulatable {
	public:
		explicit RotorChoice(PinwheelCard& card) : card_(card) {}
		const device::ParamDesc& desc() const override;
		double value() const override { return static_cast<double>(card_.shown_); }
		void setValue(double value) override;
		device::ModDisplay display() const override { return {}; }
		void setAmount(float) override {}
		void beginGesture() override {}
		void endGesture() override {}
		std::string text() const override;

	private:
		PinwheelCard& card_;
	};
	/// ONE ROTOR's CONTROLS, built once and bound to that rotor's params for good (the LFO card's tabs: the shown set in
	/// the cells, the others hidden, never re-pointed), so each drives, is modulated and greys as its own rotor.
	struct RotorSet {
		std::unique_ptr<ValueBox> top;
		std::unique_ptr<SwitchChip> drive;
		std::unique_ptr<Knob> governor;
		std::unique_ptr<SwitchChip> on;
		std::unique_ptr<ValueBox> petals;
		std::unique_ptr<ModeValueCell> sym;
		std::unique_ptr<FaderPill> edge;
		// (ROTORS 2 AND 3's CLUTCH AND RATIO ARE THE WINDOW's: on the card they would cost the flower its floor.)
		std::unique_ptr<SwitchChip> steps; ///< the governor's name chip (its child): after it, so it goes first
	};

	device::Modulatable* enableModulatable() override;
	[[nodiscard]] DeviceControl& control(fx::pinwheel::Param p) const;
	void layOut();
	void refreshGreys();
	/// WHERE TAB k's COLOUR BAR IS DRAWN, under its segment.
	[[nodiscard]] visage::Bounds tabBar(int rotor) const;

	backplane::DeviceHost& host_;
	DeviceInstanceId device_ = kNoInstance;
	Notifier* notifier_ = nullptr;

	mutable std::vector<std::unique_ptr<DeviceControl>> controls_;
	std::unique_ptr<PinwheelView> view_;
	int shown_ = 0;
	RotorChoice choice_ { *this };
	std::unique_ptr<SegmentedControl> tabs_;
	std::array<RotorSet, fx::pinwheel::kRotors> rotors_;
	std::unique_ptr<TrigPad> trig_;
	std::unique_ptr<SwitchChip> hits_;
	std::unique_ptr<SwitchChip> notes_;
	std::unique_ptr<SwitchChip> brake_;
	std::unique_ptr<Knob> wind_;
	std::unique_ptr<Knob> depth_;
	std::unique_ptr<Knob> mix_;
	// THE NAME CHIP, the knob's child: declared after it, so it goes first.
	std::unique_ptr<SwitchChip> dub_;
	ModState* mod_ = nullptr;
	EditHistory* history_ = nullptr;
};

//-- what is heard, shared by the card and the window (the honesty rule, read from the engine) ----------------------//
/// THE TRIG PAD's FIRE COUNT for a Pinwheel: every gust the engine counts (`pinwheel::Reading::GustSeq`).
[[nodiscard]] bool pinwheelGustFires(const backplane::DeviceHost& host, DeviceInstanceId id, uint32_t& fires);
/// WHETHER ROTOR k IS ON.
[[nodiscard]] bool pinwheelRotorOn(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor);
/// WHETHER ROTOR k's OWN LAW IS HEARD (its Mass, Drag, Top, Track, Drive, Governor): rotor 2 or 3 while it is on and its
/// Clutch below 100%; rotor 1 while it is on, or Doppler follows it, or a rotor that is on is clutched to it at all.
[[nodiscard]] bool pinwheelLawHeard(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor);
/// WHETHER ROTOR k's RATIO IS HEARD: rotor 2 or 3, on, its Clutch above 0.
[[nodiscard]] bool pinwheelRatioHeard(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor);
/// WHETHER ROTOR k's STEPS IS HEARD: its law heard and its Governor up.
[[nodiscard]] bool pinwheelStepsHeard(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor);
/// WHETHER THE CLOCK BOX IS HEARD: while the Clock feed gusts, or some rotor's Governor holds it to the one Clock rate.
[[nodiscard]] bool pinwheelClockHeard(const backplane::DeviceHost& host, DeviceInstanceId id);
/// WHETHER AN EFFECT's KNOBS ARE HEARD: some rotor routed to it is on (its chips and the On chips wake them).
[[nodiscard]] bool pinwheelEffectHeard(const backplane::DeviceHost& host, DeviceInstanceId id, fx::pinwheel::Effect effect);
/// A PITCH AS A NOTE NAME AND CENTS, "A2 +3¢" (A4 = 440 Hz); "—" for none.
[[nodiscard]] std::string pinwheelNoteNameOf(double hz);
/// WHETHER THE FILTER IS ON: its Type not Off (a static filter, routed or not).
[[nodiscard]] bool pinwheelFilterOn(const backplane::DeviceHost& host, DeviceInstanceId id);
/// THE THREE RINGS' WIDTH CONTROLS, for the picture's handles.
[[nodiscard]] std::array<device::Modulatable*, fx::pinwheel::kRotors>
pinwheelWidths(const std::function<DeviceControl&(fx::pinwheel::Param)>& control);
/// ROTOR k's SYMMETRY: the house mode cell over its zone, a box per zone's coordinate.
[[nodiscard]] std::unique_ptr<ModeValueCell> pinwheelSymCell(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor,
                                                             const std::function<DeviceControl&(fx::pinwheel::Param)>& control,
                                                             float faceDiameter);

} // namespace feathers::ui
