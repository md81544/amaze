// Tests for ejectors: special objects which are machinery ejecting ricochets
// (see LEVEL_FORMAT.md), by running the GameModel's simulation

#include "gamemodel.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

using Catch::Approx;
using marengo::amaze::ArenaSound;
using marengo::amaze::GameModel;
using marengo::amaze::GameShape;
using marengo::amaze::GameState;
using marengo::amaze::RicochetHit;
using marengo::amaze::TICKS_PER_SECOND;

namespace {

class TestLevel {
public:
    explicit TestLevel(const std::string& contents)
        : m_path(std::filesystem::temp_directory_path() / "amaze_ejector_test.lvl")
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
    // The ricochets ejectors have ejected, which are still around
    std::vector<std::shared_ptr<GameShape>> ejected()
    {
        std::vector<std::shared_ptr<GameShape>> result;
        for (const auto& s : m_model.getAllDynamicObjects()) {
            if (s->isEjected()) {
                result.push_back(s);
            }
        }
        return result;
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

// A 20 x 20 ejector centred on (500, 500), with the ship well out of the way,
// plus any other special objects and walls
std::string ejectorLevel(
    const std::string& ejectorFields,
    const std::string& otherObjects = "",
    const std::string& walls = R"({ "points": [[1500, 1500], [1600, 1500]] })")
{
    return std::format(
        R"({{ "formatVersion": 2, "ship": {{ "x": 1900, "y": 1900 }},
          "walls": [ {} ],
          "specialObjects": [
            {{ "lines": [ {{ "points": [[490, 490], [510, 490], [510, 510], [490, 510]], "closed": true }} ],
               {}, "name": "machine" }}{} ] }})",
        walls,
        ejectorFields,
        otherObjects.empty() ? "" : ", " + otherObjects);
}

} // namespace

TEST_CASE("An ejector ejects a ricochet every period, in its direction, at its speed")
{
    TestLevel test(ejectorLevel(R"("ejector": { "angle": 90, "speed": 1.5, "period": 0.5 })"));
    // In its own colour
    const auto& line = test.shape("machine")->getVec().front();
    CHECK(line.r == 160);
    CHECK(line.g == 165);
    CHECK(line.b == 175);

    test.ticks(TICKS_PER_SECOND / 2 - 1);
    CHECK(test.ejected().empty());
    test.ticks(1);
    auto ejected = test.ejected();
    REQUIRE(ejected.size() == 1);
    const auto& rock = *ejected[0];
    CHECK(rock.IsActive());
    CHECK(rock.ricochets());
    // Leftwards (90 degrees anticlockwise from up), just clear of the ejector
    CHECK(rock.getVelocity().x() == Approx(-1.5));
    CHECK(rock.getVelocity().y() == Approx(0).margin(1e-9));
    CHECK(rock.getPosX() < 490);
    CHECK(rock.getPosX() > 460);
    CHECK(rock.getPosY() == Approx(500));
    CHECK_FALSE(rock.intersectCheck(test.shape("machine")));
    // A rock, in the ricochets' colour
    CHECK(rock.getVec().size() >= 5);
    CHECK(rock.getVec().front().r == 200);

    test.ticks(TICKS_PER_SECOND / 2);
    CHECK(test.ejected().size() == 2);
    test.ticks(TICKS_PER_SECOND);
    CHECK(test.ejected().size() == 4);
}

TEST_CASE("An ejector's direction turns as it spins")
{
    // Spinning a degree per tick (clockwise on screen), so after half a
    // second it's turned 60 degrees
    TestLevel test(ejectorLevel(R"("ejector": { "angle": 0, "speed": 1, "period": 0.5 }, "spin": 1)"));
    test.ticks(TICKS_PER_SECOND / 2);
    auto ejected = test.ejected();
    REQUIRE(ejected.size() == 1);
    // Up, turned 60 degrees clockwise: up and to the right
    CHECK(ejected[0]->getVelocity().x() == Approx(std::sin(std::numbers::pi / 3)));
    CHECK(ejected[0]->getVelocity().y() == Approx(-std::cos(std::numbers::pi / 3)));
}

