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
	DESCRIPTOR fx::windmill::kDescriptor
	CODEC_INCLUDE device_codecs/windmill.h
	CODEC_REG feathers::codecs::kWindmillCodec
	CARD_INCLUDE plugin/ui/cards/windmill.h
	CARD_REG feathers::ui::cards::kWindmillCard
	INCLUDES fx/windmill/windmill_types.h
	TARGET feathers-fx
	SOURCES src/fx/windmill/windmill_types.cpp
		src/fx/windmill/windmill.cpp)

# --- WINDMILL — a windmill the sound blows on. ---
# ORDER 660, APPENDED AT THE END (test_device_browser pins the prefix). A Modulation device: the input's loudness is
# wind on a heavy rotor whose sails cut the sound (a gate, or a resonant lowpass), circle it and bend its pitch; a
# governor holds it to the song's grid, with Steps a ladder of grid rates. It is also a modulation source: its chop,
# spin and speed, every sample of each tick (`ModOps::renderWindow`).
