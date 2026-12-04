#pragma once

#include <QPointF>

#include <optional>
#include <string>
#include <vector>

// Tracing a level: running its simulation for a while, without the ship,
// recording where each ricochet goes and how it ends. level_designer shows
// this (getting it from "amaze --trace"), so a level's designer can see what
// its ricochets will do without playing it.
//
// The ship is left out, as where it goes is up to the player: ricochets don't
// hit or knock it, nor does the capture field catch them, and its gravity
// isn't felt. Everything else is as in the game. Ejected ricochets' shapes are
// random, so the trace is made with a given seed, to come out the same each
// time.

namespace marengo {
namespace amaze {

// One ricochet, from when it's moving (or appears) until it implodes. A
// ricochet which respawns has one of these for each time it appears.
struct TracedRicochet {
    // The special object (by its index in the level's specialObjects) which
    // this is, or for a ricochet ejected during play, which ejected it
    std::optional<int> specialObject;
    std::optional<int> ejector;
    // The tick at which the first point was recorded: 0 is as the level
    // starts, before any ticks have been run
    int startTick { 0 };
    // Its position after each tick from startTick, ending where it implodes
    // (if it does). So a ricochet with a time to live of n ticks, moving from
    // the start, implodes at points[n].
    std::vector<QPointF> points;
    enum class End {
        Running, // it was still going when the trace ended
        TimeToLive, // its time to live was up
        Breakable, // it broke a breakable (struck)
        Ejector, // it destroyed an ejector (struck)
        Ship, // (not traced, but for completeness)
        Captured // (likewise)
    };
    End end { End::Running };
    // The breakable (by its index in the level's breakables) or ejector (by
    // its index in specialObjects) it struck
    std::optional<int> struck;
};

struct Trace {
    int ticks { 0 };
    unsigned int seed { 0 };
    std::vector<TracedRicochet> ricochets;
};

// Traces the level in the file for the given number of ticks. Throws if the
// level can't be loaded.
Trace traceLevel(
    const std::string& levelFile, const std::string& dataDir, int ticks, unsigned int seed);

// The trace as JSON (see README.md)
std::string traceToJson(const Trace& trace);

} // namespace amaze
} // namespace marengo
