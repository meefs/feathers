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

#include <visage/ui.h>

#include <functional>
#include <string>
#include <vector>

// A SAMPLE FILE DROPPED WHERE THERE IS ONE ALREADY: REPLACE IT, OR ADD A LAYER.
//
//   ┌─────────────┬─────────────┐
//   │   Replace   │  New layer  │   one file held over a surface that has a sample: side by side on a wide surface, stacked on a square one
//   └─────────────┴─────────────┘
//   ┌───────────────────────────┐
//   │       Add 3 layers        │   several files: they can only be layers
//   └───────────────────────────┘
//
// A file drop carries no position, so each choice is a frame of its own, there only while a file is held over the surface.

namespace feathers::ui {

enum class SampleDropAs { Replace, NewLayer };

/// WHAT ADDING FILES AS LAYERS DID: the files taken, in order, and the line to say.
struct AddedLayers {
	std::vector<std::string> taken;
	std::string says;
};
/// **EACH OF `paths` AS A LAYER OF ITS OWN**, after the ones the Oscillator at `storage` holds. A file that cannot be read adds none, and the line names it. MESSAGE THREAD.
AddedLayers addSampleLayers(void* storage, const std::vector<std::string>& paths);

/// **THE CHOICE, over the surface it is a child of** (which sizes it, and hands it the surface's own drag events). The surface is the drop target when the file
/// arrives; the choice's two frames are live from then, so the next place the file is, or is let go, is one of them.
class SampleDropZones final : public visage::Frame {
public:
	struct Roads {
		std::function<void(const std::string&)> load;                 ///< one file in place of the one shown (or the first)
		std::function<void(const std::vector<std::string>&)> add;     ///< files as layers; none: the surface takes one file and offers no choice
		std::function<bool()> layered;                                ///< whether there is a sample to replace or add to
		std::function<std::string()> replaces;                        ///< what Replace reads, where the surface can say more
		std::function<void(bool)> over;                               ///< a choice took or lost the file, for a surface that arms several; none: this one arms itself
	};
	SampleDropZones();
	void setRoads(Roads roads) { roads_ = std::move(roads); }
	[[nodiscard]] bool takesSeveral() const { return roads_.add != nullptr; }

	/// THE SURFACE'S OWN DRAG EVENTS.
	void enter(size_t files) { arm(files, true); }
	void exit();
	void drop(const std::vector<std::string>& paths);
	/// LIVE FOR `files` HELD FILES, drawn or not (a grid arms every pad and draws the one under the file).
	void arm(size_t files, bool drawn);

	void draw(visage::Canvas& canvas) override;
	void resized() override;

	/// What is offered now, in words ("" none), and the one the file is over (-1 none yet).
	[[nodiscard]] std::vector<std::string> offeredForTest() const { return isVisible() && drawn_ ? labels() : std::vector<std::string> {}; }
	[[nodiscard]] int overForTest() const noexcept { return over_; }
	[[nodiscard]] visage::Frame& choiceForTest(SampleDropAs as) { return choices_[static_cast<size_t>(as)]; }

private:
	class Choice final : public visage::Frame {
	public:
		bool receivesDragDropFiles() override { return true; }
		std::string dragDropFileExtensionRegex() override;
		void dragFilesEnter(const std::vector<std::string>&) override { over(true); }
		void dragFilesExit() override { over(false); }
		void dropFiles(const std::vector<std::string>& paths) override { dropped(paths); }
		std::function<void(bool)> over;
		std::function<void(const std::vector<std::string>&)> dropped;
	};
	[[nodiscard]] std::vector<std::string> labels() const;

	Roads roads_;
	Choice choices_[2];
	size_t files_ = 0;
	bool layered_ = false;
	bool drawn_ = false;
	int over_ = -1;
};

} // namespace feathers::ui
