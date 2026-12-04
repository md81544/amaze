// Tests for the ship's capture field (see GameModel::setCaptureHeld()), by
// running the GameModel's simulation

#include "gamemodel.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <numbers>
#include <optional>
#include <string>

using Catch::Approx;
using marengo::amaze::CAPTURE_FAR;
using marengo::amaze::CAPTURE_RECHARGE_SECONDS;
using marengo::amaze::CAPTURE_SECONDS;
using marengo::amaze::GameModel;
using marengo::amaze::FIRE_SPEED;
using marengo::amaze::GameShape;
using marengo::amaze::GameState;
using marengo::amaze::MAX_BALLAST;
using marengo::amaze::RicochetHit;
using marengo::amaze::TICKS_PER_SECOND;

namespace {

class TestLevel {
public:
    explicit TestLevel(const std::string& contents)
        : m_path(std::filesystem::temp_directory_path() / "amaze_capture_test.lvl")
        , m_model(m_path.parent_path().string())
    {
        std::ofstream(m_path) << contents;
        load();
    }
    ~TestLevel()
    {
        std::filesystem::remove(m_path);
    }
    void load()
    {
        m_model.levelLoad(m_path.string());
        m_model.setGameState(GameState::Running);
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
    void ticks(int n)
    {
        for (int i = 0; i < n; ++i) {
            m_model.tick();
        }
    }

private:
    std::filesystem::path m_path;
    GameModel m_model;
};

const int CAPTURE_TICKS = static_cast<int>(CAPTURE_SECONDS * TICKS_PER_SECOND);
const int RECHARGE_TICKS = static_cast<int>(CAPTURE_RECHARGE_SECONDS * TICKS_PER_SECOND);
// The ricochets in these tests reach the ship within about a quarter of a
// second, while the field is still on
static_assert(CAPTURE_SECONDS >= 0.3, "the tests' ricochets need longer to reach the ship");

// The ship at (500, 500) with the given rotation, and a 10 x 10 rock centred
// on (x, y), moving at the angle and speed, plus any other walls and breakables
std::string level(
    double shipRotation,
    double x,
    double y,
    double angle,
    double speed,
    const std::string& walls = "",
    const std::string& breakables = "")
{
    return std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 500, "y": 500, "rotation": {} }},
          "walls": [ {{ "points": [[1500, 1500], [1600, 1500]] }}{} ],
          "breakables": [ {} ],
          "specialObjects": [ {{
            "lines": [ {{ "points": [[{}, {}], [{}, {}], [{}, {}], [{}, {}]], "closed": true }} ],
            "ricochet": {{ "angle": {}, "speed": {} }}, "name": "rock" }} ] }})",
        shipRotation,
        walls.empty() ? "" : ", " + walls,
        breakables,
        x - 5,
        y - 5,
        x + 5,
        y - 5,
        x + 5,
        y + 5,
        x - 5,
        y + 5,
        angle,
        speed);
}

// Runs (for up to a few seconds) until a ricochet hits something
std::optional<RicochetHit> runUntilHit(TestLevel& level)
{
    for (int tick = 0; tick < 5 * TICKS_PER_SECOND; ++tick) {
        level.model().tick();
        auto hits = level.model().takeRicochetHits();
        if (!hits.empty()) {
            REQUIRE(hits.size() == 1);
            return hits[0];
        }
    }
    return std::nullopt;
}

// Captures the rock (coming down onto the ship's nose from just in front of
// it), leaving the capture field off
void captureRock(TestLevel& test)
{
    test.model().setCaptureHeld(true);
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    REQUIRE(hit->target == RicochetHit::Target::Captured);
    test.model().setCaptureHeld(false);
    REQUIRE(test.model().capturedRicochets() == 1);
}

double speedOf(const GameShape& shape)
{
    return std::hypot(shape.getVelocity().x(), shape.getVelocity().y());
}

} // namespace

