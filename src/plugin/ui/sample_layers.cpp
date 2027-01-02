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

#include "plugin/ui/sample_layers.h"

#include "fx/fmsource/fm_source_types.h"
#include "plugin/ui/stored_edit.h"
#include "plugin/ui/theme.h"

#include <algorithm>
#include <memory>

namespace feathers::ui {

namespace fsrc = ::feathers::fx::fmsource;

namespace {

using Body = std::vector<uint8_t>;
/// THE OSCILLATOR'S BODY, which holds every layer with its file and settings: what an edit of them goes back to.
Body bodyOf(const void* storage) {
	Body out;
	const device::ByteSink sink { &out, [](void* ctx, const uint8_t* data, size_t bytes) {
		                             auto* to = static_cast<Body*>(ctx);
		                             to->insert(to->end(), data, data + bytes);
	                             } };
	return fsrc::kBodyOps.saveState(storage, sink) ? out : Body {};
}
constexpr float kPad = 4.0f;
constexpr float kCaret = 9.0f; ///< the room the caret takes at the name's end

} // namespace

std::string cutFromStart(const std::string& text, const visage::Font& face, float room) {
	if (textWidth(text, face) <= room) {
		return text;
	}
	for (size_t from = 1; from < text.size(); ++from) {
		if ((static_cast<unsigned char>(text[from]) & 0xC0) == 0x80) {
			continue; // inside a character
		}
		const std::string cut = "..." + text.substr(from);
		if (textWidth(cut, face) <= room) {
			return cut;
		}
	}
	return textWidth("...", face) <= room ? "..." : std::string {};
}

size_t SampleLayerList::itemCount() const {
	const void* s = roads_.storage();
	return s != nullptr ? static_cast<size_t>(fsrc::sampleLayerCount(s)) : 0;
}

std::string SampleLayerList::itemLabel(size_t index) const {
	const void* s = roads_.storage();
	if (s == nullptr) {
		return {};
	}
	const int at = static_cast<int>(index);
	std::string name = fsrc::sampleName(s, at);
	if (!fsrc::sampleUnavailableReason(s, at).empty()) {
		name += " (missing)";
	}
	return std::to_string(index + 1) + "  " + name;
}

int SampleLayerList::currentItem() const { return itemCount() > 0 ? roads_.shown() : -1; }

bool SampleLayerList::selectItem(size_t index) {
	roads_.show(static_cast<int>(index));
	return true;
}

std::vector<ItemAction> SampleLayerList::itemActions() const {
	const int at = currentItem();
	const int count = static_cast<int>(itemCount());
	if (at < 0) {
		return {};
	}
	const std::string which = " layer " + std::to_string(at + 1);
	return { { kMoveUp, "Move" + which + " up", at > 0 }, { kMoveDown, "Move" + which + " down", at + 1 < count }, { kRemove, "Remove" + which, true, {}, true } };
}

void SampleLayerList::itemAct(int id) {
	void* s = roads_.storage();
	const int at = currentItem();
	if (s == nullptr || at < 0) {
		return;
	}
	Body before = bodyOf(s);
	int next = at;
	bool did = false;
	if (id == kRemove) {
		did = fsrc::removeSampleLayer(s, at);
		next = std::min(at, fsrc::sampleLayerCount(s) - 1);
	}
	else if (id == kMoveUp || id == kMoveDown) {
		next = id == kMoveUp ? at - 1 : at + 1;
		did = fsrc::moveSampleLayer(s, at, next);
	}
	if (!did) {
		return;
	}
	if (EditHistory* history = roads_.history(); history != nullptr && !before.empty()) {
		const auto write = [storage = roads_.storage, edited = roads_.edited](const Body& body) {
			if (void* to = storage(); to != nullptr) {
				(void)fsrc::kBodyOps.loadState(to, body.data(), body.size());
				edited();
			}
		};
		history->record(std::make_unique<StoredEdit<Body>>(write, std::move(before), bodyOf(s), id == kRemove ? "Remove layer" : "Move layer"));
	}
	roads_.show(std::max(next, 0));
	roads_.edited();
}

SampleLayerStepper::SampleLayerStepper(SampleLayerList& list) : ItemStepper(list, Style { kHeight, 0.0f, kArrowWidth }) { installTooltipHover(*this, *this); }

std::string SampleLayerStepper::label() const {
	const int at = source().currentItem();
	return at >= 0 ? source().itemLabel(static_cast<size_t>(at)) : std::string {};
}

float SampleLayerStepper::wantedWidth() const { return textWidth(label(), font(kKnobReadoutSize)) + 2.0f * (kArrowWidth + kPad) + kCaret; }

std::string SampleLayerStepper::shownForTest() const {
	const visage::Font& face = font(kKnobReadoutSize);
	const float room = std::max(0.0f, nameBounds().width() - 2.0f * kPad - kCaret);
	const std::string whole = label();
	if (textWidth(whole, face) <= room) {
		return whole;
	}
	const size_t name = whole.find("  ") + 2;
	const std::string number = whole.substr(0, name);
	return number + cutFromStart(whole.substr(name), face, room - textWidth(number, face));
}

void SampleLayerStepper::dragFilesEnter(const std::vector<std::string>& paths) {
	if (surface_ != nullptr) {
		setVisible(false); // until the drag is over (its card shows it again)
		surface_->dragFilesEnter(paths);
	}
}

void SampleLayerStepper::dragFilesExit() {
	if (surface_ != nullptr) {
		surface_->dragFilesExit();
	}
}

void SampleLayerStepper::dropFiles(const std::vector<std::string>& paths) {
	if (surface_ != nullptr) {
		surface_->dropFiles(paths);
	}
}

const char* SampleLayerStepper::tooltipAt(visage::Point at) const {
	if (hitsPrev(at)) {
		return "Show the layer before this one";
	}
	if (hitsNext(at)) {
		return "Show the layer after this one";
	}
	tip_ = "The layer shown, to look at or load into; Layer picks what plays. " + label();
	return tip_.c_str();
}

void SampleLayerStepper::draw(visage::Canvas& canvas) {
	// ON A BACKING OF ITS OWN, so it reads over the wave under it.
	canvas.setColor(withAlpha(kVoid, 0.8f));
	canvas.roundedRectangle(0.0f, 0.0f, width(), height(), 3.0f);
	const visage::Bounds name = nameBounds();
	canvas.setColor(kLine);
	canvas.roundedRectangleBorder(name.x(), name.y(), name.width(), name.height(), 2.0f, 1.0f);
	// THE ARROWS IN STROKES: as characters they can come from a picture font.
	const float middle = name.y() + name.height() * 0.5f;
	canvas.setColor(kMuted);
	for (const float side : { -1.0f, 1.0f }) {
		const float tip = (side < 0.0f ? kArrowWidth * 0.5f : width() - kArrowWidth * 0.5f) + side * 1.5f;
		canvas.segment(tip, middle, tip - side * 3.0f, middle - 3.5f, 1.25f, true);
		canvas.segment(tip, middle, tip - side * 3.0f, middle + 3.5f, 1.25f, true);
	}
	canvas.setColor(kInk);
	canvas.text(shownForTest(), font(kKnobReadoutSize), visage::Font::kLeft, name.x() + kPad, name.y(), std::max(0.0f, name.width() - 2.0f * kPad - kCaret), name.height());
	// THE CARET: it opens a list.
	const float x = name.x() + name.width() - kPad - 5.0f;
	const float y = name.y() + name.height() * 0.5f - 1.0f;
	canvas.setColor(kMuted);
	canvas.segment(x, y, x + 2.5f, y + 2.5f, 1.0f, true);
	canvas.segment(x + 2.5f, y + 2.5f, x + 5.0f, y, 1.0f, true);
}

} // namespace feathers::ui
