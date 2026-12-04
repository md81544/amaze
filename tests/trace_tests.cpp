// Tests for tracing a level (see trace.h): where its ricochets go, and how
// they end

#include "gamemodel.h"
#include "trace.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <string>

using Catch::Approx;
using marengo::amaze::TICKS_PER_SECOND;
using marengo::amaze::Trace;
using marengo::amaze::traceLevel;
using marengo::amaze::TracedRicochet;
using marengo::amaze::traceToJson;

namespace {

// Traces a level given as its contents
Trace trace(const std::string& contents, int ticks, unsigned int seed = 1)
{
    const auto path = std::filesystem::temp_directory_path() / "amaze_trace_test.lvl";
    std::ofstream(path) << contents;
    Trace result = traceLevel(path.string(), path.parent_path().string(), ticks, seed);
    std::filesystem::remove(path);
    return result;
}

// A 10 x 10 square special object centred on (x, y), with the given fields
std::string square(double x, double y, const std::string& fields)
{
    return std::format(
        R"({{ "lines": [ {{ "points": [[{}, {}], [{}, {}], [{}, {}], [{}, {}]], "closed": true }} ], {} }})",
        x - 5,
        y - 5,
        x + 5,
        y - 5,
        x + 5,
        y + 5,
        x - 5,
        y + 5,
        fields);
}

std::string level(
    const std::string& specialObjects,
    const std::string& breakables = "",
    double shipX = 1900,
    double shipY = 1900)
{
    return std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": {}, "y": {} }},
          "walls": [ {{ "points": [[0, 0], [2000, 0], [2000, 2000], [0, 2000]], "closed": true }} ],
          "breakables": [ {} ],
          "specialObjects": [ {} ] }})",
        shipX,
        shipY,
        breakables,
        specialObjects);
}

// A breakable: a vertical line at x, from y 0 to 1000
std::string breakable(double x)
{
    return std::format(R"({{ "lines": [ {{ "points": [[{}, 0], [{}, 1000]] }} ] }})", x, x);
}

} // namespace

TEST_CASE("A trace follows each ricochet tick by tick, by its index in the level")
{
    // The ricochet comes after another special object, and has a name, but
    // is known by its index
    const Trace t = trace(
        level(
            square(800, 800, R"("spin": 1)") + ", "
            + square(500, 500, R"("ricochet": { "angle": -90, "speed": 2 }, "name": "rock")")),
        10);
    CHECK(t.ticks == 10);
    REQUIRE(t.ricochets.size() == 1);
    const auto& rock = t.ricochets.front();
    CHECK(rock.specialObject == 1);
    CHECK_FALSE(rock.ejector.has_value());
    CHECK(rock.startTick == 0);
    REQUIRE(rock.points.size() == 11);
    for (int tick = 0; tick <= 10; ++tick) {
        CHECK(rock.points[tick].x() == Approx(500 + 2 * tick));
        CHECK(rock.points[tick].y() == Approx(500));
    }
    CHECK(rock.end == TracedRicochet::End::Running);
}

TEST_CASE("A trace ends a ricochet where its time to live is up")
{
    const Trace t = trace(
        level(square(500, 500, R"("ricochet": { "angle": 180, "speed": 1, "timeToLive": 0.5 })")),
        TICKS_PER_SECOND);
    REQUIRE(t.ricochets.size() == 1);
    const auto& rock = t.ricochets.front();
    CHECK(rock.end == TracedRicochet::End::TimeToLive);
    // A time to live of n ticks implodes at points[n]
    REQUIRE(rock.points.size() == TICKS_PER_SECOND / 2 + 1);
    CHECK(rock.points.back().y() == Approx(500 + TICKS_PER_SECOND / 2));
}

TEST_CASE("A trace says which breakable a ricochet broke")
{
    const Trace t = trace(
        level(
            square(500, 500, R"("ricochet": { "angle": -90, "speed": 2 })"),
            breakable(1500) + ", " + breakable(700)),
        TICKS_PER_SECOND);
    REQUIRE(t.ricochets.size() == 1);
    const auto& rock = t.ricochets.front();
    CHECK(rock.end == TracedRicochet::End::Breakable);
    CHECK(rock.struck == 1);
    CHECK(rock.points.back().x() == Approx(695).margin(2));
}