TEST_CASE("The capture field is on while held, using up its charge, which recharges while it's off")
{
    TestLevel test(level(0, 1000, 1000, 0, 0));
    GameModel& model = test.model();
    CHECK_FALSE(model.captureActive());
    CHECK(model.captureCharge() == 1);

    // Held for half its time: half its charge
    model.setCaptureHeld(true);
    CHECK(model.captureActive());
    test.ticks(CAPTURE_TICKS / 2);
    CHECK(model.captureActive());
    CHECK(model.captureCharge() == Approx(0.5));

    // Let go, it's off, and recharges from what's left
    model.setCaptureHeld(false);
    CHECK_FALSE(model.captureActive());
    test.ticks(RECHARGE_TICKS / 4);
    CHECK(model.captureCharge() == Approx(0.75));

    // It can be used again before it's fully recharged, for as long as its
    // charge lasts
    model.setCaptureHeld(true);
    CHECK(model.captureActive());
    test.ticks(CAPTURE_TICKS * 3 / 4 - 1);
    CHECK(model.captureActive());
    test.ticks(1);
    CHECK_FALSE(model.captureActive());
    CHECK(model.captureCharge() == 0);

    // With no charge at all, it can't be switched on
    model.setCaptureHeld(true);
    CHECK_FALSE(model.captureActive());

    // Having run out, it doesn't come back on by itself as it recharges...
    test.ticks(RECHARGE_TICKS / 10);
    CHECK(model.captureCharge() > 0);
    CHECK_FALSE(model.captureActive());
    // ...but can be switched on again straight away, with what charge it has
    model.setCaptureHeld(true);
    CHECK(model.captureActive());
    int ticksOn = 0;
    while (model.captureActive() && ticksOn < CAPTURE_TICKS) {
        test.ticks(1);
        ++ticksOn;
    }
    CHECK_FALSE(model.captureActive());
    CHECK(ticksOn <= CAPTURE_TICKS / 10 + 1);

    // From empty, it takes the full recharge time to recharge fully
    test.ticks(RECHARGE_TICKS - 1);
    CHECK(model.captureCharge() < 1);
    test.ticks(1);
    CHECK(model.captureCharge() == 1);
    model.setCaptureHeld(true);
    CHECK(model.captureActive());

    // Its charge is only used while the game is running
    model.setGameState(GameState::Paused);
    test.ticks(CAPTURE_TICKS);
    CHECK(model.captureActive());
    CHECK(model.captureCharge() == 1);
}

TEST_CASE("A ricochet hitting the front of the ship while the capture field is on is captured")
{
    // Coming down onto the ship's nose (the ship points up)
    TestLevel test(level(0, 500, 455, 180, 1));
    test.model().setCaptureHeld(true);
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Captured);
    CHECK(test.model().capturedRicochets() == 1);
    CHECK(test.model().shield() == 1);
    auto rock = test.shape("rock");
    CHECK_FALSE(rock->IsActive());
    CHECK_FALSE(rock->isVisible());
    CHECK_FALSE(rock->isImploding());

    // Ricochets captured are lost when the level is loaded again
    test.load();
    CHECK(test.model().capturedRicochets() == 0);
}

TEST_CASE("The capture field doesn't protect the ship from ricochets hitting it from behind")
{
    // Coming up into the ship's tail
    TestLevel test(level(0, 500, 545, 0, 1));
    test.model().setCaptureHeld(true);
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Ship);
    CHECK(test.model().capturedRicochets() == 0);
    CHECK(test.model().shield() < 1);
}

TEST_CASE("Without the capture field, a ricochet hitting the front of the ship damages it")
{
    TestLevel test(level(0, 500, 455, 180, 1));
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Ship);
    CHECK(test.model().capturedRicochets() == 0);
}

TEST_CASE("The capture field pulls in ricochets passing in front of the ship")
{
    // Passing from left to right, 40 units in front of the ship's centre, so
    // clear of its nose
    const std::string passing = level(0, 400, 460, -90, 0.5);
    {
        TestLevel test(passing);
        CHECK_FALSE(runUntilHit(test).has_value());
        CHECK(test.shape("rock")->getPosX() > 500);
        CHECK(test.shape("rock")->IsActive());
    }
    {
        TestLevel test(passing);
        // Switched on (and held) as it's about to reach the field
        test.ticks(140);
        test.model().setCaptureHeld(true);
        const auto hit = runUntilHit(test);
        REQUIRE(hit.has_value());
        CHECK(hit->target == RicochetHit::Target::Captured);
        CHECK(test.model().capturedRicochets() == 1);
    }
}

TEST_CASE("The capture field turns with the ship")
{
    // The ship points left; the rock comes from the left
    TestLevel test(level(90, 455, 500, -90, 1));
    test.model().setCaptureHeld(true);
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Captured);
}

