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
// Drawn "padded": as a wall, with a dark core line along it of this
// proportion of its thickness (see View::drawShape())
constexpr Appearance SOFT_WALL { 255, 0, 0, mgo::levelformat::DEFAULT_WALL_THICKNESS };
constexpr Appearance SOFT_WALL_CORE { 60, 0, 0, 0.45 };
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
