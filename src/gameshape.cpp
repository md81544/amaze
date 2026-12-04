#include "gameshape.h"

#include "utils.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace marengo {
namespace amaze {

namespace {

// An implosion (see GameShape::implode()) lasts this many ticks, during which
// the shape's pieces fly apart and fade away
constexpr int IMPLOSION_TICKS = 45;
// Each line breaks into this many pieces
constexpr int IMPLOSION_PIECES_PER_LINE = 2;
// The pieces fly outwards at a random speed between these (units per tick),
// carrying on with some of the shape's own velocity, and slow by this factor
// each tick
constexpr double IMPLOSION_MIN_SPEED = 0.3;
constexpr double IMPLOSION_MAX_SPEED = 0.9;
constexpr double IMPLOSION_MOMENTUM_KEPT = 0.3;
constexpr double IMPLOSION_DRAG = 0.95;
// Each piece tumbles at up to this many degrees per tick, either way, and
// shrinks by this factor each tick
constexpr double IMPLOSION_MAX_SPIN = 12.0;
constexpr double IMPLOSION_SHRINK = 0.98;

// A respawning ricochet (see GameShape::respawn()) materialises over this many
// ticks, growing from this fraction of its size, and brightening from this
// fraction of its colour
constexpr int MATERIALISE_TICKS = 90;
constexpr double MATERIALISE_START_SIZE = 0.2;
constexpr double MATERIALISE_START_BRIGHTNESS = 0.15;

} // namespace

GameShape::GameShape() { }

bool GameShape::IsActive() const
{
    return m_isActive;
}

void GameShape::setIsActive(bool value)
{
    m_isActive = value;
}

GameShapeType GameShape::getGameShapeType() const
{
    return m_gameShapeType;
}

void GameShape::setGameShapeType(const GameShapeType& value)
{
    m_gameShapeType = value;
}

std::string GameShape::getName() const
{
    return m_name;
}

void GameShape::setName(const std::string& name)
{
    m_name = name;
}

void GameShape::move()
{
    if (!m_originalX.has_value()) {
        m_originalX = getPosX();
    }
    if (!m_originalY.has_value()) {
        m_originalY = getPosY();
    }

    if (m_ricochets) {
        // GameModel moves it
        if (m_rotationDelta != 0.0f) {
            rotate(m_rotationDelta);
            m_totalRotation += m_rotationDelta;
        }
        return;
    }

    if (hasPath()) {
        moveAlongPath();
        if (m_rotationDelta != 0.0f) {
            rotate(m_rotationDelta);
            m_totalRotation += m_rotationDelta;
        }
        return;
    }

    if (getPosX() > *m_originalX + m_xMaxDifference) {
        m_xDelta = -m_xDelta;
    }
    if (getPosX() < *m_originalX - m_xMaxDifference) {
        m_xDelta = -m_xDelta;
    }
    if (getPosY() > *m_originalY + m_yMaxDifference) {
        m_yDelta = -m_yDelta;
    }
    if (getPosY() < *m_originalY - m_yMaxDifference) {
        m_yDelta = -m_yDelta;
    }
    setPos(getPosX() + m_xDelta, getPosY() + m_yDelta);

    if (m_rotationDelta != 0.0f) {
        rotate(m_rotationDelta);
        m_totalRotation += m_rotationDelta;
    }
}

float GameShape::getRotationDelta() const
{
    return m_rotationDelta;
}

void GameShape::setRotationDelta(float value)
{
    m_rotationDelta = value;
}

float GameShape::getXDelta() const
{
    return m_xDelta;
}

float GameShape::getYDelta() const
{
    return m_yDelta;
}

void GameShape::setXDelta(float value)
{
    m_xDelta = value;
}

void GameShape::setYDelta(float value)
{
    m_yDelta = value;
}

void GameShape::setXMaxDifference(float value)
{
    m_xMaxDifference = value;
}

void GameShape::setYMaxDifference(float value)
{
    m_yMaxDifference = value;
}

float GameShape::getXMaxDifference() const
{
    return m_xMaxDifference;
}

float GameShape::getYMaxDifference() const
{
    return m_yMaxDifference;
}

float GameShape::getGravity() const
{
    return m_gravity;
}

void GameShape::setGravity(float value)
{
    m_gravity = value;
}

void GameShape::setPath(std::vector<std::pair<double, double>> offsets, double speed, bool loop)
{
    m_pathOffsets = std::move(offsets);
    m_pathSpeed = speed;
    m_pathLoops = loop;
    m_pathPoints.clear();
    m_pathDistances.clear();
    m_pathDistance = 0.0;
    m_pathForwards = true;
    if (m_pathOffsets.empty()) {
        return;
    }
    m_pathPoints.emplace_back(0.0, 0.0);
    m_pathPoints.insert(m_pathPoints.end(), m_pathOffsets.begin(), m_pathOffsets.end());
    if (loop) {
        m_pathPoints.emplace_back(0.0, 0.0);
    }
    double distance = 0.0;
    m_pathDistances.push_back(distance);
    for (std::size_t i = 1; i < m_pathPoints.size(); ++i) {
        distance += std::hypot(
            m_pathPoints[i].first - m_pathPoints[i - 1].first,
            m_pathPoints[i].second - m_pathPoints[i - 1].second);
        m_pathDistances.push_back(distance);
    }
}

bool GameShape::hasPath() const
{
    return !m_pathPoints.empty();
}

const std::vector<std::pair<double, double>>& GameShape::getPathOffsets() const
{
    return m_pathOffsets;
}

double GameShape::getPathSpeed() const
{
    return m_pathSpeed;
}

bool GameShape::getPathLoops() const
{
    return m_pathLoops;
}

void GameShape::moveAlongPath()
{
    // The position is worked out afresh from the distance along the path
    // each tick, so it never drifts off the path
    const double length = m_pathDistances.back();
    if (length > 0.0) {
        if (m_pathLoops) {
            m_pathDistance = std::fmod(m_pathDistance + m_pathSpeed, length);
        } else {
            m_pathDistance += m_pathForwards ? m_pathSpeed : -m_pathSpeed;
            // Turn round at the ends, going back by however far it overshot
            if (m_pathDistance >= length) {
                m_pathDistance = std::max(0.0, 2 * length - m_pathDistance);
                m_pathForwards = false;
            } else if (m_pathDistance <= 0.0) {
                m_pathDistance = std::min(length, -m_pathDistance);
                m_pathForwards = true;
            }
        }
    }
    const auto [dx, dy] = pathOffsetAt(m_pathDistance);
    setPos(*m_originalX + dx, *m_originalY + dy);
}

std::pair<double, double> GameShape::pathOffsetAt(double distance) const
{
    for (std::size_t i = 1; i < m_pathPoints.size(); ++i) {
        const double segmentLength = m_pathDistances[i] - m_pathDistances[i - 1];
        if (distance <= m_pathDistances[i] && segmentLength > 0.0) {
            const double t = std::clamp((distance - m_pathDistances[i - 1]) / segmentLength, 0.0, 1.0);
            const auto [x0, y0] = m_pathPoints[i - 1];
            const auto [x1, y1] = m_pathPoints[i];
            return { x0 + (x1 - x0) * t, y0 + (y1 - y0) * t };
        }
    }
    return m_pathPoints.back();
}

void GameShape::setRicochet(QPointF velocity, std::optional<int> ticksToLive)
{
    m_ricochets = true;
    m_velocity = velocity;
    m_ticksToLive = ticksToLive;
    m_spawnTicksToLive = ticksToLive;
    m_hasMoved = false;
}

bool GameShape::ricochets() const
{
    return m_ricochets;
}

QPointF GameShape::getVelocity() const
{
    return m_velocity;
}

void GameShape::setVelocity(QPointF velocity)
{
    m_velocity = velocity;
}

void GameShape::clearTimeToLive()
{
    m_ticksToLive = std::nullopt;
}

bool GameShape::ageOneTick()
{
    if (!m_ticksToLive.has_value()) {
        return false;
    }
    // It doesn't implode while the capture field is reeling it in; if the
    // field lets go of it, it carries on with whatever time it had left
    if (m_caught) {
        return false;
    }
    if (!m_hasMoved) {
        if (m_velocity.isNull()) {
            return false;
        }
        m_hasMoved = true;
    }
    if (*m_ticksToLive > 0) {
        --*m_ticksToLive;
    }
    return *m_ticksToLive == 0;
}

void GameShape::setEjector(const Ejector& ejector)
{
    m_ejector = ejector;
    m_ticksToEjection = ejector.periodTicks;
}

const std::optional<GameShape::Ejector>& GameShape::getEjector() const
{
    return m_ejector;
}

bool GameShape::ejectionDue()
{
    if (!m_ejector.has_value()) {
        return false;
    }
    if (--m_ticksToEjection > 0) {
        return false;
    }
    m_ticksToEjection = m_ejector->periodTicks;
    return true;
}

double GameShape::getTotalRotation() const
{
    return m_totalRotation;
}

void GameShape::setLeavingEjector(const GameShape* ejector)
{
    m_leavingEjector = ejector;
}

const GameShape* GameShape::leavingEjector() const
{
    return m_leavingEjector;
}

void GameShape::setEjected(bool value)
{
    m_ejected = value;
}

bool GameShape::isEjected() const
{
    return m_ejected;
}

void GameShape::setLeavingShip(bool value)
{
    m_leavingShip = value;
}

bool GameShape::isLeavingShip() const
{
    return m_leavingShip;
}

void GameShape::setCaught(bool value)
{
    m_caught = value;
}

bool GameShape::isCaught() const
{
    return m_caught;
}

void GameShape::implode()
{
    if (m_implosionTicks > 0 || !m_isActive) {
        return;
    }
    setIsActive(false);
    m_implosionTicks = IMPLOSION_TICKS;

    // Break each line into pieces, each flying out from the centre (the
    // shape's lines are relative to it), in thinner lines than the whole
    std::vector<ShapeLine> pieces;
    m_fragments.clear();
    for (const ShapeLine& line : m_shapeLines) {
        for (int i = 0; i < IMPLOSION_PIECES_PER_LINE; ++i) {
            const double from = static_cast<double>(i) / IMPLOSION_PIECES_PER_LINE;
            const double to = static_cast<double>(i + 1) / IMPLOSION_PIECES_PER_LINE;
            ShapeLine piece = line;
            piece.x0 = line.x0 + (line.x1 - line.x0) * from;
            piece.y0 = line.y0 + (line.y1 - line.y0) * from;
            piece.x1 = line.x0 + (line.x1 - line.x0) * to;
            piece.y1 = line.y0 + (line.y1 - line.y0) * to;
            piece.lineThickness = std::max(2, line.lineThickness / 2);
            pieces.push_back(piece);

            QPointF outwards((piece.x0 + piece.x1) / 2, (piece.y0 + piece.y1) / 2);
            const double distance = std::hypot(outwards.x(), outwards.y());
            if (distance > 1e-9) {
                outwards /= distance;
            } else {
                const double angle = utils::rnd(2.0 * std::numbers::pi);
                outwards = QPointF(std::cos(angle), std::sin(angle));
            }
            const double speed = IMPLOSION_MIN_SPEED
                + utils::rnd(IMPLOSION_MAX_SPEED - IMPLOSION_MIN_SPEED);
            m_fragments.push_back(
                { outwards * speed + m_velocity * IMPLOSION_MOMENTUM_KEPT,
                  utils::rnd(2.0 * IMPLOSION_MAX_SPIN) - IMPLOSION_MAX_SPIN });
        }
    }
    m_shapeLines = std::move(pieces);
}

bool GameShape::isImploding() const
{
    return m_implosionTicks > 0;
}

void GameShape::tickImplosion()
{
    if (m_implosionTicks == 0) {
        return;
    }
    --m_implosionTicks;
    if (m_implosionTicks == 0) {
        setVisible(false);
        return;
    }
    // Fading out, slowly at first
    const double remaining = static_cast<double>(m_implosionTicks) / IMPLOSION_TICKS;
    const auto alpha = static_cast<uint8_t>(std::lround(255 * std::sqrt(remaining)));
    for (std::size_t i = 0; i < m_shapeLines.size() && i < m_fragments.size(); ++i) {
        ShapeLine& line = m_shapeLines[i];
        Fragment& fragment = m_fragments[i];
        // Turn and shrink it about its middle, and move it on
        const QPointF middle((line.x0 + line.x1) / 2, (line.y0 + line.y1) / 2);
        const double radians = fragment.spin * std::numbers::pi / 180.0;
        const double c = std::cos(radians) * IMPLOSION_SHRINK;
        const double s = std::sin(radians) * IMPLOSION_SHRINK;
        const QPointF half((line.x1 - line.x0) / 2, (line.y1 - line.y0) / 2);
        const QPointF turned(half.x() * c - half.y() * s, half.x() * s + half.y() * c);
        const QPointF newMiddle = middle + fragment.velocity;
        line.x0 = newMiddle.x() - turned.x();
        line.y0 = newMiddle.y() - turned.y();
        line.x1 = newMiddle.x() + turned.x();
        line.y1 = newMiddle.y() + turned.y();
        line.a = alpha;
        fragment.velocity *= IMPLOSION_DRAG;
    }
}

void GameShape::setRespawns(bool value)
{
    m_respawns = value;
}

bool GameShape::respawns() const
{
    return m_respawns;
}

void GameShape::rememberSpawn()
{
    m_spawnPosition = QPointF(getPosX(), getPosY());
    m_spawnLines = m_shapeLines;
    m_spawnRadius = 0.0;
    for (const ShapeLine& line : m_spawnLines) {
        m_spawnRadius = std::max(
            { m_spawnRadius, std::hypot(line.x0, line.y0), std::hypot(line.x1, line.y1) });
    }
}

void GameShape::setRespawnDue(bool value)
{
    m_respawnDue = value;
}

bool GameShape::respawnDue() const
{
    return m_respawnDue;
}

QPointF GameShape::spawnPosition() const
{
    return m_spawnPosition;
}

void GameShape::respawn()
{
    m_respawnDue = false;
    m_implosionTicks = 0;
    m_fragments.clear();
    setPos(m_spawnPosition.x(), m_spawnPosition.y());
    m_velocity = QPointF();
    m_ticksToLive = m_spawnTicksToLive;
    m_hasMoved = false;
    m_caught = false;
    m_leavingShip = false;
    m_leavingEjector = nullptr;
    m_totalRotation = 0.0;
    setIsActive(false);
    setVisible(true);
    m_materialiseTicks = MATERIALISE_TICKS;
    applyMaterialisation();
}

double GameShape::spawnRadius() const
{
    return m_spawnRadius;
}

bool GameShape::isMaterialising() const
{
    return m_materialiseTicks > 0;
}

void GameShape::tickMaterialisation()
{
    if (m_materialiseTicks == 0) {
        return;
    }
    --m_materialiseTicks;
    applyMaterialisation();
    if (m_materialiseTicks == 0) {
        setIsActive(true);
    }
}

void GameShape::applyMaterialisation()
{
    // Easing out, so it swells quickly at first, then settles into shape
    const double t = 1.0 - static_cast<double>(m_materialiseTicks) / MATERIALISE_TICKS;
    const double eased = 1.0 - (1.0 - t) * (1.0 - t);
    const double size = MATERIALISE_START_SIZE + (1.0 - MATERIALISE_START_SIZE) * eased;
    const double brightness
        = MATERIALISE_START_BRIGHTNESS + (1.0 - MATERIALISE_START_BRIGHTNESS) * t;
    m_shapeLines = m_spawnLines;
    for (ShapeLine& line : m_shapeLines) {
        line.x0 *= size;
        line.y0 *= size;
        line.x1 *= size;
        line.y1 *= size;
        line.r = static_cast<uint8_t>(std::lround(line.r * brightness));
        line.g = static_cast<uint8_t>(std::lround(line.g * brightness));
        line.b = static_cast<uint8_t>(std::lround(line.b * brightness));
    }
}

float GameShape::getPulsateAmount() const
{
    return m_pulsateAmount;
}

void GameShape::setPulsateAmount(float amount)
{
    m_pulsateAmount = amount;
}

} // namespace amaze
} // namespace marengo