TEST_CASE("Captured ballast is fired from the ship's nose, in the direction it's pointing")
{
    for (double rotation : { 0.0, 90.0 }) {
        INFO(rotation);
        // The rock comes at the ship's nose
        const double radians = rotation * std::numbers::pi / 180.0;
        const QPointF forward(-std::sin(radians), -std::cos(radians));
        const QPointF start = QPointF(500, 500) + forward * 45;
        TestLevel test(level(rotation, start.x(), start.y(), rotation + 180, 1));
        captureRock(test);
        auto rock = test.shape("rock");

        REQUIRE(test.model().fireBallast());
        CHECK(test.model().capturedRicochets() == 0);
        CHECK(rock->IsActive());
        CHECK(rock->isVisible());
        CHECK(rock->getVelocity().x() == Approx(forward.x() * FIRE_SPEED).margin(1e-9));
        CHECK(rock->getVelocity().y() == Approx(forward.y() * FIRE_SPEED).margin(1e-9));
        // Just clear of the nose (20 units from the ship's centre)
        const QPointF offset = QPointF(rock->getPosX(), rock->getPosY()) - QPointF(500, 500);
        CHECK(QPointF::dotProduct(offset, forward) > 20);
        CHECK(QPointF::dotProduct(offset, forward) < 35);
        CHECK_FALSE(rock->intersectCheck(test.model().shipModel().shipGameShape()));

        // It flies off as a ricochet, at its speed
        test.ticks(60);
        CHECK(speedOf(*rock) == Approx(FIRE_SPEED));
        CHECK(QPointF::dotProduct(QPointF(rock->getPosX(), rock->getPosY()) - QPointF(500, 500), forward)
              > 100);
        CHECK_FALSE(rock->isLeavingShip());
        CHECK(test.model().takeRicochetHits().empty());

        // There's nothing left to fire
        CHECK_FALSE(test.model().fireBallast());
    }
}

TEST_CASE("Ballast isn't pulled back in by the capture field as it's fired")
{
    TestLevel test(level(0, 500, 455, 180, 1));
    captureRock(test);
    test.model().setCaptureHeld(true);
    REQUIRE(test.model().fireBallast());
    auto rock = test.shape("rock");
    test.ticks(30);
    CHECK(speedOf(*rock) == Approx(FIRE_SPEED));
    CHECK(rock->getPosY() < 500 - CAPTURE_FAR);
    CHECK(test.model().capturedRicochets() == 0);
}

TEST_CASE("Ballast fired by a ship overtaking it doesn't hit the ship")
{
    TestLevel test(level(0, 500, 455, 180, 1));
    captureRock(test);
    // Flying forwards (up) faster than ballast is fired. (The ship moves by
    // -(dX, dY) each tick.)
    test.model().shipModel().setDy(4);
    REQUIRE(test.model().fireBallast());
    test.ticks(120);
    CHECK(test.model().takeRicochetHits().empty());
    CHECK(test.model().shield() == 1);
    CHECK(test.shape("rock")->IsActive());
}

TEST_CASE("Fired ballast behaves as any other ricochet")
{
    SECTION("It bounces off walls, and can come back and hit the ship")
    {
        TestLevel test(level(0, 500, 455, 180, 1, R"({ "points": [[400, 300], [600, 300]] })"));
        captureRock(test);
        REQUIRE(test.model().fireBallast());
        const auto hit = runUntilHit(test);
        REQUIRE(hit.has_value());
        CHECK(hit->target == RicochetHit::Target::Ship);
        CHECK(test.model().shield() < 1);
    }
    SECTION("It breaks breakables")
    {
        TestLevel test(
            level(0, 500, 455, 180, 1, "", R"({ "lines": [ { "points": [[400, 300], [600, 300]] } ] })"));
        // (The rock starts below the breakable, so doesn't reach it)
        captureRock(test);
        REQUIRE(test.model().fireBallast());
        const auto hit = runUntilHit(test);
        REQUIRE(hit.has_value());
        CHECK(hit->target == RicochetHit::Target::Breakable);
        CHECK_FALSE(test.shape("breakable_0")->IsActive());
    }
}