TEST_CASE("A trace leaves the ship out")
{
    // The ship starts in the ricochet's way, and by a gravity object which
    // would pull it
    const Trace t = trace(
        level(
            square(500, 500, R"("ricochet": { "angle": -90, "speed": 2 })") + ", "
                + square(600, 560, R"("gravity": 0.01)"),
            "",
            600,
            500),
        TICKS_PER_SECOND);
    REQUIRE(t.ricochets.size() == 1);
    const auto& rock = t.ricochets.front();
    CHECK(rock.end == TracedRicochet::End::Running);
    CHECK(rock.points.back().x() > 700);
}

TEST_CASE("A trace follows ricochets an ejector ejects, the same each time for a seed")
{
    const std::string ejector = level(square(
        500, 500, R"("ejector": { "angle": 0, "speed": 1, "period": 0.5, "timeToLive": 1 })"));
    const Trace t = trace(ejector, 2 * TICKS_PER_SECOND);
    // Ejected after half a second, a second, a second and a half, and two
    REQUIRE(t.ricochets.size() == 4);
    for (std::size_t i = 0; i < t.ricochets.size(); ++i) {
        const auto& rock = t.ricochets[i];
        CHECK_FALSE(rock.specialObject.has_value());
        CHECK(rock.ejector == 0);
        CHECK(rock.startTick == static_cast<int>(i + 1) * TICKS_PER_SECOND / 2);
        CHECK(rock.points.front().x() == Approx(500));
        CHECK(rock.points.front().y() < 490);
    }
    CHECK(t.ricochets[0].end == TracedRicochet::End::TimeToLive);
    CHECK(t.ricochets[1].end == TracedRicochet::End::TimeToLive);
    CHECK(t.ricochets[3].end == TracedRicochet::End::Running);
    CHECK(traceToJson(trace(ejector, 2 * TICKS_PER_SECOND)) == traceToJson(t));
}

TEST_CASE("A trace says which ejector a ricochet destroyed")
{
    const Trace t = trace(
        level(
            square(500, 500, R"("ricochet": { "angle": -90, "speed": 2 })") + ", "
            + square(700, 500, R"("ejector": { "angle": 0, "speed": 1, "period": 100 })")),
        TICKS_PER_SECOND);
    REQUIRE(t.ricochets.size() == 1);
    CHECK(t.ricochets.front().end == TracedRicochet::End::Ejector);
    CHECK(t.ricochets.front().struck == 1);
}

TEST_CASE("A trace is written as JSON")
{
    const Trace t = trace(
        level(square(500, 500, R"("ricochet": { "angle": -90, "speed": 0.333, "timeToLive": 0.025 })")),
        10,
        7);
    const QJsonObject root
        = QJsonDocument::fromJson(QByteArray::fromStdString(traceToJson(t))).object();
    CHECK(root["traceVersion"].toInt() == 1);
    CHECK(root["ticksPerSecond"].toInt() == TICKS_PER_SECOND);
    CHECK(root["ticks"].toInt() == 10);
    CHECK(root["seed"].toInt() == 7);
    const QJsonArray ricochets = root["ricochets"].toArray();
    REQUIRE(ricochets.size() == 1);
    const QJsonObject rock = ricochets[0].toObject();
    CHECK(rock["specialObject"].toInt() == 0);
    CHECK_FALSE(rock.contains("ejector"));
    CHECK_FALSE(rock.contains("struck"));
    CHECK(rock["startTick"].toInt() == 0);
    CHECK(rock["end"].toString() == "timeToLive");
    // To the hundredth
    const QJsonArray points = rock["points"].toArray();
    REQUIRE(points.size() == 4);
    CHECK(points[1].toArray()[0].toDouble() == 500.33);
    CHECK(points[1].toArray()[1].toDouble() == 500);
}
