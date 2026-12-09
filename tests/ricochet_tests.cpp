// Tests for special objects which ricochet off walls (see LEVEL_FORMAT.md), by
// running the GameModel's simulation

#include "gamemodel.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using Catch::Approx;
using marengo::amaze::ArenaSound;
using marengo::amaze::FIRE_SPEED;
using marengo::amaze::GameModel;
using marengo::amaze::GameShape;
using marengo::amaze::GameState;
using marengo::amaze::RicochetHit;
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

// How far the shape's lines reach from its centre
double extent(const GameShape& shape)
{
    double furthest = 0;
    for (const auto& line : shape.getVec()) {
        furthest = std::max({ furthest, std::hypot(line.x0, line.y0), std::hypot(line.x1, line.y1) });
    }
    return furthest;
}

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

TEST_CASE("A ricocheting object bounces off a soft wall")
{
    TestLevel level(R"({ "formatVersion": 2, "ship": { "x": 1900, "y": 1900 },
      "softWalls": [ { "points": [[300, 0], [300, 1000]] } ],
      "specialObjects": [ {
        "lines": [ { "points": [[195, 495], [205, 495], [205, 505], [195, 505]], "closed": true } ],
        "ricochet": { "angle": -90, "speed": 2 }, "name": "rock" } ] })");
    auto rock = level.shape("rock");
    for (int tick = 0; tick < 100; ++tick) {
        level.model().tick();
        REQUIRE(rock->getPosX() < 300);
    }
    CHECK(rock->getVelocity().x() == Approx(-2));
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

TEST_CASE("A ricocheting object implodes when its time to live is up")
{
    TestLevel level(rockLevel(
        200, 200, R"("ricochet": { "angle": 0, "speed": 1, "timeToLive": 0.5 })", BOX));
    auto rock = level.shape("rock");
    for (int tick = 0; tick < TICKS_PER_SECOND / 2 - 1; ++tick) {
        level.model().tick();
    }
    CHECK(rock->IsActive());
    CHECK_FALSE(rock->isImploding());
    level.model().tick();
    // It stops colliding at once, but takes a moment to disappear
    CHECK_FALSE(rock->IsActive());
    CHECK(rock->isImploding());
    CHECK(rock->isVisible());
    // It breaks into pieces (two for each of its four lines), which fly
    // apart, fading
    CHECK(rock->getVec().size() == 8);
    const double y = rock->getPosY();
    const double size = extent(*rock);
    for (int tick = 0; tick < 10; ++tick) {
        level.model().tick();
    }
    CHECK(rock->getPosY() == y);
    CHECK(extent(*rock) > size + 2);
    for (const auto& piece : rock->getVec()) {
        CHECK(piece.a < 255);
        CHECK(piece.a > 0);
    }
    CHECK(rock->isVisible());
    for (int tick = 0; tick < TICKS_PER_SECOND; ++tick) {
        level.model().tick();
    }
    CHECK_FALSE(rock->isImploding());
    CHECK_FALSE(rock->isVisible());
    CHECK(level.model().takeRicochetHits().empty());

    // Its time only runs while the game does
    TestLevel paused(rockLevel(
        200, 200, R"("ricochet": { "angle": 0, "speed": 1, "timeToLive": 0.5 })", BOX));
    paused.model().setGameState(GameState::Paused);
    for (int tick = 0; tick < TICKS_PER_SECOND; ++tick) {
        paused.model().tick();
    }
    CHECK(paused.shape("rock")->IsActive());
}

TEST_CASE("A ricocheting object breaks a breakable, and implodes")
{
    TestLevel level(std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 1900, "y": 1900 }},
          "breakables": [ {{ "lines": [ {{ "points": [[300, 400], [300, 600]] }} ] }} ],
          "specialObjects": [ {{
            "lines": [ {{ "points": [[195, 495], [205, 495], [205, 505], [195, 505]], "closed": true }} ],
            "ricochet": {{ "angle": -90, "speed": 2 }}, "name": "rock" }} ] }})"));
    auto rock = level.shape("rock");
    auto breakable = level.shape("breakable_0");
    REQUIRE(breakable);
    for (int tick = 0; tick < 100; ++tick) {
        level.model().tick();
    }
    CHECK_FALSE(breakable->IsActive());
    CHECK_FALSE(rock->IsActive());
    // Its implosion soon finishes
    for (int tick = 0; tick < 100; ++tick) {
        level.model().tick();
    }
    CHECK_FALSE(rock->isImploding());
    CHECK_FALSE(rock->isVisible());
    CHECK(rock->getPosX() < 300);
    const auto hits = level.model().takeRicochetHits();
    REQUIRE(hits.size() == 1);
    CHECK(hits[0].target == RicochetHit::Target::Breakable);
    CHECK(hits[0].position.x() == Approx(295).margin(2));
    CHECK(level.model().takeRicochetHits().empty());
}