TEST_CASE("A ricochet can't touch the ship through a wall the ship pokes through")
{
    // A thin wall across the ship's nose (whose tip is at y = 480), as if the
    // ship had just rotated into it, and the rock coming down onto the tip of
    // the nose from beyond the wall
    const std::string poking
        = level(0, 500, 470, 180, 0.5, R"({ "points": [[450, 487], [550, 487]] })");
    SECTION("It isn't captured")
    {
        TestLevel test(poking);
        test.model().setCaptureHeld(true);
        CHECK_FALSE(runUntilHit(test).has_value());
        CHECK(test.model().capturedRicochets() == 0);
        CHECK(test.shape("rock")->IsActive());
    }
    SECTION("It doesn't damage the ship")
    {
        TestLevel test(poking);
        CHECK_FALSE(runUntilHit(test).has_value());
        CHECK(test.model().shield() == 1);
    }
}

TEST_CASE("Ballast can't be fired with a wall in the way")
{
    // A wall just in front of the ship's nose
    TestLevel test(level(0, 500, 455, 180, 1, R"({ "points": [[400, 470], [480, 470]] })"));
    // (The rock comes down beside the end of the wall)
    captureRock(test);
    test.model().shipModel().setShipX(450);
    CHECK_FALSE(test.model().fireBallast());
    CHECK(test.model().capturedRicochets() == 1);
    CHECK_FALSE(test.shape("rock")->IsActive());
    // Clear of it, it can
    test.model().shipModel().setShipX(500);
    CHECK(test.model().fireBallast());
}

