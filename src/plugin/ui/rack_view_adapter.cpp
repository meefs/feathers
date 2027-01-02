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

#include "plugin/ui/rack_view_adapter.h"

#include "fx/drum/drum_types.h"
#include "fx/fmsource/fm_source_types.h"
#include "fx/sampler/sample_file.h"
#include "device/device_groups.h"
#include "plugin/device_registry.h"
#include "plugin/ui/edit_history.h"
#include "plugin/ui/parallel_rack_card.h"
#include "rack/inner_chain.h"
#include "rack/rack_bridge.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <new>

namespace feathers::ui {

namespace pr = rack::parallel;

RackViewAdapter::RackViewAdapter(backplane::DeviceHost& host, DeviceInstanceId rack, Controls controls)
    : host_(host), id_(rack), controls_(controls) {}

pr::Rack* RackViewAdapter::rack() const {
	return pr::rackOf(host_.containerSurfaceOf(id_));
}

int RackViewAdapter::fieldInt(pr::Param p) const {
	return static_cast<int>(std::lround(host_.fieldAt(id_, static_cast<size_t>(p))));
}

void RackViewAdapter::writeField(pr::Param p, int value) {
	if (fieldInt(p) != value) {
		host_.setField(id_, static_cast<size_t>(p), static_cast<float>(value));
	}
}

RackViewKind RackViewAdapter::view() const {
	switch (std::clamp(fieldInt(pr::Param::View), 0, 3)) {
	case 1: return RackViewKind::Tabs;
	case 3: return RackViewKind::List;
	case 2: return RackViewKind::Pads;
	default: return RackViewKind::Strips;
	}
}

RackRoutingKind RackViewAdapter::routing() const {
	const auto mode = static_cast<pr::Mode>(std::clamp(fieldInt(pr::Param::Mode), 0, static_cast<int>(pr::Mode::kCount) - 1));
	if (mode == pr::Mode::Select) {
		return RackRoutingKind::Select;
	}
	if (mode == pr::Mode::Keyed) {
		return RackRoutingKind::Keyed;
	}
	return RackRoutingKind::Parallel;
}

size_t RackViewAdapter::chainCount() const {
	const pr::Rack* r = rack();
	return r != nullptr ? r->chainCount() : 0;
}

size_t RackViewAdapter::chainSlots() const {
	return chainCount();
}

std::string RackViewAdapter::chainTitle(size_t slot) const {
	const pr::Rack* r = rack();
	if (r == nullptr || slot >= r->chainCount()) {
		return {};
	}
	const rack::InnerChain* chain = r->chainAt(slot);
	const rack::RackBridge* bridge = chain != nullptr ? chain->bridge() : nullptr;
	if (bridge == nullptr) {
		return {};
	}
	for (size_t p = 0; p < bridge->chainLength(); ++p) {
		if (const device::Descriptor* d = bridge->descriptorOf(bridge->deviceAtPosition(p)); d != nullptr && d->traits.name != nullptr) {
			return backplane::instanceBaseName(*bridge, bridge->deviceAtPosition(p), d->traits.name);
		}
	}
	return {};
}

std::vector<std::string> RackViewAdapter::deviceNames(size_t slot) const {
	std::vector<std::string> out;
	const pr::Rack* r = rack();
	if (r == nullptr || slot >= r->chainCount()) {
		return out;
	}
	const rack::InnerChain* chain = r->chainAt(slot);
	const rack::RackBridge* bridge = chain != nullptr ? chain->bridge() : nullptr;
	for (size_t p = 0; bridge != nullptr && p < bridge->chainLength(); ++p) {
		if (const device::Descriptor* d = bridge->descriptorOf(bridge->deviceAtPosition(p)); d != nullptr && d->traits.name != nullptr) {
			out.push_back(backplane::instanceBaseName(*bridge, bridge->deviceAtPosition(p), d->traits.name));
		}
	}
	return out;
}

RackChainView RackViewAdapter::chain(size_t slot) const {
	const pr::Rack* r = rack();
	if (r == nullptr || slot >= r->chainCount()) {
		return {};
	}
	// ONE LABEL, the rack's (`Rack::chainLabel`): the user's name, else the first device's, else "Chain N" — what every reader of a chain shows.
	return { true, r->chainLabel(slot), r->chainKey(slot) == pr::kAnyKey ? kChainAnyKey : r->chainKey(slot), r->chainChoke(slot) };
}

std::string RackViewAdapter::chainLabel(size_t slot) const {
	const pr::Rack* r = rack();
	return r != nullptr ? r->chainLabel(slot) : std::string {};
}

uint16_t RackViewAdapter::chainIdAt(size_t slot) const {
	const pr::Rack* r = rack();
	return r != nullptr ? r->chainIdAt(slot) : uint16_t { 0xFFFF };
}

size_t RackViewAdapter::slotOfChainId(uint16_t id) const {
	const pr::Rack* r = rack();
	const size_t at = r != nullptr ? r->indexOfChain(id) : SIZE_MAX;
	return at == SIZE_MAX ? kNoChain : at;
}

std::string RackViewAdapter::chainUserName(size_t slot) const {
	const pr::Rack* r = rack();
	return r != nullptr ? std::string(r->chainName(slot)) : std::string {};
}

bool RackViewAdapter::renameChain(size_t slot, std::string_view name, EditHistory* history) {
	pr::Rack* r = rack();
	if (r == nullptr || slot >= r->chainCount()) {
		return false;
	}
	const std::string before(r->chainName(slot));
	const uint16_t id = r->chainIdAt(slot);
	if (!r->setChainName(slot, name)) {
		return false;
	}
	if (history != nullptr) {
		history->record(std::make_unique<ChainNameEdit>(host_, id_, id, before, std::string(r->chainName(slot))));
	}
	return true;
}

void RackViewAdapter::setChainChoke(size_t slot, int group, EditHistory* history) {
	if (slot >= chainCount()) {
		return;
	}
	ChainControl choke(host_, id_, chainIdAt(slot), ChainControl::Kind::Choke);
	choke.setModulation(nullptr, history);
	choke.setValue(static_cast<double>(group));
}

size_t RackViewAdapter::viewedChain() const {
	const size_t n = chainCount();
	return n == 0 ? 0 : std::min(static_cast<size_t>(std::max(0, fieldInt(pr::Param::ViewedChain))), n - 1);
}

void RackViewAdapter::viewChain(size_t slot) {
	writeField(pr::Param::ViewedChain, static_cast<int>(slot));
}

size_t RackViewAdapter::playingChain() const {
	const size_t n = chainCount();
	if (n == 0) {
		return 0;
	}
	const double position = controls_.position != nullptr ? controls_.position->value() : 0.0;
	return pr::playingChain(position, n, fieldInt(pr::Param::Playing));
}

void RackViewAdapter::setPlayingChain(size_t slot) {
	if (controls_.playing != nullptr) {
		controls_.playing->setValue(static_cast<double>(slot + 1));
	}
}

int RackViewAdapter::page() const {
	return std::clamp(fieldInt(pr::Param::PadsPage), 0, kPadPages - 1);
}

void RackViewAdapter::setPage(int page) {
	writeField(pr::Param::PadsPage, std::clamp(page, 0, kPadPages - 1));
}

bool RackViewAdapter::expanded(size_t slot) const {
	const pr::Rack* r = rack();
	return r != nullptr && slot < r->chainCount() && r->open(slot);
}

void RackViewAdapter::setExpanded(size_t slot, bool expanded) {
	if (pr::Rack* r = rack(); r != nullptr && slot < r->chainCount()) {
		r->setOpen(slot, expanded);
	}
}

RackStrikeKey RackViewAdapter::strikeKey() const {
	const pr::Rack* r = rack();
	return { r != nullptr ? r->serial() : 0 };
}

bool RackViewAdapter::followPlayed() const {
	return fieldInt(pr::Param::FollowPlayed) >= 1;
}

RackKeyMask RackViewAdapter::takeStruck() {
	RackKeyMask out {};
	if (pr::Rack* r = rack(); r != nullptr) {
		uint64_t words[2] = { 0, 0 };
		r->takeStrikeMask(words);
		out = { words[0], words[1] };
	}
	return out;
}

size_t RackViewAdapter::addKeyedChain(int key, EditHistory* history) {
	return addKeyedChain(key, fx::drumdevice::kTraits.tag, history);
}

std::vector<const device::Descriptor*> RackViewAdapter::addableDevices() const {
	std::vector<const device::Descriptor*> out;
	const pr::Rack* r = rack();
	if (r == nullptr || !r->adopted()) {
		return out;
	}
	for (const device::Descriptor& d : kDevices) {
		if (!device::unlistedInAddMenus(d) && r->catalogue()(d.traits.tag) != nullptr) {
			out.push_back(&d);
		}
	}
	return out;
}

void RackViewAdapter::setFirstDeviceField(size_t slot, size_t control, float value) {
	pr::Rack* r = rack();
	rack::InnerChain* chain = r != nullptr && slot < r->chainCount() ? r->chainAt(slot) : nullptr;
	rack::RackBridge* bridge = chain != nullptr ? chain->bridge() : nullptr;
	if (bridge != nullptr && bridge->chainLength() > 0) {
		bridge->setField(bridge->deviceAtPosition(0), control, value);
	}
}

size_t RackViewAdapter::addKeyedChain(int key, const char* tag, EditHistory* history, const std::vector<uint8_t>* body) {
	pr::Rack* r = rack();
	if (r == nullptr || key < 0 || key > 127 || tag == nullptr) {
		return kNoChain;
	}
	const size_t at = r->addChain();
	if (at == SIZE_MAX) {
		return kNoChain;
	}
	r->setChainKey(at, key);
	// A CHAIN MADE FROM A PAD STARTS OPEN (its rail whole in the window, its cards whole in front of the card): the hand that made it is about to
	// use it, and a fold hides the device it just chose. (A chain added by "+ Chain" keeps the rack's own default, folded.)
	r->setOpen(at, true);
	rack::InnerChain* chain = r->chainAt(at);
	rack::RackBridge* bridge = chain != nullptr ? chain->bridge() : nullptr;
	const DeviceInstanceId made = bridge == nullptr ? kNoInstance
	                              : body != nullptr ? bridge->addDeviceWithBody(tag, body->data(), body->size()) : bridge->addDevice(tag);
	if (made == kNoInstance) {
		// THE CHAIN REFUSED THE DEVICE: nothing was asked for but the pair, so neither stays.
		(void)r->removeChain(at);
		return kNoChain;
	}
	// A DRUM IS SET TO ANY KEY (so the chain's own key filter does the answering).
	if (std::strcmp(tag, fx::drumdevice::kTraits.tag) == 0) {
		bridge->setField(made, static_cast<size_t>(fx::drumdevice::Param::Keys), 1.0f);
	}
	if (history != nullptr) {
		history->record(std::make_unique<ChainPresenceEdit>(host_, id_, at, r->snapshotChain(at), true));
	}
	return at;
}

namespace {

/// AN OSCILLATOR OF NO CHAIN, holding a file: what reads the file and writes the body a chain's device is then made from. It is kept until the chain
/// has its own copy, so the decoded audio is shared and not built twice.
class LooseOscillator {
public:
	LooseOscillator() : storage_(::operator new(ops().stateBytes, std::align_val_t { ops().stateAlign })) { ops().construct(storage_); }
	~LooseOscillator() {
		ops().destruct(storage_);
		::operator delete(storage_, std::align_val_t { ops().stateAlign });
	}
	LooseOscillator(const LooseOscillator&) = delete;
	LooseOscillator& operator=(const LooseOscillator&) = delete;
	[[nodiscard]] void* storage() const noexcept { return storage_; }
	[[nodiscard]] std::vector<uint8_t> body() const {
		std::vector<uint8_t> out;
		const device::ByteSink sink { &out, [](void* ctx, const uint8_t* data, size_t bytes) {
			                             auto* to = static_cast<std::vector<uint8_t>*>(ctx);
			                             to->insert(to->end(), data, data + bytes);
		                             } };
		if (!fx::fmsource::kBodyOps.saveState(storage_, sink)) {
			out.clear();
		}
		return out;
	}

private:
	static const device::AudioOps& ops() noexcept { return fx::fmsource::kAudioOps; }
	void* storage_;
};

/// The file's name without its extension: what a pad made from it is called.
std::string stemOf(const std::string& path) {
	const std::string name = fx::sampler::displayName(path);
	const size_t dot = name.find_last_of('.');
	return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

} // namespace

namespace {

/// THE SAMPLE OSCILLATOR LEADING A CHAIN: its bridge, its id and its storage; no storage where something else leads, or nothing.
struct LeadSampler {
	rack::RackBridge* bridge = nullptr;
	DeviceInstanceId id = kNoInstance;
	void* storage = nullptr;
};

LeadSampler leadSampler(rack::RackBridge* bridge) {
	namespace fsrc = fx::fmsource;
	const DeviceInstanceId lead = bridge != nullptr && bridge->chainLength() > 0 ? bridge->deviceAtPosition(0) : kNoInstance;
	const device::Descriptor* d = lead != kNoInstance ? bridge->descriptorOf(lead) : nullptr;
	if (d == nullptr || std::strcmp(d->traits.tag, fsrc::kTraits.tag) != 0
	    || std::lround(bridge->fieldAt(lead, static_cast<size_t>(fsrc::Param::Kind))) != static_cast<long>(fsrc::Kind::Sample)) {
		return {};
	}
	return { bridge, lead, bridge->containerSurfaceOf(lead) };
}

} // namespace

bool RackViewAdapter::samplerOnKey(int key) const {
	pr::Rack* r = rack();
	const size_t slot = r != nullptr ? chainForKey(*this, key) : kNoChain;
	const LeadSampler lead = slot != kNoChain ? leadSampler(r->chainAt(slot)->bridge()) : LeadSampler {};
	return lead.storage != nullptr && fx::fmsource::sampleLayerCount(lead.storage) > 0;
}

RackViewAdapter::SampleDrop RackViewAdapter::dropSampleOnKey(int key, const std::vector<std::string>& paths, SampleDropAs as, EditHistory* history) {
	namespace fsrc = fx::fmsource;
	pr::Rack* r = rack();
	if (r == nullptr || key < 0 || key > 127 || paths.empty()) {
		return {};
	}
	const size_t old = chainForKey(*this, key);

	// A PAD LED BY A SAMPLE OSCILLATOR takes the files. The step is the chain before and after, whole.
	if (const LeadSampler lead = old != kNoChain ? leadSampler(r->chainAt(old)->bridge()) : LeadSampler {}; lead.storage != nullptr) {
		pr::Rack::ChainSnapshot before = r->snapshotChain(old);
		std::string says;
		const int count = fsrc::sampleLayerCount(lead.storage);
		if (as == SampleDropAs::NewLayer) {
			const AddedLayers added = addSampleLayers(lead.storage, paths);
			if (added.taken.empty()) {
				return { kNoChain, added.says };
			}
			says = added.says;
		}
		else {
			const int layer = fsrc::layerShown(lead.bridge->fieldAt(lead.id, static_cast<size_t>(fsrc::Param::SampleLayer)), count, lead.bridge->fieldAt(lead.id, static_cast<size_t>(fsrc::Param::SampleLayerMode)) >= 0.5f);
			if (const fsrc::SampleLoad read = fsrc::loadSample(lead.storage, paths.front(), layer); !read.ok) {
				return { kNoChain, "Not loaded: " + read.reason };
			}
			says = "Loaded " + fsrc::sampleName(lead.storage, layer);
		}
		lead.bridge->bodyEdited(lead.id);
		if (history != nullptr) {
			history->beginGroup(as == SampleDropAs::NewLayer ? "Add layer" : "Load sample");
			history->record(std::make_unique<ChainPresenceEdit>(host_, id_, old, std::move(before), false));
			history->record(std::make_unique<ChainPresenceEdit>(host_, id_, old, r->snapshotChain(old), true));
			history->endGroup();
		}
		return { old, says };
	}

	// THE FILES FIRST: where none can be read the pad stays as it is.
	const LooseOscillator loose;
	const AddedLayers read = addSampleLayers(loose.storage(), paths);
	if (read.taken.empty()) {
		return { kNoChain, read.says };
	}
	const std::string loaded = paths.size() > 1 ? read.says : "Loaded " + fsrc::sampleName(loose.storage());

	// A NEW CHAIN FOR THE PAD, in the place of the one it had.
	pr::Rack::ChainSnapshot before;
	if (old != kNoChain) {
		before = r->snapshotChain(old);
	}
	const std::vector<uint8_t> body = loose.body();
	const size_t made = body.empty() ? kNoChain : addKeyedChain(key, fsrc::kTraits.tag, nullptr, &body);
	if (made == kNoChain) {
		return { kNoChain, "A sampler cannot go in a chain here; nothing added" };
	}
	setFirstDeviceField(made, static_cast<size_t>(fsrc::Param::Kind), static_cast<float>(fsrc::Kind::Sample));
	setFirstDeviceField(made, static_cast<size_t>(fsrc::Param::SamplePlayStyle), 2.0f); // Raw
	setFirstDeviceField(made, static_cast<size_t>(fsrc::Param::SamplePlay), 1.0f);      // One-shot
	(void)r->setChainName(made, stemOf(read.taken.front()));
	r->setChainChoke(made, before.choke);
	const uint16_t id = r->chainIdAt(made);
	if (history != nullptr) {
		history->beginGroup("Drop sample");
	}
	if (old != kNoChain && r->removeChain(old) && history != nullptr) {
		history->record(std::make_unique<ChainPresenceEdit>(host_, id_, old, std::move(before), false));
	}
	const size_t at = r->indexOfChain(id);
	if (history != nullptr) {
		history->record(std::make_unique<ChainPresenceEdit>(host_, id_, at, r->snapshotChain(at), true));
		history->endGroup();
	}
	return { at, loaded };
}

} // namespace feathers::ui