TEST_CASE("Ejected ricochets last for their time to live, and are then removed")
{
    TestLevel test(ejectorLevel(R"("ejector": { "angle": 0, "speed": 1, "period": 10, "timeToLive": 1 })"));
    test.ticks(10 * TICKS_PER_SECOND);
    auto ejected = test.ejected();
    REQUIRE(ejected.size() == 1);
    auto rock = ejected[0];
    test.ticks(TICKS_PER_SECOND - 1);
    CHECK(rock->IsActive());
    test.ticks(1);
    CHECK_FALSE(rock->IsActive());
    CHECK(rock->isImploding());
    // Still there while it breaks apart, then gone
    CHECK(test.ejected().size() == 1);
    test.ticks(TICKS_PER_SECOND);
    CHECK(test.ejected().empty());
}

TEST_CASE("An ejector isn't destroyed by the ricochets it ejects, even spinning fast")
{
    TestLevel test(ejectorLevel(R"("ejector": { "angle": 0, "speed": 0.5, "period": 0.1 }, "spin": 10)"));
    test.ticks(5 * TICKS_PER_SECOND);
    CHECK(test.shape("machine")->IsActive());
    CHECK(test.ejected().size() == 50);
    CHECK(test.model().takeRicochetHits().empty());
}

TEST_CASE("Another ricochet hitting an ejector destroys it, and it breaks apart")
{
    TestLevel test(ejectorLevel(
        R"("ejector": { "angle": 0, "speed": 1, "period": 1 })",
        R"({ "lines": [ { "points": [[395, 495], [405, 495], [405, 505], [395, 505]], "closed": true } ],
             "ricochet": { "angle": -90, "speed": 2 }, "name": "rock" })"));
    auto machine = test.shape("machine");
    auto rock = test.shape("rock");
    test.ticks(60);
    CHECK_FALSE(machine->IsActive());
    CHECK(machine->isImploding());
    CHECK_FALSE(rock->IsActive());
    const auto hits = test.model().takeRicochetHits();
    REQUIRE(hits.size() == 1);
    CHECK(hits[0].target == RicochetHit::Target::Ejector);
    // It doesn't eject any more
    test.ticks(5 * TICKS_PER_SECOND);
    CHECK(test.ejected().empty());
}

TEST_CASE("An ejector doesn't eject into a wall")
{
    // A wall just above it
    TestLevel test(ejectorLevel(
        R"("ejector": { "angle": 0, "speed": 1, "period": 0.5 })",
        "",
        R"({ "points": [[400, 480], [600, 480]] })"));
    test.ticks(2 * TICKS_PER_SECOND);
    CHECK(test.ejected().empty());
}

TEST_CASE("Ricochets from an ejector can be captured, and fired back")
{
    // An ejector just above the ship, ejecting down at its nose
    TestLevel test(R"({ "formatVersion": 2, "ship": { "x": 500, "y": 600 },
      "specialObjects": [
        { "lines": [ { "points": [[490, 490], [510, 490], [510, 510], [490, 510]], "closed": true } ],
          "ejector": { "angle": 180, "speed": 1, "period": 0.5, "timeToLive": 3 }, "name": "machine" } ] })");
    GameModel& model = test.model();
    // Switched on as the first one arrives (it reaches the field about 0.35
    // seconds after it's ejected)
    test.ticks(TICKS_PER_SECOND / 2 + 30);
    model.setCaptureHeld(true);
    test.ticks(TICKS_PER_SECOND / 4);
    model.setCaptureHeld(false);
    REQUIRE(model.capturedRicochets() == 1);
    CHECK(model.shield() == 1);
    // It's kept, though it's past its time to live, and finished ones are removed
    test.ticks(5 * TICKS_PER_SECOND);
    CHECK(model.capturedRicochets() == 1);
    // Fired back up, it destroys the ejector. (Meanwhile more of its
    // ricochets have hit the ship and knocked it about, so it's put back
    // where it was, pointing up.)
    auto& ship = model.shipModel();
    ship.setRotation(-ship.rotation());
    ship.setSpin(0);
    ship.setDx(0);
    ship.setDy(0);
    ship.setShipX(500);
    ship.setShipY(600);
    REQUIRE(model.fireBallast());
    bool destroyed = false;
    for (int tick = 0; tick < TICKS_PER_SECOND && !destroyed; ++tick) {
        model.tick();
        for (const auto& hit : model.takeRicochetHits()) {
            destroyed = destroyed || hit.target == RicochetHit::Target::Ejector;
        }
    }
    CHECK(destroyed);
    CHECK_FALSE(test.shape("machine")->IsActive());
}

