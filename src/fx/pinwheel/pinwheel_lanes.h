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

#include <cstdint>

// PINWHEEL's POST-FX LANE, as an editor and a test reach it — COMP's `comp_lanes.h`, for the same component
// (`rack::LazyLane`): one `rack::InnerChain` on the device's output, after its mix. LAZY, so a Pinwheel that never opens
// it pays nothing. Its devices are saved with the patch (the lane's body, `rack::BundleLane`), so a whole Pinwheel patch,
// with what follows it, is one preset.
//
// FORWARD ONLY: `rack::InnerChain` lives above the fx library, and the holder (`pinwheel_ops.cpp`) is built in
// `feathers-fx-sklitter`, the target that sees both.

namespace feathers::rack {
class InnerChain;
}

namespace feathers::fx::pinwheel {

class Pinwheel;

/// THE LANE'S STABLE ID IN THE SAVED BODY (`rack::BundleLane`) — never renumber.
inline constexpr uint16_t kPostLaneId = 0;

/// **THE LANE INSIDE THE INSTANCE A HOST FILED** (`DeviceHost::containerSurfaceOf`), or null — null too while it has never
/// been built. A contemporaneous handle, never an identity: an editor re-asks every tick.
[[nodiscard]] rack::InnerChain* postLaneOf(void* surface) noexcept;
[[nodiscard]] const rack::InnerChain* postLaneOf(const void* surface) noexcept;
/// **BUILD THE LANE IF IT IS NOT BUILT, AND RETURN IT** — MESSAGE THREAD ONLY. Null for a null surface.
rack::InnerChain* ensurePostLane(void* surface);
/// TEST ONLY — the engine inside an instance.
[[nodiscard]] const Pinwheel& engineOf(const void* storage);

} // namespace feathers::fx::pinwheel
