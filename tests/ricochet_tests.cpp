// Tests for special objects which ricochet off walls (see LEVEL_FORMAT.md), by
// running the GameModel's simulation

#include "gamemodel.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>

using Catch::Approx;
using marengo::amaze::GameModel;
using marengo::amaze::GameShape;
using marengo::amaze::GameState;
using marengo::amaze::TICKS_PER_SECOND;

namespace {

class TestLevel {
public:
    explicit TestLevel(const std::string& contents)
        : m_path(std::filesystem::temp_directory_path() / "amaze_ricochet_test.lvl")
        , m_model(m_path.parent_path().string())
    {
        std::ofstream(m_path) << contents;
        m_model.levelLoad(m_path.string());
        m_model.setGameState(GameState::Running);
    }
    ~TestLevel()
    {
        std::filesystem::remove(m_path);
    }
    GameModel& model()
    {
        return m_model;
    }
    std::shared_ptr<GameShape> shape(const std::string& name)
    {
        for (const auto& s : m_model.getAllDynamicObjects()) {
            if (s->getName() == name) {
                return s;
            }
        }
        return nullptr;
    }

private:
    std::filesystem::path m_path;
    GameModel m_model;
};

// A level with the ship well out of the way, a 10 x 10 rock centred on (x, y)
// with the given ricochet (and any other fields), and the given walls
std::string rockLevel(double x, double y, const std::string& rockFields, const std::string& walls)
{
    return std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 1900, "y": 1900 }},
          "walls": [ {} ],
          "specialObjects": [ {{
            "lines": [ {{ "points": [[{}, {}], [{}, {}], [{}, {}], [{}, {}]], "closed": true }} ],
            {}, "name": "rock" }} ] }})",
        walls,
        x - 5,
        y - 5,
        x + 5,
        y - 5,
        x + 5,
        y + 5,
        x - 5,
        y + 5,
        rockFields);
}

// A closed box from (100, 100) to (300, 300)
const std::string BOX = R"({ "points": [[100, 100], [300, 100], [300, 300], [100, 300]], "closed": true })";
// A wall far away, so there's something to bounce off but it's never reached
const std::string FAR_WALL = R"({ "points": [[1500, 1500], [1600, 1500]] })";

double speedOf(const GameShape& shape)
{
    return std::hypot(shape.getVelocity().x(), shape.getVelocity().y());
}

} // namespace

TEST_CASE("A ricocheting object starts in the direction given, anticlockwise from up")
{
    TestLevel level(rockLevel(500, 500, R"("ricochet": { "angle": 90, "speed": 2 })", FAR_WALL));
    auto rock = level.shape("rock");
    REQUIRE(rock);
    CHECK(rock->ricochets());
    CHECK(rock->getVelocity().x() == Approx(-2));
    CHECK(rock->getVelocity().y() == Approx(0).margin(1e-9));
    level.model().tick();
    CHECK(rock->getPosX() == Approx(498));
    CHECK(rock->getPosY() == Approx(500));
    // In its own colour
    CHECK(rock->getVec().front().r == 200);
    CHECK(rock->getVec().front().g == 170);
    CHECK(rock->getVec().front().b == 120);
}

TEST_CASE("A ricocheting object keeps bouncing round a closed wall without losing speed")
{
    for (const std::string spin : { "", R"(, "spin": 3)" }) {
        INFO(spin);
        TestLevel level(
            rockLevel(200, 200, R"("ricochet": { "angle": 30, "speed": 1.7 })" + spin, BOX));
        auto rock = level.shape("rock");
        REQUIRE(rock);
        int xBounces = 0;
        int yBounces = 0;
        for (int tick = 0; tick < 10 * 60 * TICKS_PER_SECOND; ++tick) {
            const QPointF before = rock->getVelocity();
            level.model().tick();
            const QPointF after = rock->getVelocity();
            xBounces += (before.x() > 0) != (after.x() > 0);
            yBounces += (before.y() > 0) != (after.y() > 0);
            REQUIRE(speedOf(*rock) == Approx(1.7));
            // Inside the box (the rock is 10 across, or up to about 14
            // diagonally while spinning)
            REQUIRE(rock->getPosX() > 100);
            REQUIRE(rock->getPosX() < 300);
            REQUIRE(rock->getPosY() > 100);
            REQUIRE(rock->getPosY() < 300);
        }
        CHECK(rock->IsActive());
        // Without spin, 1.7 * sin(30) * ticks / 190 (about 320) bounces off
        // the sides, and 1.7 * cos(30) * ticks / 190 (about 560) off the top
        // and bottom. Spin makes it bounce off its corners, which changes its
        // direction a little each time.
        CHECK(xBounces > 250);
        CHECK(yBounces > 250);
    }
}