TEST_CASE("Ejecting a ricochet, and its imploding, make sounds where they happen")
{
    TestLevel test(ejectorLevel(R"("ejector": { "angle": 90, "speed": 1, "period": 10, "timeToLive": 1 })"));
    test.ticks(10 * TICKS_PER_SECOND - 1);
    CHECK(test.model().takeArenaSounds().empty());
    test.ticks(1);
    auto sounds = test.model().takeArenaSounds();
    REQUIRE(sounds.size() == 1);
    CHECK(sounds[0].kind == ArenaSound::Kind::Ejection);
    const auto rock = test.ejected().front();
    CHECK(sounds[0].position.x() == Approx(rock->getPosX()));
    CHECK(sounds[0].position.y() == Approx(rock->getPosY()));

    test.ticks(TICKS_PER_SECOND - 1);
    CHECK(test.model().takeArenaSounds().empty());
    test.ticks(1);
    sounds = test.model().takeArenaSounds();
    REQUIRE(sounds.size() == 1);
    CHECK(sounds[0].kind == ArenaSound::Kind::Implosion);
    CHECK(sounds[0].position.x() == Approx(rock->getPosX()));
    CHECK(sounds[0].position.y() == Approx(rock->getPosY()));
    // Only once, while it breaks apart
    test.ticks(TICKS_PER_SECOND / 2);
    CHECK(test.model().takeArenaSounds().empty());
}

TEST_CASE("Ballast fired with the ship's nose against an ejector destroys it")
{
    // An ejector above the ship, ejecting sideways (away from it)
    TestLevel test(R"({ "formatVersion": 2, "ship": { "x": 500, "y": 600 },
      "specialObjects": [
        { "lines": [ { "points": [[490, 490], [510, 490], [510, 510], [490, 510]], "closed": true } ],
          "ejector": { "angle": 90, "speed": 1, "period": 100 }, "name": "machine" } ] })");
    GameModel& model = test.model();
    auto& ship = model.shipModel();
    // Nosed up until it touches
    while (std::get<1>(model.collisionDetect()) == nullptr) {
        ship.setShipY(ship.y() - 0.25);
    }
    model.setBallast(1);
    REQUIRE(model.fireBallast());
    bool destroyed = false;
    for (int tick = 0; tick < TICKS_PER_SECOND && !destroyed; ++tick) {
        for (const auto& hit : model.takeRicochetHits()) {
            destroyed = destroyed || hit.target == RicochetHit::Target::Ejector;
        }
        model.tick();
    }
    CHECK(destroyed);
    CHECK_FALSE(test.shape("machine")->IsActive());
}

TEST_CASE("Ballast captured from an ejector right by it can be fired straight back at it")
{
    // An ejector above the ship, ejecting down at its nose
    TestLevel test(R"({ "formatVersion": 2, "ship": { "x": 500, "y": 600 },
      "specialObjects": [
        { "lines": [ { "points": [[490, 490], [510, 490], [510, 510], [490, 510]], "closed": true } ],
          "ejector": { "angle": 180, "speed": 0.5, "period": 2 }, "name": "machine" } ] })");
    GameModel& model = test.model();
    auto& ship = model.shipModel();
    while (std::get<1>(model.collisionDetect()) == nullptr) {
        ship.setShipY(ship.y() - 0.25);
    }
    const double touching = ship.y();
    // Close enough to capture what it ejects before it's clear of the ejector
    const double y = touching + 8;
    ship.setShipY(y);
    while (test.ejected().empty()) {
        model.tick();
        ship.setShipY(y);
    }
    model.setCaptureHeld(true);
    for (int tick = 0; tick < 3 * TICKS_PER_SECOND && model.capturedRicochets() == 0; ++tick) {
        model.tick();
        ship.setShipX(500);
        ship.setShipY(y);
        ship.setDx(0);
        ship.setDy(0);
    }
    model.setCaptureHeld(false);
    model.takeRicochetHits();
    REQUIRE(model.capturedRicochets() == 1);
    ship.setShipY(touching);
    REQUIRE(model.fireBallast());
    bool destroyed = false;
    for (int tick = 0; tick < TICKS_PER_SECOND && !destroyed; ++tick) {
        for (const auto& hit : model.takeRicochetHits()) {
            destroyed = destroyed || hit.target == RicochetHit::Target::Ejector;
        }
        model.tick();
    }
    CHECK(destroyed);
    CHECK_FALSE(test.shape("machine")->IsActive());
}
