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
#include <optional>
#include <string>

using Catch::Approx;
using marengo::amaze::CAPTURE_RECHARGE_SECONDS;
using marengo::amaze::CAPTURE_SECONDS;
using marengo::amaze::GameModel;
using marengo::amaze::GameShape;
using marengo::amaze::GameState;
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
// on (x, y), moving at the angle and speed
std::string level(double shipRotation, double x, double y, double angle, double speed)
{
    return std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 500, "y": 500, "rotation": {} }},
          "walls": [ {{ "points": [[1500, 1500], [1600, 1500]] }} ],
          "specialObjects": [ {{
            "lines": [ {{ "points": [[{}, {}], [{}, {}], [{}, {}], [{}, {}]], "closed": true }} ],
            "ricochet": {{ "angle": {}, "speed": {} }}, "name": "rock" }} ] }})",
        shipRotation,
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