TEST_CASE("A slow ricocheting object bounces off a breakable without breaking it")
{
    // Anything slower than ballast is fired counts as slow
    const double speed = GENERATE(0.3, FIRE_SPEED - 0.1);
    TestLevel level(std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 1900, "y": 1900 }},
          "breakables": [ {{ "lines": [ {{ "points": [[300, 400], [300, 600]] }} ] }} ],
          "specialObjects": [ {{
            "lines": [ {{ "points": [[195, 495], [205, 495], [205, 505], [195, 505]], "closed": true }} ],
            "ricochet": {{ "angle": -90, "speed": {} }}, "name": "rock" }} ] }})", speed));
    auto rock = level.shape("rock");
    auto breakable = level.shape("breakable_0");
    REQUIRE(breakable);
    // (It reaches the breakable after about 300 ticks)
    for (int tick = 0; tick < 600; ++tick) {
        level.model().tick();
    }
    CHECK(breakable->IsActive());
    CHECK(rock->IsActive());
    CHECK(rock->getPosX() < 300);
    CHECK(rock->getVelocity().x() < 0);
    CHECK(speedOf(*rock) == Approx(speed));
    CHECK(level.model().takeRicochetHits().empty());
}

TEST_CASE("A ricocheting object passes through other special objects")
{
    TestLevel level(std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 1900, "y": 1900 }},
          "specialObjects": [
            {{ "lines": [ {{ "points": [[195, 495], [205, 495], [205, 505], [195, 505]], "closed": true }} ],
               "ricochet": {{ "angle": -90, "speed": 2 }}, "name": "rock" }},
            {{ "lines": [ {{ "points": [[280, 450], [320, 450], [320, 550], [280, 550]], "closed": true }} ],
               "name": "block" }},
            {{ "lines": [ {{ "points": [[345, 495], [355, 495], [355, 505], [345, 505]], "closed": true }} ],
               "ricochet": {{ "angle": 0, "speed": 0 }}, "name": "other rock" }} ] }})"));
    auto rock = level.shape("rock");
    for (int tick = 0; tick < 150; ++tick) {
        level.model().tick();
    }
    CHECK(rock->IsActive());
    CHECK(rock->getPosX() == Approx(500));
    CHECK(level.shape("block")->IsActive());
    CHECK(level.shape("other rock")->IsActive());
    CHECK(level.model().takeRicochetHits().empty());
}

namespace {

// The ship at (500, 500), pointing up, and a rock coming at it from the left
// at the given speed, centred dy below the ship's centre
std::string shipTargetLevel(double speed, double dy)
{
    return std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 500, "y": 500 }},
          "walls": [ {} ],
          "specialObjects": [ {{
            "lines": [ {{ "points": [[395, {}], [405, {}], [405, {}], [395, {}]], "closed": true }} ],
            "ricochet": {{ "angle": -90, "speed": {} }}, "name": "rock" }} ] }})",
        FAR_WALL,
        495 + dy,
        495 + dy,
        505 + dy,
        505 + dy,
        speed);
}

// Runs until the rock hits the ship
// (Nothing follows FAIL(), which throws, as MSVC rejects unreachable code)
RicochetHit hitShip(TestLevel& level)
{
    std::vector<RicochetHit> hits;
    for (int tick = 0; tick < 10 * TICKS_PER_SECOND && hits.empty(); ++tick) {
        level.model().tick();
        hits = level.model().takeRicochetHits();
    }
    if (hits.empty()) {
        FAIL("The rock didn't hit the ship");
    }
    REQUIRE(hits.size() == 1);
    return hits[0];
}

} // namespace

TEST_CASE("A ricocheting object damages the ship in proportion to its speed, and implodes")
{
    for (int attempt = 0; attempt < 20; ++attempt) {
        TestLevel level(shipTargetLevel(1, 0));
        const RicochetHit hit = hitShip(level);
        CHECK(hit.target == RicochetHit::Target::Ship);
        CHECK(hit.damage >= 0.8);
        CHECK(hit.damage <= 1.0);
        CHECK(level.model().shield() == Approx(1 - hit.damage));
        CHECK_FALSE(level.shape("rock")->IsActive());
        CHECK(level.shape("rock")->isImploding());
    }
    for (int attempt = 0; attempt < 20; ++attempt) {
        TestLevel level(shipTargetLevel(0.5, 0));
        const RicochetHit hit = hitShip(level);
        CHECK(hit.damage >= 0.4);
        CHECK(hit.damage <= 0.5);
        CHECK(level.model().shield() == Approx(1 - hit.damage));
    }
    // Faster, it takes all of the shield
    TestLevel fast(shipTargetLevel(2, 0));
    CHECK(hitShip(fast).damage == 1);
    CHECK(fast.model().shield() == 0);
}