namespace {

// A level with a rock coming at the ship (at (500, 500), pointing up) along
// the given angle and speed, aimed at the point
std::string approachLevel(double angle, double speed, QPointF aim)
{
    const double radians = angle * std::numbers::pi / 180.0;
    const QPointF direction(-std::sin(radians), -std::cos(radians));
    const QPointF start = aim - direction * 70;
    return level(0, start.x(), start.y(), angle, speed);
}

// Runs until the rock hits something, switching the capture field on as the
// rock comes within its reach
std::optional<RicochetHit> runSwitchingOnAsItArrives(TestLevel& test)
{
    auto rock = test.shape("rock");
    for (int tick = 0; tick < 5 * TICKS_PER_SECOND; ++tick) {
        if (std::hypot(rock->getPosX() - 500, rock->getPosY() - 500) < CAPTURE_FAR + 10) {
            test.model().setCaptureHeld(true);
        }
        test.model().tick();
        auto hits = test.model().takeRicochetHits();
        if (!hits.empty()) {
            return hits[0];
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("The capture field slows a fast ricochet, reeling it in rather than slinging it")
{
    // Fast, straight at the nose
    TestLevel test(approachLevel(180, 3, { 500, 440 }));
    auto rock = test.shape("rock");
    double speedAtCapture = 0;
    std::optional<RicochetHit> hit;
    for (int tick = 0; tick < 5 * TICKS_PER_SECOND && !hit; ++tick) {
        test.model().setCaptureHeld(true);
        speedAtCapture = speedOf(*rock);
        test.model().tick();
        auto hits = test.model().takeRicochetHits();
        if (!hits.empty()) {
            hit = hits[0];
        }
    }
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Captured);
    CHECK(speedAtCapture < 2);
}

TEST_CASE("A ricochet the capture field has hold of is captured wherever it touches the ship")
{
    // Fast, clipping the corner of the field on its way past the ship's
    // right wing. The field pulls it in, but it leaves the field's angle
    // before reaching the nose, so it touches the wing.
    TestLevel test(approachLevel(175, 3, { 525, 450 }));
    const auto hit = runSwitchingOnAsItArrives(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Captured);
    CHECK(test.model().shield() == 1);
}

TEST_CASE("The capture field keeps hold of a ricochet when it's switched off, and captures it")
{
    TestLevel test(approachLevel(180, 1, { 500, 440 }));
    auto rock = test.shape("rock");
    // Switched on as it arrives, until it has hold of it
    int ticks = 0;
    while (!rock->isCaught() && ticks++ < 5 * TICKS_PER_SECOND) {
        if (std::hypot(rock->getPosX() - 500, rock->getPosY() - 500) < CAPTURE_FAR + 10) {
            test.model().setCaptureHeld(true);
        }
        test.model().tick();
    }
    REQUIRE(rock->isCaught());
    test.model().setCaptureHeld(false);
    REQUIRE_FALSE(test.model().captureActive());
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Captured);
    CHECK(test.model().capturedRicochets() == 1);
    CHECK(test.model().shield() == 1);
    // The field's charge recharges as usual meanwhile, not having been used
    // to finish the capture
    CHECK(test.model().captureCharge() > 0.9);
}

TEST_CASE("The capture field keeps hold of a ricochet when its charge runs out, and captures it")
{
    // Straight down onto the nose, reaching the field just before its charge
    // runs out (with the field held on all the time)
    TestLevel test(level(0, 500, 500 - CAPTURE_FAR - 1 - (CAPTURE_TICKS - 5), 180, 1));
    auto rock = test.shape("rock");
    GameModel& model = test.model();
    bool ranOutWhileCaught = false;
    std::optional<RicochetHit> hit;
    for (int tick = 0; tick < 5 * TICKS_PER_SECOND && !hit; ++tick) {
        model.setCaptureHeld(true);
        model.tick();
        if (rock->isCaught() && !model.captureActive()) {
            ranOutWhileCaught = true;
        }
        auto hits = model.takeRicochetHits();
        if (!hits.empty()) {
            hit = hits[0];
        }
    }
    REQUIRE(ranOutWhileCaught);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Captured);
    CHECK(model.captureCharge() < 0.1);
    CHECK(model.shield() == 1);
}

TEST_CASE("A ricochet pulled against a wall by the capture field bounces away once it's off")
{
    // A stationary rock just beyond a wall in front of the ship
    TestLevel test(level(0, 500, 445, 0, 0, R"({ "points": [[440, 460], [560, 460]] })"));
    auto rock = test.shape("rock");
    GameModel& model = test.model();
    model.setCaptureHeld(true);
    test.ticks(60);
    model.setCaptureHeld(false);
    test.ticks(2 * TICKS_PER_SECOND);
    // Not stuck to the wall, nor pulled through it
    CHECK(model.capturedRicochets() == 0);
    CHECK(model.shield() == 1);
    CHECK(rock->IsActive());
    CHECK_FALSE(rock->isCaught());
    CHECK(speedOf(*rock) > 0.1);
    CHECK(rock->getPosY() < 460);
}

TEST_CASE("The capture field lets go of a ricochet that gets out of its reach")
{
    TestLevel test(approachLevel(180, 1, { 500, 440 }));
    auto rock = test.shape("rock");
    int ticks = 0;
    while (!rock->isCaught() && ticks++ < 5 * TICKS_PER_SECOND) {
        if (std::hypot(rock->getPosX() - 500, rock->getPosY() - 500) < CAPTURE_FAR + 10) {
            test.model().setCaptureHeld(true);
        }
        test.model().tick();
    }
    REQUIRE(rock->isCaught());
    test.model().setCaptureHeld(false);
    // (Knocked well away, e.g. by something else)
    rock->setPos(500, 500 - CAPTURE_FAR - 50);
    test.model().tick();
    CHECK_FALSE(rock->isCaught());
}


TEST_CASE("A captured ricochet loses its time to live, so lasts for ever once fired")
{
    // A rock with a second to live, which the ship captures straight away
    TestLevel test(std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 500, "y": 500 }},
          "specialObjects": [ {{
            "lines": [ {{ "points": [[495, 450], [505, 450], [505, 460], [495, 460]], "closed": true }} ],
            "ricochet": {{ "angle": 180, "speed": 1, "timeToLive": 1 }}, "name": "rock" }} ] }})"));
    captureRock(test);
    REQUIRE(test.model().fireBallast());
    auto rock = test.shape("rock");
    test.ticks(3 * TICKS_PER_SECOND);
    CHECK(rock->IsActive());
    CHECK_FALSE(rock->isImploding());
}

TEST_CASE("The ship starts with ballast it's given, which it can fire")
{
    // (The rock in the level is well out of the way)
    TestLevel test(level(0, 100, 100, 90, 0));
    GameModel& model = test.model();
    model.setBallast(2);
    CHECK(model.capturedRicochets() == 2);
    CHECK_FALSE(model.ballastFull());
    REQUIRE(model.fireBallast());
    test.ticks(TICKS_PER_SECOND);
    // Fired up from the ship's nose, and still going
    std::shared_ptr<GameShape> fired;
    for (const auto& shape : model.getAllDynamicObjects()) {
        if (shape->ricochets() && shape->IsActive() && shape->getName() != "rock") {
            fired = shape;
        }
    }
    REQUIRE(fired);
    CHECK(fired->isVisible());
    CHECK(fired->getVelocity().y() == Approx(-FIRE_SPEED));
    CHECK(fired->getPosY() < 500 - FIRE_SPEED * (TICKS_PER_SECOND - 1));
    CHECK(model.capturedRicochets() == 1);
    // Giving it ballast replaces what it has, up to the most it can hold
    model.setBallast(MAX_BALLAST + 3);
    CHECK(model.capturedRicochets() == MAX_BALLAST);
    model.setBallast(0);
    CHECK(model.capturedRicochets() == 0);
}

