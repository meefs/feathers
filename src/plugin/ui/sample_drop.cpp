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

#include "plugin/ui/sample_drop.h"

#include "fx/fmsource/fm_source_types.h"
#include "fx/sampler/sample_file.h"
#include "plugin/ui/theme.h"

#include <algorithm>

namespace feathers::ui {

AddedLayers addSampleLayers(void* storage, const std::vector<std::string>& paths) {
	namespace fsrc = fx::fmsource;
	AddedLayers out;
	std::string refused; // the first one's line, and how many there were
	size_t refusals = 0;
	for (const std::string& path : paths) {
		const fsrc::SampleLoad read = fsrc::loadSample(storage, path, fsrc::sampleLayerCount(storage));
		if (read.ok) {
			out.taken.push_back(path);
		}
		else if (refusals++ == 0) {
			refused = fx::sampler::notLoadedLine(read.reason, path);
		}
	}
	const int count = fsrc::sampleLayerCount(storage);
	if (out.taken.size() == 1) {
		out.says = "Added layer " + std::to_string(count) + ": " + fsrc::sampleName(storage, count - 1);
	}
	else if (!out.taken.empty()) {
		out.says = "Added " + std::to_string(out.taken.size()) + " layers";
	}
	if (refusals > 0) {
		fsrc::noteSampleLoadFailure(storage, refused); // a good file after it cleared the line: it stands until the next good load
		out.says += (out.says.empty() ? "" : ". ") + refused + (refusals > 1 ? " and " + std::to_string(refusals - 1) + " more" : "");
	}
	return out;
}

std::string SampleDropZones::Choice::dragDropFileExtensionRegex() { return fx::sampler::kAudioDropRegex; }

SampleDropZones::SampleDropZones() {
	setIgnoresMouseEvents(true, true);
	setVisible(false);
	for (int i = 0; i < 2; ++i) {
		Choice& c = choices_[i];
		// GOING FROM THE SURFACE TO A CHOICE, the toolkit says "exit" to the old and then "enter" to the new: the last word is the new one's.
		c.over = [this, i](bool in) {
			if (roads_.over) {
				roads_.over(in);
			}
			else if (in) {
				arm(1, true);
			}
			else {
				exit();
			}
			over_ = in ? i : -1;
			redraw();
		};
		c.dropped = [this, i](const std::vector<std::string>& paths) {
			if (roads_.over) {
				roads_.over(false);
			}
			exit();
			if (static_cast<SampleDropAs>(i) == SampleDropAs::NewLayer) {
				roads_.add(paths);
			}
			else if (!paths.empty()) {
				roads_.load(paths.front());
			}
		};
		addChild(&c);
	}
}

void SampleDropZones::arm(size_t files, bool drawn) {
	files_ = files;
	layered_ = roads_.layered && roads_.layered();
	drawn_ = drawn;
	over_ = -1;
	const bool choice = takesSeveral() && layered_ && files == 1;
	for (Choice& c : choices_) {
		c.setVisible(choice);
	}
	setVisible(choice || (takesSeveral() && files > 1));
	redraw();
}

void SampleDropZones::exit() {
	over_ = -1;
	setVisible(false);
}

void SampleDropZones::drop(const std::vector<std::string>& paths) {
	exit();
	if (paths.size() > 1 && roads_.add) {
		roads_.add(paths);
	}
	else if (!paths.empty() && roads_.load) {
		roads_.load(paths.front());
	}
}

std::vector<std::string> SampleDropZones::labels() const {
	if (files_ > 1) {
		return { (layered_ ? "Add " : "") + std::to_string(files_) + " layers" };
	}
	return { roads_.replaces ? roads_.replaces() : "Replace", "New layer" };
}

void SampleDropZones::resized() {
	// SIDE BY SIDE WHERE BOTH NAMES FIT SO, else one over the other.
	const float w = width();
	const float h = height();
	if (w >= 1.5f * h && w >= 120.0f) {
		const float half = std::floor(0.5f * w);
		choices_[0].setBounds(0.0f, 0.0f, half, h);
		choices_[1].setBounds(half, 0.0f, w - half, h);
	}
	else {
		const float half = std::floor(0.5f * h);
		choices_[0].setBounds(0.0f, 0.0f, w, half);
		choices_[1].setBounds(0.0f, half, w, h - half);
	}
}

void SampleDropZones::draw(visage::Canvas& canvas) {
	if (!drawn_) {
		return;
	}
	const std::vector<std::string> says = labels();
	for (size_t i = 0; i < says.size(); ++i) {
		const visage::Bounds b = says.size() == 1 ? visage::Bounds { 0.0f, 0.0f, width(), height() } : choices_[i].bounds();
		const bool lit = says.size() == 1 || over_ == static_cast<int>(i);
		canvas.setColor(withAlpha(kVoid, 0.88f));
		canvas.roundedRectangle(b.x(), b.y(), b.width(), b.height(), 3.0f);
		if (lit) {
			canvas.setColor(withAlpha(kAccent, 0.22f));
			canvas.roundedRectangle(b.x(), b.y(), b.width(), b.height(), 3.0f);
		}
		canvas.setColor(lit ? kAccent : kLine);
		canvas.roundedRectangleBorder(b.x(), b.y(), b.width(), b.height(), 3.0f, lit ? 1.5f : 1.0f);
		const FittedName fit = fitName(says[i], std::max(0.0f, b.width() - 6.0f), 9.0f, kNameFitFloorSize, 0.0f);
		canvas.setColor(lit ? kPointer : kInk);
		canvas.text(fit.text, font(fit.size), visage::Font::kCenter, b.x(), b.y(), b.width(), b.height());
	}
}

} // namespace feathers::ui
