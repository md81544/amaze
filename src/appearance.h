#pragma once

// The appearance (colours and default line thicknesses) of each type of item
// in a level, as given in LEVEL_FORMAT.md

#include "levelformat.h"

#include <cstdint>

namespace marengo {
namespace amaze {
namespace appearance {

struct Appearance {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    double thickness; // default
};
constexpr Appearance WALL { 255, 0, 0, mgo::levelformat::DEFAULT_WALL_THICKNESS };
// Violet (160, 90, 255) dimmed as the menu dims everything (see
// View::drawShape()), which looks better against the background
constexpr Appearance SOFT_WALL { 64, 36, 102, mgo::levelformat::DEFAULT_WALL_THICKNESS };
// Being dimmer, soft walls look thinner than walls of the same thickness, so
// they're drawn this much thicker (only when drawn: it doesn't change the
// level, or collisions, which use the lines themselves)
constexpr double SOFT_WALL_DRAWN_THICKNESS_SCALE = 1.5;
constexpr Appearance BREAKABLE { 255, 150, 50, mgo::levelformat::DEFAULT_BREAKABLE_THICKNESS };
// Slightly lighter than the background grid (see GameModel::initialise())
constexpr Appearance DECORATION { 0, 90, 0, mgo::levelformat::DEFAULT_DECORATION_THICKNESS };
constexpr Appearance SPECIAL { 255, 172, 163, mgo::levelformat::DEFAULT_SPECIAL_OBJECT_THICKNESS };
// Special objects which ricochet around (e.g. rocks)
constexpr Appearance RICOCHET { 200, 170, 120, mgo::levelformat::DEFAULT_SPECIAL_OBJECT_THICKNESS };
// Special objects which eject ricochets (machinery)
constexpr Appearance EJECTOR { 160, 165, 175, mgo::levelformat::DEFAULT_SPECIAL_OBJECT_THICKNESS };
constexpr Appearance EXIT { 52, 213, 235, mgo::levelformat::DEFAULT_EXIT_THICKNESS };
constexpr Appearance FUEL { 255, 255, 0, mgo::levelformat::DEFAULT_FUEL_THICKNESS };

} // namespace appearance
} // namespace amaze
} // namespace marengo