TEST_CASE("The capture field doesn't switch on while the ballast is full")
{
    TestLevel test(level(0, 500, 455, 180, 1));
    GameModel& model = test.model();
    model.setBallast(MAX_BALLAST);
    CHECK(model.ballastFull());
    model.setCaptureHeld(true);
    CHECK_FALSE(model.captureActive());
    // So the rock hits the ship
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Ship);
    CHECK(model.capturedRicochets() == MAX_BALLAST);
    // Once some's fired, it can switch on again
    model.setCaptureHeld(false);
    REQUIRE(model.fireBallast());
    model.setCaptureHeld(true);
    CHECK(model.captureActive());
}

TEST_CASE("The capture field switches off when the ballast fills up")
{
    TestLevel test(level(0, 500, 455, 180, 1));
    GameModel& model = test.model();
    model.setBallast(MAX_BALLAST - 1);
    model.setCaptureHeld(true);
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Captured);
    CHECK(model.ballastFull());
    CHECK_FALSE(model.captureActive());
}

namespace {

// The ship at (500, 500), pointing up, and a 10 x 10 rock just inside the
// capture field's reach, coming straight down at its nose, with a tenth of a
// second to live: not long enough to reach the ship
std::string shortLivedRockLevel()
{
    return R"({ "formatVersion": 2, "ship": { "x": 500, "y": 500 },
      "specialObjects": [ {
        "lines": [ { "points": [[495, 440], [505, 440], [505, 450], [495, 450]], "closed": true } ],
        "ricochet": { "angle": 180, "speed": 1, "timeToLive": 0.1 }, "name": "rock" } ] })";
}

} // namespace

TEST_CASE("A ricochet's time to live stands still while the capture field has hold of it")
{
    SECTION("Without the field, its time runs out before it reaches the ship")
    {
        TestLevel test(shortLivedRockLevel());
        test.ticks(TICKS_PER_SECOND / 10);
        CHECK(test.shape("rock")->isImploding());
    }
    SECTION("With it, it's captured")
    {
        TestLevel test(shortLivedRockLevel());
        captureRock(test);
        CHECK(test.model().shield() == 1);
    }
    SECTION("If the field lets go of it, its time runs out as normal")
    {
        TestLevel test(shortLivedRockLevel());
        auto rock = test.shape("rock");
        test.model().setCaptureHeld(true);
        test.ticks(TICKS_PER_SECOND / 10);
        REQUIRE(rock->isCaught());
        CHECK(rock->IsActive());
        test.model().setCaptureHeld(false);
        // (Knocked out of the field's reach, e.g. by something else)
        rock->setPos(500, 500 - CAPTURE_FAR - 50);
        test.ticks(1);
        REQUIRE_FALSE(rock->isCaught());
        CHECK(rock->IsActive());
        test.ticks(TICKS_PER_SECOND / 10);
        CHECK(rock->isImploding());
    }
}

TEST_CASE("A slow ricochet the capture field has hold of breaks a breakable in its way")
{
    // Coming slowly down at the ship's nose, with a breakable in between
    const std::string breakable = R"({ "lines": [ { "points": [[400, 465], [600, 465]] } ] })";
    SECTION("Without the field, it bounces off it")
    {
        TestLevel test(level(0, 500, 445, 180, 0.5, "", breakable));
        test.ticks(2 * TICKS_PER_SECOND);
        CHECK(test.shape("breakable_0")->IsActive());
        CHECK(test.shape("rock")->IsActive());
        CHECK(test.shape("rock")->getVelocity().y() < 0);
    }
    SECTION("With it, it breaks it")
    {
        TestLevel test(level(0, 500, 445, 180, 0.5, "", breakable));
        test.model().setCaptureHeld(true);
        const auto hit = runUntilHit(test);
        REQUIRE(hit.has_value());
        CHECK(hit->target == RicochetHit::Target::Breakable);
        CHECK_FALSE(test.shape("breakable_0")->IsActive());
        CHECK_FALSE(test.shape("rock")->IsActive());
    }
}