TEST_CASE("A ricocheting object knocks the ship, spinning it if it hits off centre")
{
    // Note the ship moves by -(dX, dY) each tick
    TestLevel centred(shipTargetLevel(0.5, 0));
    hitShip(centred);
    const auto& ship = centred.model().shipModel();
    CHECK(-ship.dX() > 0.05); // pushed the way the rock was going
    CHECK(-ship.dX() < 0.5); // but less than the rock was going, as it's lighter

    // Hitting it above its centre (y is down) turns it clockwise on screen,
    // and below its centre, anticlockwise
    TestLevel high(shipTargetLevel(0.5, -12));
    hitShip(high);
    TestLevel low(shipTargetLevel(0.5, 12));
    hitShip(low);
    const double highSpin = high.model().shipModel().spin();
    const double lowSpin = low.model().shipModel().spin();
    CHECK(std::abs(highSpin) > 0.05);
    CHECK(std::abs(lowSpin) > 0.05);
    CHECK((highSpin > 0) != (lowSpin > 0));
    CHECK(-high.model().shipModel().dX() > 0.05);
}

TEST_CASE("Without a time to live, a ricocheting object lasts for ever")
{
    TestLevel level(rockLevel(200, 200, R"("ricochet": { "angle": 10, "speed": 1 })", BOX));
    for (int tick = 0; tick < 10 * TICKS_PER_SECOND; ++tick) {
        level.model().tick();
    }
    CHECK(level.shape("rock")->IsActive());
}

TEST_CASE("A stationary ricocheting object's time to live only runs once it's moving")
{
    TestLevel level(rockLevel(200, 200, R"("ricochet": { "speed": 0, "timeToLive": 0.5 })", BOX));
    auto rock = level.shape("rock");
    for (int tick = 0; tick < 2 * TICKS_PER_SECOND; ++tick) {
        level.model().tick();
    }
    CHECK(rock->IsActive());
    rock->setVelocity({ 0.5, 0 });
    for (int tick = 0; tick < TICKS_PER_SECOND / 2 - 1; ++tick) {
        level.model().tick();
    }
    CHECK(rock->IsActive());
    // It keeps running even if the ricochet stops again
    rock->setVelocity({ 0, 0 });
    level.model().tick();
    CHECK(rock->isImploding());
}

TEST_CASE("A stationary ricocheting object respawns, materialising, once its time to live is up")
{
    TestLevel level(rockLevel(200, 200, R"("ricochet": { "speed": 0, "timeToLive": 0.5 })", BOX));
    auto rock = level.shape("rock");
    const double size = extent(*rock);
    const auto colour = rock->getVec().front();
    rock->setVelocity({ 0.5, 0 });
    for (int tick = 0; tick < TICKS_PER_SECOND / 2; ++tick) {
        level.model().tick();
    }
    REQUIRE(rock->isImploding());
    level.model().takeArenaSounds();
    while (rock->isImploding()) {
        level.model().tick();
    }
    // It reappears where it started, stationary, small and dark, with the
    // sound of an ejection
    level.model().tick();
    CHECK(rock->isMaterialising());
    CHECK_FALSE(rock->IsActive());
    CHECK(rock->isVisible());
    CHECK(rock->getPosX() == Approx(200));
    CHECK(rock->getPosY() == Approx(200));
    CHECK(speedOf(*rock) == 0);
    CHECK(rock->getVec().size() == 4);
    CHECK(extent(*rock) < size / 2);
    CHECK(rock->getVec().front().r < colour.r / 2);
    auto sounds = level.model().takeArenaSounds();
    REQUIRE(sounds.size() == 1);
    CHECK(sounds.front().kind == ArenaSound::Kind::Ejection);
    // It grows and brightens to its full size and colour, then it's active
    const double growing = extent(*rock);
    for (int tick = 0; tick < 10; ++tick) {
        level.model().tick();
    }
    CHECK(extent(*rock) > growing);
    while (rock->isMaterialising()) {
        level.model().tick();
    }
    CHECK(rock->IsActive());
    CHECK(extent(*rock) == Approx(size));
    CHECK(rock->getVec().front().r == colour.r);
    // And waits, stationary, for something to set it moving again
    for (int tick = 0; tick < 2 * TICKS_PER_SECOND; ++tick) {
        level.model().tick();
    }
    CHECK(rock->IsActive());
    CHECK(rock->getPosX() == Approx(200));
    rock->setVelocity({ 0.5, 0 });
    for (int tick = 0; tick < TICKS_PER_SECOND / 2; ++tick) {
        level.model().tick();
    }
    CHECK(rock->isImploding());
}

