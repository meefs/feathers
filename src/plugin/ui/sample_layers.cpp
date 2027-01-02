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

#include "device/format_value.h"
#include "fx/fmsource/fm_source_types.h"
#include "plugin/ui/stored_edit.h"
#include "plugin/ui/theme.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <utility>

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
	const void* s = storage();
	return s != nullptr ? static_cast<size_t>(fsrc::sampleLayerCount(s)) : 0;
}

std::string SampleLayerList::itemLabel(size_t index) const {
	const void* s = storage();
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
	void* s = storage();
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
		const auto write = [host = roads_.host, device = roads_.device](const Body& body) {
			if (void* to = host->containerSurfaceOf(device); to != nullptr) {
				(void)fsrc::kBodyOps.loadState(to, body.data(), body.size());
				host->bodyEdited(device);
			}
		};
		history->record(std::make_unique<StoredEdit<Body>>(write, std::move(before), bodyOf(s), id == kRemove ? "Remove layer" : "Move layer"));
	}
	roads_.host->bodyEdited(roads_.device);
	roads_.show(std::max(next, 0));
}

namespace {

using Field = SampleLayerControl::Field;
constexpr const char* kLoopNames[] { "Card", "Off", "Forward", "Ping-pong" };
constexpr const char* kSwitchNames[] { "Off", "On" };
constexpr double kNoFade = -11.0; ///< the device's own "none"

const device::ParamDesc& descOf(Field f) {
	using device::Unit;
	static constexpr device::ParamDesc kDescs[] {
		{ .key = "start", .name = "Layer Start", .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = Unit::Percent, .names = {}, .modulatable = false,
		  .tooltip = "Where this layer begins in its file. The card's Start and End are shares of the part between here and End." },
		{ .key = "end", .name = "Layer End", .min = 0.0, .max = 1.0, .def = 1.0, .stepped = false, .unit = Unit::Percent, .names = {}, .modulatable = false,
		  .tooltip = "Where this layer ends in its file. The card's Start and End are shares of the part between Start and here." },
		{ .key = "loop_start", .name = "Layer Loop Start", .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = Unit::Percent, .names = {}, .modulatable = false,
		  .tooltip = "Where this layer's own loop begins, as a share of what plays." },
		{ .key = "loop_end", .name = "Layer Loop End", .min = 0.0, .max = 1.0, .def = 1.0, .stepped = false, .unit = Unit::Percent, .names = {}, .modulatable = false,
		  .tooltip = "Where this layer's own loop turns back, as a share of what plays." },
		{ .key = "fade_in", .name = "Layer Fade In", .min = kNoFade, .max = 1.0, .def = kNoFade, .stepped = false, .unit = Unit::LogSeconds, .names = {}, .modulatable = false,
		  .tooltip = "This layer's own fade in; the card's Fade In is added to it. At its lowest there is none." },
		{ .key = "fade_out", .name = "Layer Fade Out", .min = kNoFade, .max = 1.0, .def = kNoFade, .stepped = false, .unit = Unit::LogSeconds, .names = {}, .modulatable = false,
		  .tooltip = "This layer's own fade out; the card's Fade Out is added to it. At its lowest there is none." },
		{ .key = "level", .name = "Layer Level", .min = -60.0, .max = 24.0, .def = 0.0, .stepped = false, .unit = Unit::Decibel, .names = {}, .modulatable = false,
		  .tooltip = "How loud this layer is against the others. Level on the card turns them all." },
		{ .key = "semitones", .name = "Layer Semitones", .min = -48.0, .max = 48.0, .def = 0.0, .stepped = true, .unit = Unit::Number, .names = {}, .modulatable = false,
		  .tooltip = "This layer's own tune, in semitones, added to the card's pitch.", .centred = true },
		{ .key = "cents", .name = "Layer Cents", .min = -100.0, .max = 100.0, .def = 0.0, .stepped = false, .unit = Unit::Number, .names = {}, .modulatable = false,
		  .tooltip = "This layer's own fine tune, in cents, added to the card's pitch.", .centred = true },
		{ .key = "speed", .name = "Layer Speed", .min = -4.0, .max = 4.0, .def = 1.0, .stepped = false, .unit = Unit::Number, .names = {}, .modulatable = false,
		  .tooltip = "How fast this layer is read: the card's Speed is multiplied by it. Below 0 it reads backwards." },
		{ .key = "loop", .name = "Layer Loop", .min = 0.0, .max = 3.0, .def = 0.0, .stepped = true, .unit = Unit::Choice, .names = kLoopNames, .modulatable = false,
		  .tooltip = "Card: this layer loops as the card says. Off, Forward and Ping-pong give it a loop of its own, its two points on the plot." },
		{ .key = "loop_mode", .name = "Layer Loop Mode", .min = 0.0, .max = 2.0, .def = 0.0, .stepped = true, .unit = Unit::Number, .names = {}, .modulatable = false, .tooltip = "" },
		{ .key = "reverse", .name = "Layer Reverse", .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = Unit::Choice, .names = kSwitchNames, .modulatable = false,
		  .tooltip = "Plays this layer the other way round from the card." },
	};
	static_assert(std::size(kDescs) == static_cast<size_t>(Field::kCount));
	return kDescs[static_cast<size_t>(f)];
}

double fadeShown(float seconds) { return seconds > 0.0f ? std::max(std::log2(static_cast<double>(seconds)), kNoFade) : kNoFade; }
float fadeStored(double shown) { return shown > kNoFade ? static_cast<float>(std::exp2(shown)) : 0.0f; }

double readField(const fx::sampler::LayerSettings& l, Field f) {
	switch (f) {
	case Field::Start: return l.start;
	case Field::End: return l.end;
	case Field::LoopStart: return l.loopStart;
	case Field::LoopEnd: return l.loopEnd;
	case Field::FadeIn: return fadeShown(l.fadeIn);
	case Field::FadeOut: return fadeShown(l.fadeOut);
	case Field::Level: return l.gainDb;
	case Field::Semitones: return l.semitones;
	case Field::Cents: return l.cents;
	case Field::Speed: return l.speed;
	case Field::Loop: return l.loop + 1;
	case Field::LoopMode: return std::max(l.loop, 0);
	case Field::Reverse: return l.reverse ? 1.0 : 0.0;
	case Field::kCount: break;
	}
	return 0.0;
}

void writeField(fx::sampler::LayerSettings& l, Field f, double v) {
	const auto x = static_cast<float>(v);
	switch (f) {
	case Field::Start: l.start = x; break;
	case Field::End: l.end = x; break;
	case Field::LoopStart: l.loopStart = x; break;
	case Field::LoopEnd: l.loopEnd = x; break;
	case Field::FadeIn: l.fadeIn = fadeStored(v); break;
	case Field::FadeOut: l.fadeOut = fadeStored(v); break;
	case Field::Level: l.gainDb = x; break;
	case Field::Semitones: l.semitones = x; break;
	case Field::Cents: l.cents = x; break;
	case Field::Speed: l.speed = x; break;
	case Field::Loop: l.loop = static_cast<int>(std::lround(v)) - 1; break;
	case Field::Reverse: l.reverse = v >= 0.5; break;
	case Field::LoopMode:
	case Field::kCount: break; // read only
	}
}

} // namespace

