#pragma once

#include "shape.h"

#include <optional>
#include <utility>
#include <vector>

// A shape's type affects little beyond what happens when the ship collides
// with it (Controller::collisionChecks()) and whether it moves, so it's an
// enum rather than subclasses.

namespace marengo {
namespace amaze {

enum class GameShapeType {
    UNINITIALISED,
    NEUTRAL,
    SHIP,
    FLAMES,
    OBSTRUCTION,
    FUEL,
    PRISONER,
    KEY,
    EXIT,
    BREAKABLE, // acts like OBSTRUCTION, but a ricochet breaks it
    SOFT_WALL, // acts like OBSTRUCTION, but slow impacts don't damage the ship
    SPECIAL // can move, spin and/or pull the ship with gravity
};

class GameShape final : public Shape {
public:
    GameShape();

    bool IsActive() const;
    void setIsActive(bool value);

    GameShapeType getGameShapeType() const;
    void setGameShapeType(const GameShapeType& value);

    std::string getName() const;
    void setName(const std::string& name);

    // The following are only used for special objects
    void move();
    float getRotationDelta() const;
    void setRotationDelta(float value);
    float getXDelta() const;
    float getYDelta() const;
    void setXDelta(float value);
    void setYDelta(float value);
    void setXMaxDifference(float value);
    void setYMaxDifference(float value);
    float getXMaxDifference() const;
    float getYMaxDifference() const;
    float getGravity() const;
    void setGravity(float value);
    float getPulsateAmount() const;
    void setPulsateAmount(float amount);
    // Following a path (see LEVEL_FORMAT.md) rather than using the deltas
    // above: it moves from its starting position through each offset in
    // turn, then back again, or if loop, straight back to the start and round
    // again. speed is the distance moved along the path per tick.
    void setPath(std::vector<std::pair<double, double>> offsets, double speed, bool loop);
    bool hasPath() const;
    const std::vector<std::pair<double, double>>& getPathOffsets() const;
    double getPathSpeed() const;
    bool getPathLoops() const;
    // Moving freely (see LEVEL_FORMAT.md), rather than with the deltas or a
    // path: it bounces off walls and is pulled by gravity, which GameModel
    // does, as it knows about the walls. move() only spins it. The velocity
    // is in units per tick. ticksToLive, if given, is how many ticks it has
    // until it expires.
    void setRicochet(QPointF velocity, std::optional<int> ticksToLive);
    bool ricochets() const;
    QPointF getVelocity() const;
    void setVelocity(QPointF velocity);
    // Counts down its time to live, if it has one, once it has started moving
    // (a stationary one doesn't age until something sets it moving), except
    // while the capture field has hold of it (see setCaught()); returns true
    // once it's expired
    bool ageOneTick();
    // So that it lasts for ever (e.g. once the ship has captured it)
    void clearTimeToLive();
    // Machinery which ejects ricochets (see LEVEL_FORMAT.md), which GameModel
    // does. The angle is degrees anticlockwise from up, relative to the
    // shape's starting orientation.
    struct Ejector {
        double angle { 0.0 };
        double speed { 0.0 }; // of the ricochets, in units per tick
        int periodTicks { 1 };
        std::optional<int> ticksToLive; // of the ricochets
    };
    void setEjector(const Ejector& ejector);
    const std::optional<Ejector>& getEjector() const;
    // Counts down to the next ejection; returns true when it's time for one
    bool ejectionDue();
    // How far it has turned by spinning, in degrees clockwise
    double getTotalRotation() const;
    // A ricochet which an ejector has just ejected, until it's clear of it:
    // meanwhile it can't hit the ejector
    void setLeavingEjector(const GameShape* ejector);
    const GameShape* leavingEjector() const;
    // A ricochet made during play, by an ejector (or as ballast the ship
    // starts with), rather than being part of the level, which GameModel
    // removes once it's finished with
    void setEjected(bool value);
    bool isEjected() const;
    // A ricochet which has just been fired from the ship, until it's clear of
    // it: meanwhile the ship can't hit or capture it, nor the capture field pull it
    void setLeavingShip(bool value);
    bool isLeavingShip() const;
    // A ricochet the capture field has taken hold of (see GameModel::moveRicochet())
    void setCaught(bool value);
    bool isCaught() const;
    // A ricochet implodes when it hits something, or its time is up: it stops
    // colliding at once, and breaks apart, its pieces flying off and fading
    // away over a moment
    void implode();
    bool isImploding() const;
    // Advances the implosion by one tick, hiding the shape at the end of it
    void tickImplosion();
    // A ricochet which starts stationary with a time to live (see
    // LEVEL_FORMAT.md) reappears where it started, stationary again, after
    // imploding because its time was up or it hit the ship. rememberSpawn() records how it
    // starts (its position and lines), so call it once it's set up.
    void setRespawns(bool value);
    bool respawns() const;
    void rememberSpawn();
    // Its time to live ran out (or it hit the ship), so (if it respawns) it's
    // waiting to respawn
    void setRespawnDue(bool value);
    bool respawnDue() const;
    QPointF spawnPosition() const;
    // How far its lines reach from its centre, as it starts
    double spawnRadius() const;
    // Puts it back as it started, and has it materialise: it grows from small,
    // brightening from dark, over a moment, during which it's inactive (it
    // can't hit anything, nor be hit), until it's fully formed
    void respawn();
    bool isMaterialising() const;
    // Advances the materialisation by one tick, activating it at the end of it
    void tickMaterialisation();

private:
    bool m_isActive { true };
    std::string m_name; // for debugging only
    GameShapeType m_gameShapeType { GameShapeType::UNINITIALISED };