TEST_CASE("A respawning ricocheting object waits for the ship to get out of the way")
{
    TestLevel level(rockLevel(200, 200, R"("ricochet": { "speed": 0, "timeToLive": 0.5 })", BOX));
    auto rock = level.shape("rock");
    rock->setVelocity({ 0.5, 0 });
    for (int tick = 0; tick < TICKS_PER_SECOND / 2; ++tick) {
        level.model().tick();
    }
    REQUIRE(rock->isImploding());
    level.model().shipModel().setShipX(200);
    level.model().shipModel().setShipY(200);
    for (int tick = 0; tick < 2 * TICKS_PER_SECOND; ++tick) {
        level.model().shipModel().setShipX(200);
        level.model().shipModel().setShipY(200);
        level.model().tick();
    }
    CHECK_FALSE(rock->isMaterialising());
    CHECK_FALSE(rock->isVisible());
    level.model().shipModel().setShipX(1900);
    level.model().shipModel().setShipY(1900);
    level.model().tick();
    CHECK(rock->isMaterialising());
}

TEST_CASE("A moving ricocheting object doesn't respawn once its time to live is up")
{
    TestLevel level(rockLevel(
        200, 200, R"("ricochet": { "angle": 0, "speed": 1, "timeToLive": 0.5 })", BOX));
    auto rock = level.shape("rock");
    for (int tick = 0; tick < 3 * TICKS_PER_SECOND; ++tick) {
        level.model().tick();
    }
    CHECK_FALSE(rock->isMaterialising());
    CHECK_FALSE(rock->isVisible());
}

// Moves the ship from (500, 500) left, a unit a tick, until something hits it
RicochetHit driveShipLeft(TestLevel& level)
{
    auto& ship = level.model().shipModel();
    std::vector<RicochetHit> hits;
    for (int tick = 0; tick < 200 && hits.empty(); ++tick) {
        ship.setShipX(500 - tick);
        ship.setShipY(500);
        level.model().tick();
        hits = level.model().takeRicochetHits();
    }
    if (hits.empty()) {
        FAIL("Nothing hit the ship");
    }
    REQUIRE(hits.size() == 1);
    return hits[0];
}

void moveShipAway(TestLevel& level)
{
    auto& ship = level.model().shipModel();
    ship.setShipX(1900);
    ship.setShipY(1900);
    ship.setDx(0);
    ship.setDy(0);
    ship.setSpin(0);
}

TEST_CASE("A stationary ricocheting object respawns after the ship hits it")
{
    TestLevel level(rockLevel(400, 500, R"("ricochet": { "speed": 0, "timeToLive": 5 })", FAR_WALL));
    auto rock = level.shape("rock");
    CHECK(driveShipLeft(level).target == RicochetHit::Target::Ship);
    REQUIRE(rock->isImploding());
    moveShipAway(level);
    while (rock->isImploding()) {
        level.model().tick();
    }
    level.model().tick();
    CHECK(rock->isMaterialising());
    CHECK(rock->getPosX() == Approx(400));
    CHECK(rock->getPosY() == Approx(500));
    CHECK(speedOf(*rock) == 0);
}

TEST_CASE("A moving ricocheting object doesn't respawn after hitting the ship")
{
    TestLevel level(rockLevel(
        400, 500, R"("ricochet": { "angle": -90, "speed": 1, "timeToLive": 5 })", FAR_WALL));
    auto rock = level.shape("rock");
    level.model().shipModel().setShipX(500);
    level.model().shipModel().setShipY(500);
    CHECK(hitShip(level).target == RicochetHit::Target::Ship);
    REQUIRE(rock->isImploding());
    moveShipAway(level);
    for (int tick = 0; tick < 2 * TICKS_PER_SECOND; ++tick) {
        level.model().tick();
    }
    CHECK_FALSE(rock->isMaterialising());
    CHECK_FALSE(rock->isVisible());
}
