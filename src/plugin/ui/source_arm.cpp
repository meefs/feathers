/*
 * Copyright © 2026 Owlet Records
 *
 * This file is part of Feathers.
 *
 * Feathers is free software: you can redistribute it and/or modify it under the terms of the GNU
 * General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * Feathers is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even
 * the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General
 * Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with Feathers. If not, see
 * <https://www.gnu.org/licenses/>.
 */

#include "plugin/ui/source_arm.h"

#include <algorithm>

#include "plugin/ui/theme.h"

namespace feathers::ui {

namespace {
constexpr float kLabelGap = 4.0f;

} // namespace

SourceArm::SourceArm(ModState& mod, device::Source source, std::string label)
    : mod_(mod), fixedSource_(source), label_(std::move(label)) {
	onMouseDown() = [this](const visage::MouseEvent&) {
		// THE HOST FIRST — see `onPressed`. A press on the chip is a press on the card it sits on.
		if (onPressed) {
			onPressed();
		}
		// STICKY AND EXCLUSIVE — the mock's rule: *"mapping stays STICKY — route several in one
		// session"*. Pressing the armed arm disarms; pressing another moves the focus and stays armed,
		// so a hand can route from one source to several controls without re-arming between them.
		//
		// ASKED, NOT REMEMBERED — see `source()`. Both reads in this lambda are the same call, so a
		// press cannot compare one moment's source against another's.
		// `this->` BECAUSE THE CONSTRUCTOR'S PARAMETER IS ALSO CALLED `source`, and unqualified it
		// would name that copy — the exact staleness this call exists to end, reintroduced by a
		// shadow. The compiler caught it; the qualification is what keeps it caught.
		const device::Source now = this->source();
		if (mod_.armed() && mod_.source() == now) {
			mod_.arm(false);
			return;
		}
		mod_.focus(now);
		mod_.arm(true);
	};
	// THE ARROW REDRAWS WHEN THE FOCUS MOVES, or arming one would leave the last one still lit.
	watch_ = mod_.watch(this);
}

SourceArm::~SourceArm() {
	// **WHOEVER REGISTERS, UNREGISTERS.** The watcher list holds raw frame pointers and `notify()`
	// walks them; an arm that died while still on it is the crash once hit on the arrow. Its own
	// destructor is the only place that cannot be forgotten by a distant owner.
	// (the token releases this now — see `ui::Watch`)
}

float SourceArm::widthFor(const std::string& label) {
	const float glyph = kArmArrowSize + 6.0f;
	if (label.empty()) {
		return glyph;
	}
	return SourceArm::kChipInset + glyph + kLabelGap + trackedWidth(font(kKnobLabelSize), label, kKnobLabelTracking)
	       + SourceArm::kChipInset;
}

float SourceArm::preferredWidth() const { return widthFor(label_); }

visage::Bounds SourceArm::glyphBounds() const {
	const float glyph = kArmArrowSize + 6.0f;
	const float top = y() + (static_cast<float>(height()) - glyph) * 0.5f;
	if (label_.empty()) {
		return { x() + (static_cast<float>(width()) - glyph) * 0.5f, top, glyph, glyph };
	}
	return { x() + SourceArm::kChipInset, top, glyph, glyph };
}

void SourceArm::draw(visage::Canvas& canvas) {
	const bool lit = mod_.armed() && mod_.source() == source();

	// A BORDERED CHIP WHEN IT CARRIES A NAME, a bare glyph when it does not. The border is what says
	// the word and the arrow are ONE button; an arrow floating beside a word reads as a caption.
	// **A GRID CELL THAT PRINTS ITS SHORT NAME (`setCaption`) IS LAID OUT COMPACT AND CENTRED** (`contentLayout`).
	const ContentLayout layout = contentLayout();
	const float glyph = layout.glyph;
	const float gap = layout.gap;
	const float inset = layout.inset;
	const std::string shown = shownText();
	float cx = static_cast<float>(width()) * 0.5f;
	if (!label_.empty()) {
		canvas.setColor(withAlpha(lit ? kModulation : (hue_ != 0 ? hue_ : kLine), lit ? 0.95f : 0.75f));
		canvas.roundedRectangleBorder(0.0f, 1.0f, static_cast<float>(width()),
		                              static_cast<float>(height()) - 2.0f, kCardCorner, 1.0f);
		cx = inset + glyph * 0.5f;
	}

	// THE SAME MARK FEATHERS USES, from the floor rather than redrawn here — `drawArmArrow` replaced
	// three divergent copies and a fourth of mine, and is why the two hosts cannot drift again.
	canvas.setColor(lit ? kModulation : kMuted);
	drawArmArrow(canvas, cx, static_cast<float>(height()) * 0.5f, kArmArrowSize);

	if (!label_.empty()) {
		// **A CHIP NARROWER THAN ITS NAME PRINTS THE NAME'S LAST WORD** — "Mod 3" as "3" in a grid cell
		// (`Traits::outputGridColumns`). A flowed chip is always as wide as its name, so this never fires there.
		canvas.setColor(lit ? kModulation : (hue_ != 0 ? hue_ : kMuted));
		drawTracked(canvas, shown.c_str(), font(kKnobLabelSize), kKnobLabelTracking,
		            inset + glyph + gap, 0.0f, static_cast<float>(height()));
	}
}

namespace {
/// EVERY DECLARED OUTPUT'S CHIP WIDTH, IN ORDER — through `widthFor`, so what is reserved and what is
/// drawn are one measurement of one font. A device that names an output nothing still gets a chip
/// wide enough for the arrow, which is what `widthFor("")` answers.
///
/// **A LABEL, WHERE THE HOST HANDS ONE, IN PLACE OF THE DECLARED NAME** — the chip prints what this
/// instance calls the output (`SourceArm`'s label), so the width reserved for it must be that word's.
std::vector<float> chipWidthsOf(const device::Descriptor& desc, std::span<const std::string> labels, uint64_t shown) {
	std::vector<float> widths;
	widths.reserve(desc.outputCount());
	for (size_t i = 0; i < desc.outputs.size(); ++i) {
		if (i < 64 && ((shown >> i) & 1u) == 0u) {
			widths.push_back(0.0f); // HIDDEN: no room, an empty rectangle
			continue;
		}
		const char* declared = desc.outputs[i].name;
		widths.push_back(SourceArm::widthFor(i < labels.size() ? labels[i]
		                                                       : std::string(declared != nullptr ? declared : "")));
	}
	return widths;
}
/// **THE GRID ROAD (`Traits::outputGridColumns`)** — equal cells, `columns` to a row, in declared order. The same
/// padding the flow uses at the strip's two ends and between chips, so a grid card's foot lines up with every other
/// card's. Counting and placing are one walk here too: rows are `ceil(n / columns)`, and a cell is shown when its ROW
/// band fits the strip (the flow's DOWN test) and it has any width at all.
///
/// **A GRID WHOSE CELL CANNOT HOLD THE ARROW BREAKS INTO MORE ROWS.** Six cells to a row on a narrow lane are each
/// narrower than the arrow a chip is, and a cell that narrow is not laid out at all: every output of the device lost
/// its arm. So the columns are the declared ones while a cell holds the arrow, and half as many (rounded up), again
/// and again, while it does not. `stripWidth` is the strip's; none (0, a card not laid out yet) is the declared grid.
size_t outputGridColumnsAt(size_t columns, float stripWidth) {
	if (stripWidth <= 0.0f) {
		return columns;
	}
	const float usable = std::max(0.0f, stripWidth - 2.0f * kCardOutputChipPadX);
	while (columns > 1) {
		const float cols = static_cast<float>(columns);
		if ((usable - (cols - 1.0f) * kCardOutputChipGap) / cols >= SourceArm::widthFor("")) {
			break;
		}
		columns = (columns + 1) / 2;
	}
	return columns;
}

/// `rowsWidth` is the strip's width when only the rows are asked for (`out` null), where there is no strip to read it from.
size_t layoutOutputGrid(size_t count, size_t declaredColumns, visage::Bounds strip, std::vector<visage::Bounds>* out,
                        float rowsWidth = 0.0f) {
	if (out != nullptr) {
		out->clear();
	}
	if (count == 0 || declaredColumns == 0) {
		return 0;
	}
	const size_t columns = outputGridColumnsAt(declaredColumns, out != nullptr ? strip.width() : rowsWidth);
	const size_t rows = (count + columns - 1) / columns;
	if (out == nullptr) {
		return rows;
	}
	const float usable = std::max(0.0f, strip.width() - 2.0f * kCardOutputChipPadX);
	const float cols = static_cast<float>(columns);
	const float cell = std::max(0.0f, (usable - (cols - 1.0f) * kCardOutputChipGap) / cols);
	out->reserve(count);
	for (size_t i = 0; i < count; ++i) {
		const size_t row = i / columns;
		const size_t col = i % columns;
		const bool fitsDown = static_cast<float>(row + 1) * kCardOutputStripHeight <= strip.height() + 0.01f;
		if (!fitsDown || cell < SourceArm::widthFor("")) {
			out->push_back({});
			continue;
		}
		const float top = strip.y() + static_cast<float>(row) * kCardOutputStripHeight;
		out->push_back({ strip.x() + kCardOutputChipPadX + static_cast<float>(col) * (cell + kCardOutputChipGap),
		                 top + (kCardOutputStripHeight - SourceArm::kHeight) * 0.5f, cell, SourceArm::kHeight });
	}
	return rows;
}
} // namespace

SourceArm::ContentLayout SourceArm::contentLayout() const {
	// A GRID CELL THAT PRINTS ITS SHORT NAME: the full chip's inset and arrow box cost more than a quarter-card cell has (the "M4" ran over the
	// border), so the arrow box is smaller, the gap tighter, and the pair sits in the middle of the cell.
	ContentLayout out;
	const bool compact = !label_.empty() && !caption_.empty() && static_cast<float>(width()) < widthFor(label_);
	out.glyph = compact ? kArmArrowSize + 2.0f : kArmArrowSize + 6.0f;
	out.gap = compact ? 3.0f : kLabelGap;
	out.inset = SourceArm::kChipInset;
	out.textWidth = label_.empty() ? 0.0f : trackedWidth(font(kKnobLabelSize), shownText(), kKnobLabelTracking);
	if (compact) {
		out.inset = std::max(3.0f, (static_cast<float>(width()) - (out.glyph + out.gap + out.textWidth)) * 0.5f);
	}
	out.right = out.inset + out.glyph + out.gap + out.textWidth;
	return out;
}

std::string SourceArm::shownText() const {
	std::string shown = label_;
	if (static_cast<float>(width()) < widthFor(label_)) {
		if (!caption_.empty()) {
			return caption_;
		}
		if (const size_t space = label_.find_last_of(' '); space != std::string::npos) {
			shown = label_.substr(space + 1);
		}
	}
	return shown;
}

void dressOutputChip(SourceArm& arm, const device::Descriptor* desc, size_t output, const std::string& label) {
	if (desc != nullptr && output < desc->outputs.size()) {
		arm.setHue(desc->outputs[output].hue); // the output's own colour, where its device gives one
	}
	if (desc == nullptr || desc->traits.outputGridColumns == 0 || output >= desc->outputs.size()
	    || desc->outputs[output].shortName == nullptr) {
		return;
	}
	arm.setCaption(desc->outputs[output].shortName);
	arm.setTooltip(label);
}

size_t outputChipRowsFor(const device::Descriptor& desc, float stripWidth, std::span<const std::string> labels,
                         uint64_t shown) {
	if (desc.traits.outputGridColumns > 0) {
		return layoutOutputGrid(desc.outputCount(), desc.traits.outputGridColumns, {}, nullptr, stripWidth);
	}
	const std::vector<float> widths = chipWidthsOf(desc, labels, shown);
	return outputChipRows(widths, stripWidth);
}

std::vector<visage::Bounds> outputChipBoundsFor(const device::Descriptor& desc, visage::Bounds strip,
                                                std::span<const std::string> labels, uint64_t shown) {
	std::vector<visage::Bounds> out;
	if (desc.traits.outputGridColumns > 0) {
		layoutOutputGrid(desc.outputCount(), desc.traits.outputGridColumns, strip, &out);
		return out;
	}
	const std::vector<float> widths = chipWidthsOf(desc, labels, shown);
	layoutOutputChips(widths, strip, SourceArm::kHeight, &out);
	return out;
}

} // namespace feathers::ui
