/*
    cs3-runtime-sdl
    Copyright (C) 2025  Francois Blanchette

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
#pragma once

#include <cstdint>
#include <string>

struct layerdata_t
{
    uint16_t nextTile;
    uint16_t backTile;
    uint8_t animeSpeed;
    uint8_t tileType;
    uint8_t weight;
    uint8_t granular;
    uint8_t flags;
};

const uint8_t GranualarUL = 1; // TOP LEFT
const uint8_t GranualarUR = 2; // TOP RIGHT
const uint8_t GranualarDL = 4; // BOTTOM LEFT
const uint8_t GranualarDR = 8; // BOTTOM RIGHT

// per-tile flag bits (serialized as the json field "flags")
const uint8_t TILE_FLAG_MANUAL = 0x1; // was the standalone "manual" field
const uint8_t TILE_FLAG_PRESSURE_PAD = 0x2;
const uint8_t TILE_FLAG_FLIP_FLOP = 0x4;

enum LayerTileType
{
    Background,
    Foreground,
    Solid,
    Deadly,
    Water,
    Sticky,
};

enum
{
    LAYER_TILE_COUNT = 256,
    DUMMY_NEXT_TILE = 0xffff,
    LAYER_COUNT = 3,
    TOTAL_TILE_COUNT = LAYER_TILE_COUNT * LAYER_COUNT
};
extern layerdata_t g_layerdata[TOTAL_TILE_COUNT];

bool loadTileLayer(const std::string &filename, layerdata_t *layers, int baseInx);

// boot-time tripwire for generated tile assets: LOGW every dangling edge,
// every mirror conflict inside manual chains, and every machine tile
// (pad/flip-flop) reachable by nextTile without a backTile to retreat on.
// Returns the number of issues found.
size_t validateTileGraph(const layerdata_t *layers);

inline const layerdata_t &getLayerTileDef(int i)
{
    return g_layerdata[i];
}
