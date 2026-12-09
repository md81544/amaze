This is a game I wrote in 2006, originally for a hand-held ARM-based open source games console. I've decided to get it working again for fun.

Note that the code is still only in a half-decent shape - tidying it up is a work in progress.

It originally used a different graphics toolkit; it now uses Qt 6, with SDL3 for gamepad support.

See also the separate repo "level_designer" which enables levels to be designed for the program.

![Screen shot](https://www.martyndavis.com/wp-content/uploads/2024/07/amaze.png "")

## Building on Windows

You'll need Visual Studio 2022 (17.3 or later) with the C++ workload, CMake, Ninja and GNU make. You'll also need Qt 6.5+ for MSVC with Multimedia (by default in `C:\Qt\6.10.2\msvc2022_64`), and vcpkg (by default in `%USERPROFILE%\src\vcpkg`), which builds SDL3 and Catch2 from vcpkg.json the first time. From a Visual Studio x64 Developer prompt:

```
make
build\Debug\amaze.exe
```

Use `make QT_DIR=... VCPKG_DIR=...` if they're elsewhere; they're only needed the first time, when the build directory is set up. The build puts amaze.cfg, data/ and the DLLs the game needs next to amaze.exe.

## Tracing a level

`amaze --trace <level file> [--seconds <n>] [--seed <n>]` runs a level's simulation without showing it, for 60 seconds unless `--seconds` says otherwise (up to 600), and writes where its ricochets go to stdout as JSON. level_designer uses this to show a level's ricochets' paths. Errors go to stderr, with a non-zero exit code.

The ship is left out, as where it goes is up to the player: ricochets pass through where it starts, and the capture field never catches them. Everything else is as in the game: gravity, moving and spinning objects, breakables, ejectors and times to live. Ejected ricochets' shapes are random, so `--seed` (1 by default) chooses them, and the same seed gives the same trace.

```json
{
  "traceVersion": 1,
  "ticksPerSecond": 120,
  "ticks": 7200,
  "seed": 1,
  "ricochets": [
    { "specialObject": 3, "startTick": 0, "points": [[500, 500], [502, 500], ...], "end": "breakable", "struck": 1 },
    { "ejector": 5, "startTick": 60, "points": [...], "end": "timeToLive" }
  ]
}
```

Each entry in `ricochets` is one ricochet from when it appears until it implodes (a ricochet which respawns has an entry each time it appears):

- `specialObject`: which of the level's `specialObjects` it is, by index; or for a ricochet ejected during play, `ejector`: which of them ejected it.
- `startTick`: the tick of its first point. 0 is as the level starts.
- `points`: its position after each tick from `startTick`, to the hundredth of a unit, ending where it implodes. So one moving from the start with a time to live of n ticks implodes at `points[n]`.
- `end`: `running` (still going when the trace ended), `timeToLive`, `breakable` or `ejector` (it broke or destroyed one). `ship` and `captured` can't happen while tracing.
- `struck`: for `breakable`, which of the level's `breakables` it broke; for `ejector`, which of the `specialObjects` it destroyed.
