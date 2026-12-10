#pragma once

#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "gameshape.h"
#include "scheduler.h"
#include "shipmodel.h"
#include "utils.h"

// This class acts as the MVC "model" for the game.
// Note other models exist and are aggredated here
// (e.g. the shipModel)

// All "GameShape" objects are stored in this object.

// Note the "arena" is arbitrarily 2000x2000 "units"
// in dimension. The viewport is 320x240 of these units.
// The View model displays the viewport at the size of
// the physical window and scales the "units" to pixels
// accordingly.

namespace marengo {
namespace amaze {

// Simulation rate. All per-tick values (physics, schedule durations, etc.) are
// tuned for this rate.
constexpr int TICKS_PER_SECOND = 120;

// For speeds shown to the player, the ship (39 units from nose to the tips of
// its fins) is taken to be 10m long
constexpr double METRES_PER_UNIT = 10.0 / 39.0;

// The capture field (see GameModel::setCaptureHeld()) can be on for this long
// from fully charged, and takes this long to recharge from empty
constexpr double CAPTURE_SECONDS = 2.0;
constexpr double CAPTURE_RECHARGE_SECONDS = 8.0;
// The field is a cone in front of the ship, this many degrees either side of
// the ship's direction, reaching from its nose out to a ship's length (39
// units) beyond it. Distances are from the ship's centre.
constexpr double CAPTURE_HALF_ANGLE = 30.0;
constexpr double CAPTURE_NEAR = 20.0;
constexpr double CAPTURE_FAR = CAPTURE_NEAR + 39.0;

// Ballast (captured ricochets) is fired at this speed, in units per tick
constexpr double FIRE_SPEED = 2.0;
// The most ballast the ship can hold
constexpr int MAX_BALLAST = 6;

enum class GameState {
    GetReady, // level loaded, about to start
    Running, // normal operation
    Exploding, // ship is exploding
    Dead, // ship has been destroyed: game over
    Succeeded, // found the exit
    Paused, // game is paused
    Quit, // user requested to quit
    Menu // Level selection / options etc
};

struct Impact {
    // How fast the part of the ship which was hit was moving towards the
    // obstacle
    double speed { 0.0 };
    // The ship had to be pushed clear of the obstacle, e.g. after rotating
    // into it
    bool pushed { false };
    // The ship only hit soft walls, which slow impacts don't damage it on
    bool soft { false };
};

// A piece of debris falling into a gravity object, to show its field
struct GravityDebris {
    QPointF pos; // relative to the object's centre
    QPointF velocity; // units per tick
    int age { 0 }; // ticks since it appeared
};

// A ricochet hitting something (other than a wall), which makes it implode
struct RicochetHit {
    enum class Target {
        Breakable, // which it broke
        Ship, // which it damaged and knocked
        Captured, // by the ship's capture field
        Ejector // which it destroyed
    };
    Target target;
    QPointF position; // the ricochet's
    double damage { 0.0 }; // to the ship's shield
    const GameShape* ricochet { nullptr };
    const GameShape* struck { nullptr }; // the breakable or ejector
};

// Something in the arena making a noise, which sounds quieter the further it
// is from the ship
struct ArenaSound {
    enum class Kind {
        Ejection, // an ejector ejecting a ricochet
        Implosion // a ricochet imploding
    };
    Kind kind;
    QPointF position;
};

struct GravityField {
    std::shared_ptr<GameShape> shape;
    std::vector<GravityDebris> debris;
};

class GameModel final {
public:
    explicit GameModel(const std::string& dataPath);

    // Reset the model to a state ready for a new Level:
    void initialise(const std::string& levelFileName);
    void levelLoad(const std::string& filename);

    const std::string getDataPath();

    void buildBreakableExplosionShape();

    std::string levelFileName() const;
    void setLevelFileName(const std::string& filename);

    std::string levelDescription() const;
    void setLevelDescription(const std::string& value);
    // Shown before the level starts instead of "Get Ready", if not empty:
    // plain text or HTML (see LEVEL_FORMAT.md)
    const std::string& levelIntroduction() const;

