#include "audio.h"
#include "configreader.h"
#include "controls.h"
#include "controller.h"
#include "exceptions.h"
#include "gamemodel.h" // TICKS_PER_SECOND
#include "gameshell.h"
#include "levelfilelister.h"
#include "levelprogress.h"
#include "log.h"
#include "programoptions.h"
#include "settings.h"
#include "trace.h"
#include "view.h"

#include <QApplication>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <QtGui/private/qguiapplication_p.h> // QWindowsApplication

#include <cstdio>
#endif

namespace {

#ifdef _WIN32
// On Windows the game is a GUI program, which has no console, so what it
// writes to stdout and stderr (--help, --trace's JSON, errors) would go
// nowhere when it's run from a command prompt. So this writes to the prompt's
// console, if there is one, unless output is redirected already (e.g. to a
// pipe, as when level_designer runs --trace).
void useParentConsole()
{
    // Checked before attaching, as attaching makes any standard handle that
    // isn't redirected the console's
    auto redirected = [](DWORD stdHandle) {
        const DWORD type = GetFileType(GetStdHandle(stdHandle));
        return type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE;
    };
    const bool outRedirected = redirected(STD_OUTPUT_HANDLE);
    const bool errRedirected = redirected(STD_ERROR_HANDLE);
    if ((outRedirected && errRedirected) || !AttachConsole(ATTACH_PARENT_PROCESS)) {
        return;
    }
    // The C runtime found no console at startup, so connect its streams
    // (which std::cout and std::cerr write through) to the console now
    FILE* stream;
    if (!outRedirected) {
        freopen_s(&stream, "CONOUT$", "w", stdout);
    }
    if (!errRedirected) {
        freopen_s(&stream, "CONOUT$", "w", stderr);
    }
}
#endif

// Debug builds treat every level as completed (see CMakeLists.txt)
#ifdef AMAZE_ALL_LEVELS_COMPLETED
constexpr bool ALL_LEVELS_COMPLETED = true;
#else
constexpr bool ALL_LEVELS_COMPLETED = false;
#endif

// How long "amaze --trace" runs the level for, by default and at most, and
// its random seed by default
constexpr double DEFAULT_TRACE_SECONDS = 60.0;
constexpr double MAX_TRACE_SECONDS = 600.0;
constexpr unsigned int DEFAULT_TRACE_SEED = 1;

// Runs "amaze --trace" (see trace.h), returning the exit code
int traceCommand(const marengo::amaze::ProgramOptions& options, const std::string& dataDir)
{
    using namespace marengo::amaze;
    const std::string levelFile = options.getCmdOption("--trace");
    if (levelFile.empty()) {
        std::cerr << "--trace needs a level file" << std::endl;
        return 2;
    }
    double seconds = DEFAULT_TRACE_SECONDS;
    unsigned int seed = DEFAULT_TRACE_SEED;
    try {
        if (options.cmdOptionExists("--seconds")) {
            seconds = std::stod(options.getCmdOption("--seconds"));
        }
        if (options.cmdOptionExists("--seed")) {
            seed = static_cast<unsigned int>(std::stoul(options.getCmdOption("--seed")));
        }
    } catch (const std::exception&) {
        std::cerr << "--seconds and --seed need numbers" << std::endl;
        return 2;
    }
    if (!(seconds > 0.0 && seconds <= MAX_TRACE_SECONDS)) {
        std::cerr << std::format("--seconds must be more than 0, up to {}", MAX_TRACE_SECONDS)
                  << std::endl;
        return 2;
    }
    const int ticks = static_cast<int>(std::lround(seconds * TICKS_PER_SECOND));
    // Only the trace goes to stdout, so errors (e.g. in the level) go to stderr
    std::string json;
    try {
        json = traceToJson(traceLevel(levelFile, dataDir, ticks, seed));
    } catch (const std::exception& e) {
        mgo::Log::error(e.what());
        std::cerr << e.what() << std::endl;
        return 1;
    }
    std::cout << json << std::endl;
    return 0;
}

} // namespace

// MVC intentions
// What goes where in the MVC pattern can be a matter for debate; here's
// what goes where in this particular application:
//
// MODEL
// Any state data should go in a model, obviously.
// Any logic which supports checking of state, modification of state etc
// can also go in a model. Note there are multiple models (e.g. ShipModel);
// GameModel is the main one which contains the state of the game itself.
//
// VIEW
// Basically just code which interprets what it finds in a model and
// outputs it to the screen and speakers.
//
// CONTROLLER
// The "binding" between Model and View - this should contain logic
// related to the mechanics of the game BUT NOT logic related to actual
// gameplay (which should be in the model).

