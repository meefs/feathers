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


#include "plugin/ui/fm_source_expanded.h"

#include "device/utf8_path.h"
#include "plugin/ui/menu_anchor.h"
#include "plugin/ui/notify_tray.h"
#include "plugin/ui/sampler_card.h"
#include "plugin/ui/tab_chip.h"
#include "plugin/ui/theme.h"

#include <algorithm>
#include <cmath>

namespace feathers::ui {

namespace fsrc = ::feathers::fx::fmsource;
using Field = SampleLayerControl::Field;

namespace {
constexpr int kNoise = static_cast<int>(fsrc::Kind::Noise);
constexpr int kSub = static_cast<int>(fsrc::Kind::Sub);
constexpr int kTable = static_cast<int>(fsrc::Kind::Wavetable);
constexpr int kSample = static_cast<int>(fsrc::Kind::Sample);
} // namespace

//--------------------------------------------------------------------------------------------------//
// THE TOP ROW'S BUTTONS                                                                            //
//--------------------------------------------------------------------------------------------------//

WindowChip::WindowChip(std::string text, const char* tip, std::function<void()> press) : text_(std::move(text)), tip_(tip), press_(std::move(press)) {
	onMouseDown() = [this](const visage::MouseEvent& e) {
		if (!e.shouldTriggerPopup()) {
			this->press();
		}
	};
	installTooltipHover(*this, *this);
}

void WindowChip::setSelected(bool selected) {
	if (selected != selected_) {
		selected_ = selected;
		redraw();
	}
}

void WindowChip::setUnavailable(const char* why) {
	if (why != why_) {
		why_ = why;
		redraw();
	}
}

float WindowChip::wantedWidth() const { return std::ceil(trackedWidth(font(kControlSize), text_, kControlTracking)) + 16.0f; }

void WindowChip::draw(visage::Canvas& canvas) {
	drawTabChip(canvas, { 0.0f, 0.0f, width(), height() }, text_, selected_);
	if (!available()) {
		canvas.setColor(kDisabledVeil);
		canvas.roundedRectangle(0.0f, 0.0f, width(), height(), 3.0f);
	}
}

//--------------------------------------------------------------------------------------------------//
// THE WINDOW                                                                                       //
//--------------------------------------------------------------------------------------------------//

FmSourceExpanded::FmSourceExpanded(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier) : host_(host), device_(id) {
	body_ = std::make_unique<FmSourceCard>(host, registry, id, notifier, FmSourceCard::Form::Window);
	body_->windowLayout_ = [this] { layOut(); };
	addChild(body_.get());
	if (body_->layerStepper_ != nullptr) {
		body_->layerStepper_->setDropSurface(nullptr); // it stands in the top row here, over nothing
	}
	tabs_[0] = std::make_unique<WindowChip>("All layers", "The controls that apply on top of every layer", [this] { setView(View::AllLayers); });
	tabs_[1] = std::make_unique<WindowChip>("Edit layers", "The settings of one layer: its own, under the ones for all layers", [this] { setView(View::EditLayers); });
	add_ = std::make_unique<WindowChip>("+ Add", "Add a file as a new layer (or drop one on the plot's New layer)", [this] { addFile(); });
	replace_ = std::make_unique<WindowChip>("Replace", "Load another file into this layer; its settings stay", [this] { body_->chooseSample(); });
	for (visage::Frame* f : { static_cast<visage::Frame*>(tabs_[0].get()), static_cast<visage::Frame*>(tabs_[1].get()), static_cast<visage::Frame*>(add_.get()), static_cast<visage::Frame*>(replace_.get()) }) {
		addChild(f);
	}
	const SampleLayerControl::Roads to { &host_, device_, [this] { return body_->shownLayer(); }, [this] { return history_; } };
	for (size_t f = 0; f < layer_.size(); ++f) {
		layer_[f] = std::make_unique<SampleLayerControl>(to, static_cast<Field>(f));
	}
	// THE EDITED LAYER'S PLOT: its file whole, and its own trim, fades and loop on it. A press on bare wave is nothing (it may be a trim that missed); Replace is the way to another file.
	const auto storage = [this] { return host_.containerSurfaceOf(device_); };
	SampleStrip::Roads roads;
	roads.peaks = [this, storage] {
		const void* s = storage();
		return s != nullptr ? fsrc::samplePeaks(s, body_->shownLayer()) : std::vector<float> {};
	};
	roads.label = [] { return std::string(); };
	roads.labelOverWave = true;
	roads.endAfterStart = true;
	roads.loopOfRegion = true;
	roads.pointsNeedFile = true;
	roads.fadeIn = &layer(Field::FadeIn);
	roads.fadeOut = &layer(Field::FadeOut);
	roads.seconds = [this, storage] {
		const void* s = storage();
		return s != nullptr ? fsrc::sampleSeconds(s, body_->shownLayer()) : 0.0;
	};
	roads.peaksIn = [this, storage](double lo, double hi, int columns) {
		const void* s = storage();
		return s != nullptr ? fsrc::samplePeaksSpan(s, lo, hi, columns, body_->shownLayer()) : std::vector<float> {};
	};
	roads.serial = [this, storage] {
		const void* s = storage();
		return s != nullptr ? fsrc::sampleSerial(s, body_->shownLayer()) : uint64_t { 0 };
	};
	roads.zoomable = true;
	roads.load = [this](const std::string& path) { body_->loadDroppedSample(path); };
	roads.layers.add = [this](const std::vector<std::string>& paths) { body_->addDroppedLayers(paths); };
	roads.layers.layered = [this] { return body_->layerCount() > 0; };
	roads.layers.replaces = [this] { return body_->layerCount() > 1 ? "Replace layer " + std::to_string(body_->shownLayer() + 1) : std::string("Replace"); };
	strip_ = std::make_unique<SampleStrip>(std::move(roads), layer(Field::Start), layer(Field::End), layer(Field::LoopStart), layer(Field::LoopEnd), layer(Field::LoopMode));
	addChild(strip_.get());
	level_ = std::make_unique<Knob>(layer(Field::Level), "Level", notifier);
	level_->setFaceDiameter(Knob::kEngineRailDiameter);
	addChild(level_.get());
	const auto box = [this](Field f, const char* label) {
		auto b = std::make_unique<ValueBox>(layer(f), label);
		b->setCompact(true);
		addChild(b.get());
		return b;
	};
	semitones_ = box(Field::Semitones, "Semi");
	cents_ = box(Field::Cents, "Cents");
	speed_ = box(Field::Speed, "Speed");
	loop_ = box(Field::Loop, "Loop");
	reverse_ = std::make_unique<SwitchChip>(layer(Field::Reverse), "Reverse");
	addChild(reverse_.get());
	if (!FileDialog::available()) {
		add_->setUnavailable("No file dialog here: drop a file on the plot to add it as a layer.");
		replace_->setUnavailable("No file dialog here: drop a file on the plot to replace this layer's.");
	}
	onDpiChange() += [this] { layOut(); };
}

FmSourceExpanded::~FmSourceExpanded() = default;

std::vector<visage::Bounds> FmSourceExpanded::captionsForTest() const {
	std::vector<visage::Bounds> out;
	for (const Caption& c : captions_) {
		out.push_back({ c.x, c.y, trackedWidth(font(kKnobLabelSize), c.text, kKnobLabelTracking), kCaption - 4.0f });
	}
	return out;
}

visage::Frame& FmSourceExpanded::layerWidgetForTest(Field f) const {
	switch (f) {
	case Field::Level: return *level_;
	case Field::Semitones: return *semitones_;
	case Field::Cents: return *cents_;
	case Field::Speed: return *speed_;
	case Field::Loop: return *loop_;
	case Field::Reverse: return *reverse_;
	default: return *strip_;
	}
}

FmSourceExpanded::View FmSourceExpanded::view() const { return body_->kindNow() == kSample && body_->layerCount() > 0 ? asked_ : View::AllLayers; }

void FmSourceExpanded::setView(View v) {
	asked_ = v;
	layOut();
}

void FmSourceExpanded::addFile() {
	FileDialogOptions o;
	o.mode = FileDialogOptions::Mode::OpenFile;
	o.title = "Add layer";
	o.filters = { { "Audio", { "wav", "aif", "aiff", "flac" } } };
	o.parent = nativeWindowOf(this);
	(void)dialog_.open(o, [this](const FileDialogResult& r) {
		if (r.chosen()) {
			body_->addDroppedLayers({ feathers::utf8Of(r.path) });
		}
		else if (r.status == FileDialogResult::Status::Failed && body_->notifier_ != nullptr) {
			body_->notifier_->say(r.error);
		}
	});
}

void FmSourceExpanded::modulationBound(ModState* mod, EditHistory* history) {
	history_ = history;
	body_->setModulation(mod, history);
}

bool FmSourceExpanded::hasHero() const {
	const int kind = body_->kindNow();
	return kind != kNoise && kind != kSub;
}

float FmSourceExpanded::groupsHeight() const {
	const float warps = static_cast<float>(fsrc::kWarpSlots) * FmSourceCard::kWarpCellHeight + static_cast<float>(fsrc::kWarpSlots - 1) * FmSourceCard::kBoxGap;
	return kCaption + std::max({ hasHero() ? 4.0f * kRow + 3.0f * kRowGap : 0.0f, warps, kCell + (hasHero() ? kRowGap + kRow : 0.0f) });
}

visage::Point FmSourceExpanded::minimumSize() const {
	return { kWidth, 2.0f * kPad + kTopRow + kGap + (hasHero() ? kHero + kGap : 0.0f) + groupsHeight() + kGap + kCell };
}

visage::Point FmSourceExpanded::maximumSize() const { return hasHero() ? visage::Point { kNoCap, kNoCap } : minimumSize(); }

void FmSourceExpanded::put(visage::Frame* frame, float x, float y, float w, float h) {
	if (frame == nullptr) {
		return;
	}
	frame->setBounds(x, y, w, h); // unconditionally: a scale change moves nothing logical
	frame->setVisible(true);
	placed_.push_back(frame);
}

void FmSourceExpanded::layOut() {
	if (laying_) {
		return;
	}
	laying_ = true;
	FmSourceCard& b = *body_;
	const int kind = b.kindNow();
	const bool sample = kind == kSample;
	const int layers = sample ? b.layerCount() : 0;
	const View shown = view();
	const bool kindChanged = kind != laidKind_;
	laidKind_ = kind;
	laidLayers_ = layers;
	laidView_ = shown;
	b.laidOutKind_ = kind;
	b.laidOutLayered_ = sample && layers > 1;
	placed_.clear();
	captions_.clear();
	b.setBounds(0.0f, 0.0f, width(), height());
	const float left = kPad;
	const float right = std::max(left, static_cast<float>(width()) - kPad);
	const float bottom = static_cast<float>(height()) - kPad;
	// THE TOP ROW: the kind, in one place for every kind, then what picks within it.
	float x = left;
	put(b.kind_.get(), x, kPad, 96.0f, kTopRow);
	x += 96.0f + kGap;
	if (kind == kTable) {
		put(b.tableArrow(false), x, kPad, 16.0f, kTopRow);
		put(b.table_.get(), x + 16.0f, kPad, 190.0f, kTopRow);
		put(b.tableArrow(true), x + 206.0f, kPad, 16.0f, kTopRow);
	}
	else if (layers > 0) {
		for (size_t i = 0; i < tabs_.size(); ++i) {
			const float w = tabs_[i]->wantedWidth();
			put(tabs_[i].get(), x, kPad, w, kTopRow);
			tabs_[i]->setSelected(static_cast<size_t>(shown) == i);
			x += w + 4.0f;
		}
		x += kGap - 4.0f;
		float end = right;
		const auto fromRight = [&](WindowChip& chip) {
			const float w = chip.wantedWidth();
			put(&chip, end - w, kPad, w, kTopRow);
			end -= w + 4.0f;
		};
		fromRight(*add_);
		if (shown == View::EditLayers) {
			fromRight(*replace_);
		}
		end -= kGap - 4.0f;
		put(b.layerStepper_.get(), x, kPad + 2.0f, std::min(std::max(0.0f, end - x), 260.0f), SampleLayerStepper::kHeight);
	}
	// THE HERO, which takes the height the rest leaves.
	const float strip = bottom - kCell; // the bottom strip's top
	const bool edit = shown == View::EditLayers;
	const float groups = edit ? strip : strip - kGap - groupsHeight();
	const float y = kPad + kTopRow + kGap;
	const float hero = std::max(0.0f, groups - kGap - y);
	if (hasHero()) {
		visage::Frame* picture = edit ? static_cast<visage::Frame*>(strip_.get()) : sample ? static_cast<visage::Frame*>(b.sampleStrip_.get()) : kind == kTable ? static_cast<visage::Frame*>(b.tablePicture_.get()) : b.picture_.get();
		put(picture, left, y, right - left, hero);
		if (kind == kTable) {
			put(b.import_.get(), right - FmImportChip::kWidth - 4.0f, y + 4.0f, FmImportChip::kWidth, FmSourceCard::kKindHeight);
		}
	}
	if (edit) {
		ruleY_ = 0.0f;
		layOutLayer(strip);
	}
	else {
		layOutGroups(groups);
		// THE BOTTOM STRIP: what the note does to the whole, and Level last.
		ruleY_ = strip - 0.5f * kGap;
		if (b.poly_ != nullptr && !b.poly_->control().hidden()) {
			put(b.poly_.get(), left, strip + 0.5f * (kCell - kRow), 72.0f, kRow);
		}
		put(b.level_.get(), right - 72.0f, strip, 72.0f, kCell);
	}
	// WHAT WAS NOT PLACED IS NOT THERE. (The tooltips' and readouts' own layers, and the plot's name and Load, are not the layout's.)
	const auto hideRest = [this](std::initializer_list<visage::Frame*> all) {
		for (visage::Frame* f : all) {
			if (f != nullptr && std::find(placed_.begin(), placed_.end(), f) == placed_.end()) {
				f->setVisible(false);
			}
		}
	};
	hideRest({ b.table_.get(), b.tableArrow(false), b.tableArrow(true), b.import_.get(), b.picture_.get(), b.tablePicture_.get(), b.samplePicture_.get(), b.sampleStrip_.get(), b.layerStepper_.get(), b.level_.get(), b.phase_.get(),
	           b.position_.get(), b.color_.get(), b.octave_.get(), b.remove_.get(), b.normalize_.get(), b.poly_.get(), b.sampleSpeed_.get(), b.sampleKeyFollow_.get(), b.samplePlay_.get(), b.sampleReverse_.get(), b.sampleRoot_.get(),
	           b.sampleLoop_.get(), b.sampleLayer_.get(), b.sampleLayerMode_.get(), b.sampleStyle_.get(), b.pitchCell_[0].get(), b.pitchCell_[1].get(), b.ratioCell_.get(), b.stackCell_.get(), b.warpCell_[0].get(), b.warpCell_[1].get(),
	           tabs_[0].get(), tabs_[1].get(), add_.get(), replace_.get(), strip_.get(), level_.get(), semitones_.get(), cents_.get(), speed_.get(), loop_.get(), reverse_.get() });
	static_assert(fsrc::kWarpSlots == 2);
	b.placeSampleOverlay();
	laying_ = false;
	redraw();
	if (kindChanged) {
		minimumSizeChanged();
	}
}

void FmSourceExpanded::layOutGroups(float y) {
	FmSourceCard& b = *body_;
	const int kind = b.kindNow();
	const float left = kPad;
	const float room = std::max(0.0f, static_cast<float>(width()) - 2.0f * kPad);
	const bool layered = kind == kSample && b.layerCount() > 1;
	const bool pitched = hasHero();
	// THE COLUMNS: the kind's own controls, Layer where there are layers, the pitch where there is one, and the warps.
	const float layerWidth = layered ? 84.0f + kGap : 0.0f;
	const float columns = pitched ? 3.0f : 2.0f;
	// THE PITCH IS THE WIDEST: its last row is three boxes, and with a Layer column beside it an even share does not hold "Detune 10.00".
	const float extra = layered ? 24.0f : 0.0f;
	const float w = std::floor((room - layerWidth - extra - (columns - 1.0f) * kGap) / columns);
	const float top = y + kCaption;
	const auto caption = [&](const char* text, float x) { captions_.push_back({ text, x, y }); };
	const auto pair = [&](visage::Frame* a, visage::Frame* c, float x, int row) {
		const float half = std::floor((w - kRowGap) * 0.5f);
		const float at = top + static_cast<float>(row) * (kRow + kRowGap);
		put(a, x, at, half, kRow);
		put(c, x + half + kRowGap, at, w - half - kRowGap, kRow);
	};
	float x = left;
	switch (kind) {
	case kNoise:
		caption("Noise", x);
		put(b.color_.get(), x, top, 72.0f, kCell);
		break;
	case kSub:
		caption("Sub", x);
		put(b.octave_.get(), x, top, w, FmSourceCard::kSwitchHeight);
		break;
	case kTable:
		caption("Table", x);
		put(b.position_.get(), x, top, 72.0f, kCell);
		put(b.remove_.get(), x + 72.0f + kRowGap, top, w - 72.0f - kRowGap, kRow);
		put(b.normalize_.get(), x + 72.0f + kRowGap, top + kRow + kRowGap, w - 72.0f - kRowGap, kRow);
		break;
	case kSample:
		caption("Sample", x);
		put(b.sampleStyle_.get(), x, top, w, kRow);
		pair(b.sampleRoot_.get(), b.sampleKeyFollow_.get(), x, 1);
		pair(b.sampleSpeed_.get(), b.sampleLoop_.get(), x, 2);
		pair(b.samplePlay_.get(), b.sampleReverse_.get(), x, 3);
		break;
	default:
		caption("Shape", x);
		put(b.phase_.get(), x, top, 72.0f, kCell);
		break;
	}
	x += w + kGap;
	if (layered) {
		caption("Layers", x);
		put(b.sampleLayer_.get(), x, top, layerWidth - kGap, kCell);
		put(b.sampleLayerMode_.get(), x, top + kCell + kRowGap, layerWidth - kGap, kRow);
		x += layerWidth;
	}
	if (pitched) {
		caption("Pitch", x);
		const auto row = [&](visage::Frame* f, int at) { put(f, x, top + static_cast<float>(at) * (kRow + kRowGap), w + extra, kRow); };
		row(b.pitchCell_[0].get(), 0);
		row(b.pitchCell_[1].get(), 1);
		row(b.ratioCell_.get(), 2);
		row(b.stackCell_.get(), 3);
		x += w + extra + kGap;
	}
	caption("Warp", x);
	b.layOutWarps(true, x, top, std::max(0.0f, left + room - x));
	for (const std::unique_ptr<FmWarpCell>& cell : b.warpCell_) {
		placed_.push_back(cell.get());
	}
}

void FmSourceExpanded::layOutLayer(float y) {
	put(level_.get(), kPad, y, 72.0f, kCell);
	float x = kPad + 72.0f + kGap;
	const float row = y + std::floor(0.5f * (kCell - kRow));
	const auto next = [&](visage::Frame* f, float w) {
		put(f, x, row, w, kRow);
		x += w + kGap;
	};
	next(semitones_.get(), 84.0f);
	next(cents_.get(), 84.0f);
	next(speed_.get(), 84.0f);
	next(reverse_.get(), 76.0f);
	next(loop_.get(), 120.0f);
}

bool FmSourceExpanded::updateContent() {
	// WHERE THE DEVICE STANDS, as its card is told (an FM lane's letter, and what the other lanes send it).
	if (place_ != nullptr && *place_) {
		(*place_)(*body_);
	}
	bool told = body_->update();
	const int kind = body_->kindNow();
	if (kind != laidKind_ || (kind == kSample && body_->layerCount() != laidLayers_) || view() != laidView_) {
		layOut();
		told = true;
	}
	if (view() == View::EditLayers) {
		const void* s = host_.containerSurfaceOf(device_);
		const int at = body_->shownLayer();
		const Shown now { at, s != nullptr ? fsrc::sampleSerial(s, at) : 0, s != nullptr ? fsrc::sampleLayerSettings(s, at) : fx::sampler::LayerSettings {} };
		if (now != shown_) {
			shown_ = now;
			// A LAYER'S SETTINGS ARE NO FIELD OF THE DEVICE, so nothing else tells these widgets that an undo or the list moved them.
			for (visage::Frame* f : { static_cast<visage::Frame*>(strip_.get()), static_cast<visage::Frame*>(level_.get()), static_cast<visage::Frame*>(semitones_.get()), static_cast<visage::Frame*>(cents_.get()), static_cast<visage::Frame*>(speed_.get()),
			                          static_cast<visage::Frame*>(loop_.get()), static_cast<visage::Frame*>(reverse_.get()) }) {
				f->redraw();
			}
			told = true;
		}
		// RAW HAS NO PITCH: a layer's tune is idle with the device's.
		const bool raw = body_->control(fsrc::Param::SamplePlayStyle).value() >= 1.5;
		for (ValueBox* b : { semitones_.get(), cents_.get() }) {
			b->setEnabled(!raw);
			b->setDisabledReason("Raw plays the file as it is, with no pitch: choose Keyed or Fixed in All layers to tune a layer.");
		}
	}
	return told;
}

void FmSourceExpanded::draw(visage::Canvas& canvas) {
	canvas.setColor(kMuted);
	for (const Caption& c : captions_) {
		drawTracked(canvas, c.text, font(kKnobLabelSize), kKnobLabelTracking, c.x, c.y, kCaption - 4.0f);
	}
	if (ruleY_ > 0.0f) {
		canvas.setColor(withAlpha(kLine, 0.5f));
		canvas.rectangle(kPad, ruleY_, std::max(0.0f, static_cast<float>(width()) - 2.0f * kPad), 1.0f);
	}
}

} // namespace feathers::ui