    // The following are only used for special objects
    std::optional<double> m_originalX { std::nullopt };
    std::optional<double> m_originalY { std::nullopt };
    float m_rotationDelta { 0.0f };
    float m_xDelta { 0.0f };
    float m_yDelta { 0.0f };
    float m_xMaxDifference { 0.0f };
    float m_yMaxDifference { 0.0f };
    float m_gravity { 0.f };
    float m_pulsateAmount { 0.001f };

    // The path, if any (see setPath())
    void moveAlongPath();
    // The offset from the starting position at a distance along the path
    std::pair<double, double> pathOffsetAt(double distance) const;
    std::vector<std::pair<double, double>> m_pathOffsets;
    double m_pathSpeed { 0.0 };
    bool m_pathLoops { false };
    // The path's points (starting with the start, (0, 0), and if it loops,
    // ending with it too), and the distance along the path of each
    std::vector<std::pair<double, double>> m_pathPoints;
    std::vector<double> m_pathDistances;
    // How far along the path it is, and which way it's going
    double m_pathDistance { 0.0 };
    bool m_pathForwards { true };

    // Moving freely (see setRicochet())
    bool m_ricochets { false };
    QPointF m_velocity;
    std::optional<int> m_ticksToLive;
    bool m_leavingShip { false };
    std::optional<Ejector> m_ejector;
    int m_ticksToEjection { 0 };
    double m_totalRotation { 0.0 };
    const GameShape* m_leavingEjector { nullptr };
    bool m_ejected { false };
    bool m_caught { false };
    // Ticks left of its implosion (0 if it isn't imploding), and how each of
    // its pieces (one for each line) is moving
    int m_implosionTicks { 0 };
    struct Fragment {
        QPointF velocity; // units per tick
        double spin { 0.0 }; // degrees per tick, about its own middle
    };
    std::vector<Fragment> m_fragments;
    // Respawning (see setRespawns())
    bool m_respawns { false };
    bool m_respawnDue { false };
    std::optional<int> m_spawnTicksToLive;
    QPointF m_spawnPosition;
    double m_spawnRadius { 0.0 };
    std::vector<ShapeLine> m_spawnLines;
    bool m_hasMoved { false };
    // Ticks left of its materialisation (0 if it isn't materialising)
    int m_materialiseTicks { 0 };
    void applyMaterialisation();
};

} // namespace amaze
} // namespace marengo
