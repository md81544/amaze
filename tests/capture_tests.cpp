// Tests for the ship's capture field (see GameModel::activateCapture()), by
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

// Runs (for up to the capture field's time) until a ricochet hits something
std::optional<RicochetHit> runUntilHit(TestLevel& level)
{
    for (int tick = 0; tick < CAPTURE_TICKS; ++tick) {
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

TEST_CASE("The capture field lasts a set time, then must fully recharge before it can be used")
{
    TestLevel test(level(0, 1000, 1000, 0, 0));
    GameModel& model = test.model();
    CHECK_FALSE(model.captureActive());
    CHECK(model.captureCharge() == 1);

    model.activateCapture();
    CHECK(model.captureActive());
    test.ticks(CAPTURE_TICKS / 2);
    CHECK(model.captureCharge() == Approx(0.5));
    // Activating it again doesn't make it last longer
    model.activateCapture();
    test.ticks(CAPTURE_TICKS / 2 - 1);
    CHECK(model.captureActive());
    test.ticks(1);
    CHECK_FALSE(model.captureActive());
    CHECK(model.captureCharge() == 0);

    // It can't be used while it's recharging
    test.ticks(RECHARGE_TICKS / 2);
    CHECK(model.captureCharge() == Approx(0.5));
    model.activateCapture();
    CHECK_FALSE(model.captureActive());
    test.ticks(RECHARGE_TICKS / 2 - 1);
    CHECK(model.captureCharge() < 1);
    model.activateCapture();
    CHECK_FALSE(model.captureActive());
    test.ticks(1);
    CHECK(model.captureCharge() == 1);
    model.activateCapture();
    CHECK(model.captureActive());

    // Only while the game is running
    model.setGameState(GameState::Paused);
    test.ticks(CAPTURE_TICKS);
    CHECK(model.captureActive());
}

TEST_CASE("A ricochet hitting the front of the ship while the capture field is on is captured")
{
    // Coming down onto the ship's nose (the ship points up)
    TestLevel test(level(0, 500, 420, 180, 0.5));
    test.model().activateCapture();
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
    TestLevel test(level(0, 500, 580, 0, 0.5));
    test.model().activateCapture();
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Ship);
    CHECK(test.model().capturedRicochets() == 0);
    CHECK(test.model().shield() < 1);
}

TEST_CASE("Without the capture field, a ricochet hitting the front of the ship damages it")
{
    TestLevel test(level(0, 500, 420, 180, 0.5));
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
        // Switched on as it's about to reach the field
        test.ticks(140);
        test.model().activateCapture();
        const auto hit = runUntilHit(test);
        REQUIRE(hit.has_value());
        CHECK(hit->target == RicochetHit::Target::Captured);
        CHECK(test.model().capturedRicochets() == 1);
    }
}

TEST_CASE("The capture field turns with the ship")
{
    // The ship points left; the rock comes from the left
    TestLevel test(level(90, 420, 500, -90, 0.5));
    test.model().activateCapture();
    const auto hit = runUntilHit(test);
    REQUIRE(hit.has_value());
    CHECK(hit->target == RicochetHit::Target::Captured);
}
