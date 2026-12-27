# Copyright © 2026 Owlet Records
#
# This file is part of Feathers.
#
# Feathers is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
# License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
# later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
# warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

feathers_register_device(
	ORDER 660
	DESCRIPTOR fx::pinwheel::kDescriptor
	CODEC_INCLUDE device_codecs/pinwheel.h
	CODEC_REG feathers::codecs::kPinwheelCodec
	CARD_INCLUDE plugin/ui/cards/pinwheel.h
	CARD_REG feathers::ui::cards::kPinwheelCard
	INCLUDES fx/pinwheel/pinwheel_types.h
	TARGET feathers-fx
	SOURCES src/fx/pinwheel/pinwheel_types.cpp
		src/fx/pinwheel/pinwheel.cpp)

# --- PINWHEEL — a pinwheel the sound blows on. ---
# ORDER 660, APPENDED AT THE END (test_device_browser pins the prefix). A Modulation device: the input's loudness is
# wind on a heavy main rotor; three spinners, rings of petals Geared to it at a Ratio or Free on rotors of their own,
# each Gate, Filter, Pan, Crush or Repeat the sound as their petals pass; a governor holds every rotor to the song's
# grid, with Steps a ladder of grid rates. It is also a modulation source: each spinner's petal window, the main
# rotor's spin and speed, every sample of each tick (`ModOps::renderWindow`).