TEST_CASE("A fast ricocheting object doesn't pass through a thin wall")
{
    // A wall (just a line) across its path
    TestLevel level(rockLevel(
        200, 500, R"("ricochet": { "angle": -90, "speed": 25 })",
        R"({ "points": [[300, 0], [300, 1000]] })"));
    auto rock = level.shape("rock");
    for (int tick = 0; tick < 100; ++tick) {
        level.model().tick();
        REQUIRE(rock->getPosX() < 300);
    }
    CHECK(rock->getVelocity().x() == Approx(-25));
}

TEST_CASE("A ricocheting object is pulled by other objects' gravity")
{
    // Moving right, past a gravity object above it
    TestLevel level(std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 1900, "y": 1900 }},
          "specialObjects": [
            {{ "lines": [ {{ "points": [[95, 495], [105, 495], [105, 505], [95, 505]], "closed": true }} ],
               "ricochet": {{ "angle": -90, "speed": 1 }}, "name": "rock" }},
            {{ "lines": [ {{ "points": [[290, 390], [310, 390], [310, 410], [290, 410]], "closed": true }} ],
               "gravity": 50, "name": "planet" }} ] }})"));
    auto rock = level.shape("rock");
    for (int tick = 0; tick < 150; ++tick) {
        level.model().tick();
    }
    CHECK(rock->getVelocity().y() < -0.01); // pulled up towards it
    CHECK(rock->getPosY() < 500);
    CHECK(speedOf(*rock) > 1); // and faster as it falls towards it
    // The planet isn't pulled by its own gravity, and doesn't move
    CHECK(level.shape("planet")->getPosX() == Approx(300));
}

TEST_CASE("A ricocheting object disappears when its time to live is up")
{
    TestLevel level(rockLevel(
        200, 200, R"("ricochet": { "angle": 0, "speed": 1, "timeToLive": 0.5 })", BOX));
    auto rock = level.shape("rock");
    for (int tick = 0; tick < TICKS_PER_SECOND / 2 - 1; ++tick) {
        level.model().tick();
    }
    CHECK(rock->IsActive());
    CHECK(rock->isVisible());
    level.model().tick();
    CHECK_FALSE(rock->IsActive());
    CHECK_FALSE(rock->isVisible());
    // It stops where it was
    const double y = rock->getPosY();
    level.model().tick();
    CHECK(rock->getPosY() == y);

    // Its time only runs while the game does
    TestLevel paused(rockLevel(
        200, 200, R"("ricochet": { "angle": 0, "speed": 1, "timeToLive": 0.5 })", BOX));
    paused.model().setGameState(GameState::Paused);
    for (int tick = 0; tick < TICKS_PER_SECOND; ++tick) {
        paused.model().tick();
    }
    CHECK(paused.shape("rock")->IsActive());
}

TEST_CASE("Without a time to live, a ricocheting object lasts for ever")
{
    TestLevel level(rockLevel(200, 200, R"("ricochet": { "angle": 10, "speed": 1 })", BOX));
    for (int tick = 0; tick < 10 * TICKS_PER_SECOND; ++tick) {
        level.model().tick();
    }
    CHECK(level.shape("rock")->IsActive());
}