const device::ParamDesc& SampleLayerControl::desc() const { return descOf(field_); }

double SampleLayerControl::value() const {
	const void* s = roads_.host->containerSurfaceOf(roads_.device);
	const int at = held_ >= 0 ? held_ : roads_.layer();
	return s != nullptr && at >= 0 && at < fsrc::sampleLayerCount(s) ? readField(fsrc::sampleLayerSettings(s, at), field_) : desc().def;
}

void SampleLayerControl::setValue(double value) {
	void* s = roads_.host->containerSurfaceOf(roads_.device);
	const int at = held_ >= 0 ? held_ : roads_.layer();
	if (s == nullptr || at < 0 || at >= fsrc::sampleLayerCount(s) || !std::isfinite(value)) {
		return;
	}
	const fx::sampler::LayerSettings was = fsrc::sampleLayerSettings(s, at);
	fx::sampler::LayerSettings now = was;
	writeField(now, field_, std::clamp(value, desc().min, desc().max));
	if (now != was && fsrc::setSampleLayerSettings(s, at, now)) {
		roads_.host->bodyEdited(roads_.device);
	}
}

device::ModDisplay SampleLayerControl::display() const {
	device::ModDisplay out; // no destination
	out.base = value();
	out.modulated = out.base;
	return out;
}

std::string SampleLayerControl::text() const {
	if ((field_ == Field::FadeIn || field_ == Field::FadeOut) && value() <= kNoFade) {
		return "none";
	}
	return device::formatValue(desc(), value());
}

void SampleLayerControl::beginGesture() {
	const void* s = roads_.host->containerSurfaceOf(roads_.device);
	held_ = roads_.layer();
	before_ = s != nullptr && held_ >= 0 && held_ < fsrc::sampleLayerCount(s) ? fsrc::sampleLayerSettings(s, held_) : fx::sampler::LayerSettings {};
}

void SampleLayerControl::endGesture() {
	const int at = std::exchange(held_, -1);
	const void* s = roads_.host->containerSurfaceOf(roads_.device);
	EditHistory* history = recordsInto();
	if (s == nullptr || history == nullptr || at < 0 || at >= fsrc::sampleLayerCount(s)) {
		return;
	}
	if (const fx::sampler::LayerSettings now = fsrc::sampleLayerSettings(s, at); now != before_) {
		// BY PLACE: the history runs back through every move and removal in order, so the layer stands there again when this step is walked.
		const auto write = [host = roads_.host, device = roads_.device, at](const fx::sampler::LayerSettings& l) {
			if (void* to = host->containerSurfaceOf(device); to != nullptr && fsrc::setSampleLayerSettings(to, at, l)) {
				host->bodyEdited(device);
			}
		};
		history->record(std::make_unique<StoredEdit<fx::sampler::LayerSettings>>(write, before_, now, "Set layer"));
	}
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