    // The ship is replaced when a level loads, so don't keep this reference
    // beyond the current tick
    ShipModel& shipModel();
    const ShipModel& shipModel() const;

    std::tuple<GameShapeType, std::shared_ptr<GameShape>> collisionDetect() const;
    // Bounces the ship off the obstacle(s) it's touching
    Impact bounceShip();

    // Advances special objects, the ship, explosions etc. by one simulation tick
    void tick();
    const std::vector<std::shared_ptr<GameShape>>& getAllDynamicObjects() const;

    void togglePause();
    bool gameIsPaused(); // returns true if paused
    GameState getGameState();
    void setGameState(GameState state);
    // Shows a breakable breaking, at the given position, or if none, following
    // the ship (which broke it)
    void setBreakableExploding(bool value = true, std::optional<QPointF> position = std::nullopt);
    // What ricochets have hit since this was last called
    std::vector<RicochetHit> takeRicochetHits();
    // What has made a noise in the arena since this was last called
    std::vector<ArenaSound> takeArenaSounds();

    // The ship's shield, from 1 (full) down to 0, when the ship is destroyed
    double shield() const;
    // Weakens the shield according to the speed of an impact. Being pushed
    // clear of an obstacle counts as at least a graze.
    void shieldImpact(const Impact& impact);
    // Whether an impact was only with soft walls, and too slow to weaken the
    // shield
    static bool cushioned(const Impact& impact);
    void rechargeShield(double amount);
    // e.g. the shield carried over from the previous level
    void setShield(double value);

    // The pull on the ship (as a change in its velocity per tick) of the
    // strongest gravity affecting it, or 0 if none is
    double gravitationalPull() const;

    // Debris falling into each object with gravity
    const std::vector<GravityField>& gravityFields() const;

    // The capture field is on while its control is held (and it has some
    // charge): ricochets in front of the ship are pulled towards it, and are
    // captured rather than doing damage if they hit it from in front. Once it
    // has hold of a ricochet, it's captured wherever it touches the ship,
    // even if the field is switched off or runs out of charge meanwhile
    // (unless it gets out of reach, bounces off a wall, or the ballast fills
    // up first). Its
    // charge runs down while it's on, lasting CAPTURE_SECONDS from full, and
    // recharges while it's off, taking CAPTURE_RECHARGE_SECONDS from empty.
    // It can be switched on again whenever it has some charge. If it runs
    // out, it switches off, and needs the control pressing again. Nor does it
    // switch on while the ship's ballast is full (see MAX_BALLAST), and it
    // switches off when it fills up.
    void setCaptureHeld(bool held);
    bool captureActive() const;
    // How the capture field has failed since this was last called, if it has
    enum class CaptureFailure {
        None,
        OutOfCharge, // it ran out while on
        BallastFull, // its control was pressed while the ballast was full
    };
    CaptureFailure takeCaptureFailure();
    // From 1 (fully charged) down to 0 as it's used, and back up as it recharges
    double captureCharge() const;
    // How many ticks it's been on for, in all (for animating it)
    int captureTicks() const;
    // How many ricochets the ship has captured and not yet fired (its ballast)
    int capturedRicochets() const;
    // Whether the ship holds MAX_BALLAST, so can't capture any more
    bool ballastFull() const;
    // Gives the ship this much ballast (up to MAX_BALLAST), replacing any it
    // has, e.g. that carried over from the previous level. (They're small
    // rocks, whatever the ship captured.)
    void setBallast(int count);
    // Fires a ricochet the ship has captured, if it has any, from its nose at
    // FIRE_SPEED in the direction it's pointing. Returns false if it has
    // none, or there's no room for it (a wall in the way).
    bool fireBallast();
private:
    std::string m_dataPath { "" };

    std::string m_levelFileName;
    std::string m_levelDescription;
    std::string m_levelIntroduction;

    // Container for all GameShapes in the game:
    std::vector<std::shared_ptr<GameShape>> m_allDynamicGameShapes;

    std::unique_ptr<ShipModel> m_shipModel;

    std::vector<GravityField> m_gravityFields;
    // Sets up the debris for the level's objects with gravity
    void createGravityFields();