int main(int argc, char* argv[])
{
    using namespace marengo::amaze;

#ifdef _WIN32
    useParentConsole();
#endif

    try {

#ifdef _WIN32
        // argv[0] may have no directory (e.g. when run as "amaze"), so ask
        // Windows where the executable is
        std::wstring exePath(MAX_PATH, L'\0');
        DWORD length;
        while ((length = GetModuleFileNameW(nullptr, exePath.data(), static_cast<DWORD>(exePath.size())))
               == exePath.size()) {
            exePath.resize(exePath.size() * 2);
        }
        exePath.resize(length);
        std::filesystem::path exe(exePath);
#else
        std::filesystem::path exe(argv[0]);
#endif
        std::filesystem::path cwd = exe.remove_filename();
        cwd = std::filesystem::canonical(cwd);

        // Locate our resources (default values for e.g. Linux)
        std::string dataDir = (cwd / "data").string();
        std::string configDir = cwd.string();
        std::string logDir = cwd.string();
#ifdef __APPLE__
        // If on MacOS, this app is designed to work inside a "bundle", i.e.
        // amaze.app/
        // └── Contents/
        //     ├── Info.plist          ← generated by CMake
        //     ├── MacOS/
        //     │   └── amaze           ← the binary
        //     ├── Frameworks/
        //     │   └── *.dylib         ← bundled dylibs (copied by dylibbundler)
        //     └── Resources/
        //         ├── amaze.icns      ← app icon
        //         ├── amaze.cfg       ← runtime config
        //         └── data/           ← runtime data
        if (std::filesystem::exists(cwd.parent_path() / "Resources")) {
            dataDir = (cwd.parent_path() / "Resources/data").string();
            configDir = (cwd.parent_path() / "Resources").string();
        }
        const char* home = getenv("HOME");
        logDir = std::string(home) + "/Library/Logs/amaze";
        std::filesystem::create_directories(logDir);
#endif
        ProgramOptions programOptions(argc, argv);
        if (programOptions.cmdOptionExists("-h") || programOptions.cmdOptionExists("--help")) {
            std::cout
                << "Usage: amaze [-h|--help] [-f|--fullscreen] [-w|--windowed] [--file <level "
                   "FILE>] [-l <level number>]\n"
                   "       amaze --trace <level FILE> [--seconds <n>] [--seed <n>]\n"
                   "           writes where the level's ricochets go, as JSON (see README.md)"
                << std::endl;
            return 0;
        }

        // Tracing has its own log, so it can run while the game does
        const bool tracing = programOptions.cmdOptionExists("--trace");
        mgo::Log::init(std::format("{}/{}", logDir, tracing ? "amaze_trace.log" : "amaze.log"));
        if (tracing) {
            return traceCommand(programOptions, dataDir);
        }
        mgo::ConfigReader config(std::format("{}/amaze.cfg", configDir));
        mgo::Log::info("Starting amaze");

        QApplication app(argc, argv);
#ifdef _WIN32
        // Windows gives a fullscreen OpenGL window the screen to itself,
        // bypassing the desktop compositor, so whenever another of our windows
        // (the menu) appears over it the screen blanks while Windows switches
        // back, which can stall the music. A border (off the screen) stops
        // that; see "Fullscreen OpenGL Based Windows" in Qt's Windows docs
        using QNativeInterface::Private::QWindowsApplication;
        if (auto* windowsApp = qGuiApp->nativeInterface<QWindowsApplication>()) {
            windowsApp->setHasBorderInFullScreenDefault(true);
        }
#endif
        // These determine where settings are saved
        QCoreApplication::setOrganizationName("marengo");
        QCoreApplication::setApplicationName("amaze");
        Settings settings;

        // Precedence for options: command line, then settings saved from the
        // last run, then amaze.cfg (which therefore only supplies defaults for
        // the first run).

        // The window's dimensions' proportions should mirror the physical screen's dimensions so
        // everything is in proportion if we go fullscreen
        int width = static_cast<int>(config.readLong("WindowWidth", 800));
        int height = static_cast<int>(config.readLong("WindowHeight", 500));
        bool useFullScreen = settings.fullScreen().value_or(config.readBool("FullScreen", false));
        if (programOptions.cmdOptionExists("-f")
            || programOptions.cmdOptionExists("--fullscreen")) {
            useFullScreen = true;
        }
        if (programOptions.cmdOptionExists("-w") || programOptions.cmdOptionExists("--windowed")) {
            useFullScreen = false;
        }

        // The levels, in order, and the player's progress through them
        std::vector<std::string> levels;
        for (const auto& [number, fileData] : LevelFileLister(dataDir).getFileMap()) {
            levels.push_back(std::filesystem::path(fileData.filename).filename().string());
        }
        LevelProgress progress(
            levels,
            settings.completedLevels(),
            settings.carriedShield(),
            settings.carriedBallast(),
            ALL_LEVELS_COMPLETED);

        // Level to start with: a level FILE or number from the command line,
        // otherwise the last level played, otherwise the level number from
        // amaze.cfg
        auto numberedLevel = [&](long number) {
            return (std::filesystem::path(dataDir) / std::format("level{}.lvl", number)).string();
        };
        const bool levelOnCommandLine
            = programOptions.cmdOptionExists("--file") || programOptions.cmdOptionExists("-l");
        std::string levelFile;
        if (programOptions.cmdOptionExists("--file")) {
            levelFile = programOptions.getCmdOption("--file");
        } else if (programOptions.cmdOptionExists("-l")) {
            levelFile = numberedLevel(std::atol(programOptions.getCmdOption("-l").c_str()));
        } else if (auto lastLevel = settings.lastLevelFile()) {
            std::filesystem::path lastLevelPath(*lastLevel);
            if (std::filesystem::exists(lastLevelPath)) {
                levelFile = lastLevelPath.string();
            } else if (
                auto moved = std::filesystem::path(dataDir) / lastLevelPath.filename();
                std::filesystem::exists(moved)) {
                // e.g. the app has moved since
                levelFile = moved.string();
            }
        }
        if (levelFile.empty()) {
            levelFile = numberedLevel(config.readLong("GameLevel", 0));
        }
        // Unless it was asked for on the command line, start on a level
        // which can be played
        if (!levelOnCommandLine
            && !progress.isUnlocked(std::filesystem::path(levelFile).filename().string())) {
            if (auto next = progress.nextLevel()) {
                levelFile = (std::filesystem::path(dataDir) / *next).string();
            }
        }

        MenuResults menuValues;
        menuValues.musicVolumePercent
            = settings.musicVolumePercent().value_or(menuValues.musicVolumePercent);
        // Clamped in case it was saved by a version that allowed other values
        menuValues.stickDeadZonePercent = std::clamp(
            settings.stickDeadZonePercent().value_or(menuValues.stickDeadZonePercent),
            MIN_STICK_DEAD_ZONE_PERCENT,
            MAX_STICK_DEAD_ZONE_PERCENT);
        menuValues.rumbleIntensityPercent = std::clamp(
            settings.rumbleIntensityPercent().value_or(menuValues.rumbleIntensityPercent), 0, 100);

        Audio audio;
        GameShell shell(
            width, height, settings.windowGeometry(), useFullScreen, menuValues, dataDir);

        GameModel gameModel(dataDir);
        View view(gameModel, audio, dataDir);

        Controller controller(gameModel, view, shell, audio, settings, progress);
        controller.start(levelFile);
        // Qt owns the event loop, and calls the controller once per displayed frame
        shell.run([&](QPainter& painter, const QSizeF& canvasSize) {
            return controller.frame(painter, canvasSize);
        });

        settings.setFullScreen(shell.isFullScreen());
        if (shell.windowGeometry().isValid()) {
            settings.setWindowGeometry(shell.windowGeometry());
        }

        return 0;
    } catch (const marengo::amaze::AmazeBaseException& ex) {
        // Logged against the throw site rather than here
        mgo::Log::error(ex.what(), ex.location());
        std::cout << std::format(
            "Exception ({0}) thrown in {1} +{2} ({3}) : {4}\n",
            typeid(ex).name(),
            ex.location().file_name(),
            ex.location().line(),
            ex.location().function_name(),
            ex.what())
                  << std::endl;
    } catch (const std::exception& e) {
        mgo::Log::error(std::format("Exception encountered: {}", e.what()));
        std::cout << std::format("Exception encountered: {}\n", e.what()) << std::endl;
    }
    return 1;
}