    std::shared_ptr<GameShape> m_breakableExplosionShape;
    bool m_breakableExploding { false };
    std::optional<QPointF> m_breakableExplosionPosition;
    std::vector<RicochetHit> m_ricochetHits;
    std::vector<ArenaSound> m_arenaSounds;

    GameState m_gameState { GameState::Running };
    // Combined contact with all obstacles the ship is touching (see
    // Shape::contact())
    std::optional<Shape::Contact> shipContact() const;
    bool shipTouchesObstacle() const;
    // Whether it touches any obstacle other than a soft wall
    bool shipTouchesHardObstacle() const;
    // Changes the ship's motion and spin as it's hit at the contact by
    // something moving at obstacleVelocity, whose mass relative to the ship's
    // is 1 / obstacleInverseMass (so 0 for walls, which don't move). Returns
    // how fast they were moving towards each other (0 if they weren't).
    double knockShip(
        const Shape::Contact& contact, QPointF obstacleVelocity, double obstacleInverseMass);
    // Moves a ricochet (see GameShape::setRicochet()) one tick, bouncing it
    // off walls without losing speed, under the pull of other objects'
    // gravity. If it hits a breakable or the ship, it implodes (but if it's
    // too slow to break a breakable, it bounces off it).
    void moveRicochet(const std::shared_ptr<GameShape>& shape);
    // Whether the ricochet is hitting a breakable (going fast enough to break
    // it) or the ship, and if so makes it implode, doing whatever damage it does
    bool ricochetHit(const std::shared_ptr<GameShape>& shape);
    void ricochetHitsShip(const std::shared_ptr<GameShape>& shape);
    // Makes a ricochet implode (see GameShape::implode()), with a sound
    void implodeRicochet(GameShape& rock);
    // Respawns a ricochet (see GameShape::setRespawns()) once its implosion
    // has finished, unless the ship is in the way, with an ejection sound
    void respawnRicochet(GameShape& rock);
    // Ejects a ricochet from the ejector (see GameShape::setEjector()), unless
    // a wall's in the way
    void eject(const std::shared_ptr<GameShape>& ejector);
    // Adds a shape to those drawn, under the ship (and its flames etc.)
    void addShapeBelowShip(std::shared_ptr<GameShape> shape);
    // Removes ricochets made during play (see GameShape::isEjected()) which
    // have finished (and aren't ballast)
    void removeFinishedEjectedRicochets();
    // Whether a point is within the capture field's angle of the ship's direction
    bool inCaptureAngle(QPointF point) const;
    // Whether the capture field is on and the point is in it (within its
    // angle and reach)
    bool inCaptureField(QPointF point) const;
    // The velocity of a ricochet at the point after a tick of being reeled
    // in by the capture field: slowed relative to the ship, and pulled
    // towards its nose
    QPointF captureVelocity(QPointF point, QPointF velocity) const;
    void tickCapture();
    bool m_captureOn { false };
    CaptureFailure m_captureFailure { CaptureFailure::None };
    int m_captureTicks { 0 };
    double m_captureCharge { 1.0 };
    // Captured ricochets (hidden and inactive), last captured last
    std::vector<std::shared_ptr<GameShape>> m_ballast;
    // As shipContact(), for a shape touching walls (only), and optionally
    // breakables too
    std::optional<Shape::Contact> wallContact(
        const GameShape& shape, bool breakablesAreWalls = false) const;
    bool touchesWall(const GameShape& shape, bool breakablesAreWalls = false) const;
    // Whether a wall (or breakable) lies across the line between two points
    bool wallBetween(QPointF a, QPointF b) const;
    // Moves the ship away from obstacles it's touching, until it's clear or
    // has moved a limited distance. Returns true if it's clear.
    bool pushShipClear();
    double m_shield { 1.0 };
    // So that an impact (which may include a few smaller bounces) only
    // weakens the shield once: the largest recent damage, and how long ago
    double m_recentShieldDamage { 0.0 };
    int m_ticksSinceShieldDamage { 0 };
    Scheduler m_scheduler;
};

} // namespace amaze
} // namespace marengo
