#include "gamemodel.h"
#include "appearance.h"
#include "levelfile.h"
#include "log.h"

#include <QLineF>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <numbers>
#include <utility>

namespace marengo {
namespace amaze {

namespace {

// Proportion of the ship's speed towards an obstacle which it bounces back with
constexpr double BOUNCE_RESTITUTION = 0.5;
// How hard the ship is to spin, relative to its mass. Higher means a hit off
// centre (e.g. on a wing) spins it less, and deflects it more.
constexpr double SHIP_MOMENT_OF_INERTIA = 500.0;
// Friction slowing the ship along an obstacle on impact. The speed lost is
// this proportion of the impact's impulse, so a graze barely slows the ship
// but a hard hit does.
constexpr double BOUNCE_FRICTION = 0.2;
// If the ship is still touching an obstacle after a bounce (e.g. it rotated
// into it, or a special object moved into it), it's pushed clear in steps of
// this size, up to a limit
constexpr double PUSH_OUT_STEP = 0.25;
constexpr int MAX_PUSH_OUT_STEPS = 40;

// Special objects which ricochet (see moveRicochet()) move in steps of no more
// than this, so they can't jump over a wall in one tick. If one is touching a
// wall after bouncing (e.g. it spun into it), it's pushed clear in steps of
// PUSH_OUT_STEP, up to a limit.
constexpr double RICOCHET_MAX_STEP = 2.0;
constexpr int RICOCHET_MAX_PUSH_OUT_STEPS = 40;
// A ricochet hitting the ship takes this proportion of the shield, chosen at
// random between the two, for each unit per tick of its speed (up to all of it)
constexpr double RICOCHET_DAMAGE_MIN = 0.8;
constexpr double RICOCHET_DAMAGE_MAX = 1.0;
// The ship's mass divided by a ricochet's, which decides how hard a ricochet
// knocks the ship: 0 would be like hitting a wall at the same speed
constexpr double RICOCHET_INVERSE_MASS = 2.0;
// A ricochet moving slower than this (in units per tick) bounces off
// breakables as if they were walls, rather than breaking them. It's the speed
// ballast is fired at, so the ship's ballast breaks them, but an ejector's
// ricochets only do if they're as fast. (Allowing for rounding, so ballast
// fired at exactly FIRE_SPEED breaks them.)
constexpr double RICOCHET_BREAK_MIN_SPEED = FIRE_SPEED - 1e-6;

// Ricochets ejected by ejectors (see eject()) are rocks with this many
// corners, each this far from the centre, give or take this proportion
constexpr int EJECTED_ROCK_CORNERS = 6;
constexpr double EJECTED_ROCK_RADIUS = 7.0;
constexpr double EJECTED_ROCK_ROUGHNESS = 0.25;
// They start this far clear of the ejector, and can't hit it (see
// ricochetHit()) until their bounding circles are this far apart
constexpr double EJECT_CLEARANCE = 2.0;
constexpr double EJECTED_CLEAR_DISTANCE = 10.0;
// A ricochet doesn't respawn (see GameModel::respawnRicochet()) while the
// ship is within this distance of it
constexpr double RESPAWN_CLEARANCE = 10.0;

// Fired ballast (see fireBallast()) starts this far clear of the ship's nose
constexpr double FIRE_CLEARANCE = 2.0;

// The capture field (see captureVelocity()) slows ricochets in it, relative
// to the ship, keeping this proportion of their speed each tick, so it can
// reel them in rather than slinging them round...
constexpr double CAPTURE_DAMPING = 0.92;
// ...and pulls them towards the ship's nose, in units per
// tick per tick
constexpr double CAPTURE_PULL = 0.1;

// Impacts (see bounceShip()) slower than this don't weaken the shield, e.g.
// when the ship is thrust against a wall
constexpr double SHIELD_DAMAGE_MIN_SPEED = 0.02;
// The slowest impacts which do weaken the shield take this much off it, up
// to all of it for impacts at least this fast
constexpr double SHIELD_DAMAGE_MIN = 0.1;
constexpr double SHIELD_DAMAGE_MAX_SPEED = 0.3;
// Impacts within this many ticks of each other count as one, e.g. the ship
// bouncing a few times as it comes to rest against a wall. Only damage more
// than the earlier impact's is taken.
constexpr int SHIELD_IMPACT_TICKS = 60;
// Impacts with soft walls (only) slower than this, in m/s as shown on the
// velocity readout, don't weaken the shield. Faster ones weaken it as hitting
// any other wall would.
constexpr double SOFT_WALL_DAMAGE_MIN_SPEED_MPS = 3.0;
constexpr double SOFT_WALL_DAMAGE_MIN_SPEED
    = SOFT_WALL_DAMAGE_MIN_SPEED_MPS / (TICKS_PER_SECOND * METRES_PER_UNIT);

// Gravity pulls within this many times its value of an object's centre
constexpr double GRAVITY_RANGE = 25.0;

// Debris showing gravitational fields (see tickGravityField()) appears where
// the pull is at least this (in units per tick per tick: a tenth of the
// keyboard's full thrust), and within the gravity's range
constexpr double DEBRIS_MIN_PULL = 1.0 / 10000.0;
// There's one piece of debris for this much of the field's area (in square
// units), up to a limit
constexpr double DEBRIS_AREA_EACH = 2500.0;
constexpr std::size_t DEBRIS_MAX = 1600;
// When a level loads, its fields are run for this many ticks, so the debris
// is already falling
constexpr int DEBRIS_PREWARM_TICKS = 1200;

// What the ship bounces off. (Ricochets aren't obstacles: they implode when
// they hit the ship, knocking it; see GameModel::ricochetHitsShip().)
// How far a shape's lines reach from its centre (its position)
double shapeRadius(const GameShape& shape)
{
    double radius = 0.0;
    for (const auto& line : shape.getVec()) {
        radius = std::max({ radius, std::hypot(line.x0, line.y0), std::hypot(line.x1, line.y1) });
    }
    return radius;
}

// A small rock, of random shape, for an ejector to eject (or as ballast the
// ship starts with), centred on (0, 0)
std::shared_ptr<GameShape> newSmallRock()
{
    auto rock = std::make_shared<GameShape>();
    rock->setGameShapeType(GameShapeType::SPECIAL);
    rock->setName("ejected");
    const auto& look = appearance::RICOCHET;
    std::vector<QPointF> points;
    for (int i = 0; i < EJECTED_ROCK_CORNERS; ++i) {
        const double angle = 2.0 * std::numbers::pi * (i + utils::rnd(0.5)) / EJECTED_ROCK_CORNERS;
        const double radius
            = EJECTED_ROCK_RADIUS * (1.0 - EJECTED_ROCK_ROUGHNESS + utils::rnd(2.0 * EJECTED_ROCK_ROUGHNESS));
        points.emplace_back(radius * std::cos(angle), radius * std::sin(angle));
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        const QPointF& a = points[i];
        const QPointF& b = points[(i + 1) % points.size()];
        rock->addShapeLine(
            { a.x(), a.y(), b.x(), b.y(), look.r, look.g, look.b, 255, static_cast<int>(look.thickness) });
    }
    return rock;
}

bool isObstacle(const GameShape& shape)
{
    const GameShapeType type = shape.getGameShapeType();
    return type == GameShapeType::OBSTRUCTION || type == GameShapeType::SOFT_WALL
        || type == GameShapeType::BREAKABLE || (type == GameShapeType::SPECIAL && !shape.ricochets());
}

// Whether a shape is a wall to something, which breakables are too if it
// isn't going to break them
bool isWall(const GameShape& shape, bool breakablesAreWalls)
{
    const GameShapeType type = shape.getGameShapeType();
    return type == GameShapeType::OBSTRUCTION || type == GameShapeType::SOFT_WALL
        || (breakablesAreWalls && type == GameShapeType::BREAKABLE);
}

// Whether a ricochet breaks breakables: if it's going fast enough, or the
// capture field has hold of it, whatever its speed
bool breaksBreakables(const GameShape& rock)
{
    const QPointF velocity = rock.getVelocity();
    return rock.isCaught() || std::hypot(velocity.x(), velocity.y()) >= RICOCHET_BREAK_MIN_SPEED;
}

// The pull (as a change in the ship's velocity per tick) of a shape's gravity
// on a ship at (shipX, shipY), or zero if the shape has no gravity or the
// ship is out of its range
QPointF gravityPull(const GameShape& shape, double shipX, double shipY)
{
    if (shape.getGameShapeType() != GameShapeType::SPECIAL || shape.getGravity() == 0.f
        || !shape.IsActive()) {
        return {};
    }
    double xDiff = shape.getPosX() - shipX;
    double yDiff = shape.getPosY() - shipY;
    double distanceSquared = xDiff * xDiff + yDiff * yDiff;
    if (distanceSquared == 0.0) {
        distanceSquared = 1.0;
    }
    double distance = std::sqrt(distanceSquared);
    if (distance >= shape.getGravity() * GRAVITY_RANGE) {
        return {};
    }
    double forceMagnitude = shape.getGravity() / distanceSquared;
    return { (xDiff / distance) * forceMagnitude, (yDiff / distance) * forceMagnitude };
}

// Moves a field's debris one tick further in, under the same pull as the
// ship, replacing any which reach the object's outline with new debris at
// random places in the field
void tickGravityField(GravityField& field)
{
    const GameShape& shape = *field.shape;
    double gravity = shape.getGravity();
    const auto& lines = shape.getVec();

    // The field is the ring between the object's outline (taken as a circle
    // through its farthest point) and where its pull becomes negligible
    double inner = 0.0;
    double innermost = std::numeric_limits<double>::max(); // nearest point of the outline
    for (const auto& sl : lines) {
        for (double d : { std::hypot(sl.x0, sl.y0), std::hypot(sl.x1, sl.y1) }) {
            inner = std::max(inner, d);
            innermost = std::min(innermost, d);
        }
    }
    double outer = std::min(std::sqrt(gravity / DEBRIS_MIN_PULL), gravity * GRAVITY_RANGE);
    std::size_t count = 0;
    if (outer > inner) {
        double area = std::numbers::pi * (outer * outer - inner * inner);
        count = std::min(static_cast<std::size_t>(area / DEBRIS_AREA_EACH), DEBRIS_MAX);
    }

    auto& debris = field.debris;
    for (std::size_t i = 0; i < debris.size();) {
        auto& d = debris[i];
        double distanceSquared = QPointF::dotProduct(d.pos, d.pos);
        double distance = std::sqrt(distanceSquared);
        bool reached = distance <= innermost;
        if (!reached) {
            d.velocity -= d.pos / distance * (gravity / distanceSquared);
            QLineF path(d.pos, d.pos + d.velocity);
            for (const auto& sl : lines) {
                if (path.intersects(QLineF(sl.x0, sl.y0, sl.x1, sl.y1), nullptr)
                    == QLineF::BoundedIntersection) {
                    reached = true;
                    break;
                }
            }
            d.pos += d.velocity;
            ++d.age;
        }
        if (reached || i >= count) {
            // (Order doesn't matter)
            d = debris.back();
            debris.pop_back();
        } else {
            ++i;
        }
    }

    // New debris is spread evenly over the field's area, starting at rest
    while (debris.size() < count) {
        double distance = std::sqrt(inner * inner + utils::rnd(outer * outer - inner * inner));
        double angle = utils::rnd(2.0 * std::numbers::pi);
        debris.push_back({ QPointF(distance * std::cos(angle), distance * std::sin(angle)), {}, 0 });
    }
}

// A new ship, with its own shapes, which the caller adds to the shapes drawn
std::unique_ptr<ShipModel> newShipModel()
{
    return std::make_unique<ShipModel>(
        std::make_shared<GameShape>(),
        std::make_shared<GameShape>(),
        std::make_shared<GameShape>());
}

} // namespace

GameModel::GameModel(const std::string& dataPath)
    : m_dataPath(dataPath)
{
    m_shipModel = newShipModel();
}

void GameModel::initialise(const std::string& levelFileName)
{
    // Resets the model to a state ready for a new Level
    m_shield = 1.0;
    m_recentShieldDamage = 0.0;
    m_levelDescription.clear();
    m_levelIntroduction.clear();
    m_allDynamicGameShapes.clear();
    m_ricochetHits.clear();
    m_arenaSounds.clear();
    m_captureOn = false;
    m_captureFailure = CaptureFailure::None;
    m_captureTicks = 0;
    m_captureCharge = 1.0;
    m_ballast.clear();
    m_gravityFields.clear();

    m_shipModel = newShipModel();

    buildBreakableExplosionShape();
    m_allDynamicGameShapes.push_back(m_breakableExplosionShape);

    // Grid lines on the background
    std::shared_ptr<GameShape> bkg(new GameShape);
    for (double n = 0; n <= 2000; n += 50) {
        ShapeLine sl1 { n, 0, n, 2000, 0, 32, 0, 255, 4 };
        bkg->addShapeLine(sl1);
        ShapeLine sl2 { 0, n, 2000, n, 0, 32, 0, 255, 4 };
        bkg->addShapeLine(sl2);
    }
    bkg->setPos(0, 0);
    bkg->setName("Background");
    bkg->setGameShapeType(GameShapeType::NEUTRAL);
    m_allDynamicGameShapes.push_back(std::move(bkg));

    m_allDynamicGameShapes.push_back(m_shipModel->shipGameShape());
    m_allDynamicGameShapes.push_back(m_shipModel->flamesGameShape());
    m_allDynamicGameShapes.push_back(m_shipModel->explosionGameShape());

    // Add all special objects

    m_levelFileName = levelFileName;

    m_shipModel->initialise();
}

void GameModel::buildBreakableExplosionShape()
{
    using namespace utils;
    if (!m_breakableExplosionShape) {
        m_breakableExplosionShape = std::make_shared<GameShape>();
    }
    m_breakableExplosionShape->clear();
    for (int n = 0; n < 11; ++n) {
        if (utils::rnd(5) == 1) {
            continue;
        }
        double x1 = static_cast<double>(sine(n * 30.0) * 20 + (utils::rnd(10)));
        double y1 = static_cast<double>(cosine(n * 30.0) * 20 + (utils::rnd(10)));
        double x2 = static_cast<double>(sine((n + 1) * 30.0) * 20 + (utils::rnd(10)));
        double y2 = static_cast<double>(cosine((n + 1) * 30.0) * 20 + (utils::rnd(10)));
        m_breakableExplosionShape->addShapeLine(ShapeLine { x1, y1, x2, y2, 255, 150, 50, 255, 6 });
    }
    m_breakableExplosionShape->setName("BreakableExplosion");
    m_breakableExplosionShape->setVisible(false);
    m_breakableExplosionShape->resize(0.1);
}

std::string GameModel::levelFileName() const
{
    return m_levelFileName;
}

void GameModel::setLevelFileName(const std::string& filename)
{
    m_levelFileName = filename;
}

void GameModel::levelLoad(const std::string& filename)
{
    mgo::Log::debug(std::format("Loading from '{}'", filename));
    LevelData level = readLevelFile(filename);
    initialise(filename);
    m_shipModel->setShipX(level.shipX);
    m_shipModel->setShipY(level.shipY);
    m_shipModel->setRotation(level.shipRotation);
    m_levelDescription = level.description;
    m_levelIntroduction = level.introduction;
    // Shapes are drawn in order. Neutral ones (decorations) go just above the
    // background; the rest go above those. The ship, its flames and its
    // explosion stay top-most.
    const auto background = std::ranges::find_if(
        m_allDynamicGameShapes, [](const auto& s) { return s->getName() == "Background"; });
    auto aboveBackground = background == m_allDynamicGameShapes.end()
        ? 0
        : background - m_allDynamicGameShapes.begin() + 1;
    auto belowShip = std::ranges::find(m_allDynamicGameShapes, m_shipModel->shipGameShape())
        - m_allDynamicGameShapes.begin();
    for (auto& shape : level.shapes) {
        if (shape->getGameShapeType() == GameShapeType::NEUTRAL) {
            m_allDynamicGameShapes.insert(
                m_allDynamicGameShapes.begin() + aboveBackground++, std::move(shape));
            ++belowShip;
        } else {
            m_allDynamicGameShapes.insert(
                m_allDynamicGameShapes.begin() + belowShip++, std::move(shape));
        }
    }
    createGravityFields();
}

void GameModel::createGravityFields()
{
    for (const auto& shape : m_allDynamicGameShapes) {
        if (shape->getGameShapeType() == GameShapeType::SPECIAL && shape->getGravity() > 0.f) {
            GravityField field { shape, {} };
            for (int i = 0; i < DEBRIS_PREWARM_TICKS; ++i) {
                tickGravityField(field);
            }
            m_gravityFields.push_back(std::move(field));
        }
    }
}

const std::vector<GravityField>& GameModel::gravityFields() const
{
    return m_gravityFields;
}

const std::string GameModel::getDataPath()
{
    return m_dataPath;
}

std::string GameModel::levelDescription() const
{
    return m_levelDescription;
}

void GameModel::setLevelDescription(const std::string& value)
{
    m_levelDescription = value;
}

const std::string& GameModel::levelIntroduction() const
{
    return m_levelIntroduction;
}

ShipModel& GameModel::shipModel()
{
    return *m_shipModel;
}

const ShipModel& GameModel::shipModel() const
{
    return *m_shipModel;
}

std::tuple<GameShapeType, std::shared_ptr<GameShape>> GameModel::collisionDetect() const
{
    for (const auto& obj : m_allDynamicGameShapes) {
        if (obj == m_shipModel->shipGameShape() || obj == m_shipModel->flamesGameShape()) {
            // can't collide with itself :)
            continue;
        }
        if (obj->getGameShapeType() == GameShapeType::NEUTRAL
            || obj->getGameShapeType() == GameShapeType::UNINITIALISED) {
            // NEUTRAL objects don't cause collisions, nor do the explosions
            // (which are UNINITIALISED). Explosion shapes stay where they
            // were last used, even when invisible.
            continue;
        }
        if (obj->IsActive() == false || obj->ricochets()) {
            // (Ricochets find their own collisions: see moveRicochet())
            continue;
        }
        if (obj->getGameShapeType() == GameShapeType::FUEL && m_shield >= 1.0) {
            // Fuel is only collected when the shield needs recharging, and
            // otherwise is passed over (so it doesn't hide anything else the
            // ship is touching)
            continue;
        }
        // (The ship's exhaust doesn't collide with anything: only ricochets
        // break breakables)
        if (m_shipModel->shipGameShape()->intersectCheck(obj)) {
            return { GameShapeType::SHIP, obj };
        }
    }
    return { GameShapeType::NEUTRAL, nullptr };
}

std::optional<Shape::Contact> GameModel::shipContact() const
{
    QPointF pointSum;
    QPointF normalSum;
    int touching = 0;
    for (const auto& obj : m_allDynamicGameShapes) {
        if (!obj->IsActive() || !isObstacle(*obj)) {
            continue;
        }
        if (auto contact = m_shipModel->shipGameShape()->contact(obj)) {
            pointSum += contact->point;
            normalSum += contact->normal;
            ++touching;
        }
    }
    double length = std::hypot(normalSum.x(), normalSum.y());
    if (touching == 0 || length < 1e-9) {
        return std::nullopt;
    }
    return Shape::Contact { pointSum / touching, normalSum / length };
}

bool GameModel::shipTouchesHardObstacle() const
{
    for (const auto& obj : m_allDynamicGameShapes) {
        if (obj->IsActive() && isObstacle(*obj) && obj->getGameShapeType() != GameShapeType::SOFT_WALL
            && m_shipModel->shipGameShape()->intersectCheck(obj)) {
            return true;
        }
    }
    return false;
}

bool GameModel::shipTouchesObstacle() const
{
    for (const auto& obj : m_allDynamicGameShapes) {
        if (obj->IsActive() && isObstacle(*obj)
            && m_shipModel->shipGameShape()->intersectCheck(obj)) {
            return true;
        }
    }
    return false;
}

bool GameModel::pushShipClear()
{
    auto& ship = *m_shipModel;
    for (int n = 0; n < MAX_PUSH_OUT_STEPS; ++n) {
        auto contact = shipContact();
        if (!contact) {
            break;
        }
        ship.setShipX(ship.x() + contact->normal.x() * PUSH_OUT_STEP);
        ship.setShipY(ship.y() + contact->normal.y() * PUSH_OUT_STEP);
    }
    return !shipTouchesObstacle();
}

std::optional<Shape::Contact> GameModel::wallContact(
    const GameShape& shape, bool breakablesAreWalls) const
{
    QPointF pointSum;
    QPointF normalSum;
    int touching = 0;
    for (const auto& obj : m_allDynamicGameShapes) {
        if (!obj->IsActive() || !isWall(*obj, breakablesAreWalls)) {
            continue;
        }
        if (auto contact = shape.contact(obj)) {
            pointSum += contact->point;
            normalSum += contact->normal;
            ++touching;
        }
    }
    double length = std::hypot(normalSum.x(), normalSum.y());
    if (touching == 0 || length < 1e-9) {
        return std::nullopt;
    }
    return Shape::Contact { pointSum / touching, normalSum / length };
}

bool GameModel::touchesWall(const GameShape& shape, bool breakablesAreWalls) const
{
    for (const auto& obj : m_allDynamicGameShapes) {
        if (obj->IsActive() && isWall(*obj, breakablesAreWalls)
            && shape.intersectCheck(obj)) {
            return true;
        }
    }
    return false;
}

bool GameModel::wallBetween(QPointF a, QPointF b) const
{
    for (const auto& obj : m_allDynamicGameShapes) {
        if (obj->IsActive() && isWall(*obj, true) && obj->touchesSegment(a, b)) {
            return true;
        }
    }
    return false;
}

void GameModel::moveRicochet(const std::shared_ptr<GameShape>& rock)
{
    GameShape& shape = *rock;
    QPointF velocity = shape.getVelocity();
    for (const auto& other : m_allDynamicGameShapes) {
        if (other != rock) {
            velocity += gravityPull(*other, shape.getPosX(), shape.getPosY());
        }
    }
    if (!shape.isLeavingShip()) {
        // The capture field reels in ricochets while they're in it. Once it
        // has hold of one, it's taken on board if it reaches the ship (see
        // ricochetHit()), even if the field is switched off (or runs out of
        // charge) meanwhile, or it leaves the field's angle. It's let go if
        // it gets out of the field's reach, bounces off a wall (so isn't
        // heading in any more), or the ballast fills up (so it can't be taken
        // on board).
        const QPointF position(shape.getPosX(), shape.getPosY());
        const QPointF offset = position - QPointF(m_shipModel->x(), m_shipModel->y());
        if (inCaptureField(position)) {
            shape.setCaught(true);
            velocity = captureVelocity(position, velocity);
        } else if (std::hypot(offset.x(), offset.y()) > CAPTURE_FAR || ballastFull()) {
            shape.setCaught(false);
        }
    }
    shape.setVelocity(velocity);

    const double speed = std::hypot(velocity.x(), velocity.y());
    // Too slow to break breakables, it bounces off them instead (see
    // ricochetHit()). (Bouncing doesn't change its speed.)
    const bool breakablesAreWalls = !breaksBreakables(shape);
    const int steps = std::max(1, static_cast<int>(std::ceil(speed / RICOCHET_MAX_STEP)));
    for (int step = 0; step < steps; ++step) {
        const QPointF from(shape.getPosX(), shape.getPosY());
        const QPointF to = from + velocity / steps;
        shape.setPos(to.x(), to.y());
        if (ricochetHit(rock)) {
            return;
        }
        if (!touchesWall(shape, breakablesAreWalls)) {
            continue;
        }
        // Bounce off the wall: unlike the ship, it keeps all its speed. The
        // capture field lets go of it, as it's no longer heading in (though
        // it gets hold of it again if it's still in the field).
        shape.setCaught(false);
        if (auto contact = wallContact(shape, breakablesAreWalls)) {
            const double towards = QPointF::dotProduct(velocity, contact->normal);
            if (towards < 0.0) {
                velocity -= contact->normal * (2.0 * towards);
            }
        } else {
            // Touching walls on opposite sides (e.g. in a narrow gap)
            velocity = -velocity;
        }
        shape.setPos(from.x(), from.y());
        // It may still be touching, e.g. having spun into the wall
        for (int n = 0; n < RICOCHET_MAX_PUSH_OUT_STEPS; ++n) {
            auto contact = wallContact(shape, breakablesAreWalls);
            if (!contact) {
                break;
            }
            shape.setPos(
                shape.getPosX() + contact->normal.x() * PUSH_OUT_STEP,
                shape.getPosY() + contact->normal.y() * PUSH_OUT_STEP);
        }
    }
    shape.setVelocity(velocity);
}

bool GameModel::ricochetHit(const std::shared_ptr<GameShape>& rock)
{
    // (A slow one bounces off breakables instead: see moveRicochet())
    const bool breaks = breaksBreakables(*rock);
    for (const auto& obj : m_allDynamicGameShapes) {
        if (breaks && obj->IsActive() && obj->getGameShapeType() == GameShapeType::BREAKABLE
            && rock->intersectCheck(obj)) {
            obj->setIsActive(false);
            implodeRicochet(*rock);
            m_ricochetHits.push_back(
                { RicochetHit::Target::Breakable,
                  { rock->getPosX(), rock->getPosY() },
                  0.0,
                  rock.get(),
                  obj.get() });
            return true;
        }
    }
    if (const GameShape* ejector = rock->leavingEjector()) {
        // Clear of the ejector which ejected it once they're well apart
        const double distance
            = std::hypot(rock->getPosX() - ejector->getPosX(), rock->getPosY() - ejector->getPosY());
        if (distance > shapeRadius(*ejector) + shapeRadius(*rock) + EJECTED_CLEAR_DISTANCE) {
            rock->setLeavingEjector(nullptr);
        }
    }
    for (const auto& obj : m_allDynamicGameShapes) {
        if (obj->IsActive() && obj != rock && obj->getEjector().has_value()
            && obj.get() != rock->leavingEjector() && rock->intersectCheck(obj)) {
            obj->implode();
            implodeRicochet(*rock);
            m_ricochetHits.push_back(
                { RicochetHit::Target::Ejector,
                  { obj->getPosX(), obj->getPosY() },
                  0.0,
                  rock.get(),
                  obj.get() });
            return true;
        }
    }
    const auto& ship = m_shipModel->shipGameShape();
    if (rock->isLeavingShip()) {
        // Clear of the ship once it's out of the capture field's reach (and
        // not touching it, e.g. if the ship is chasing it)
        const double distance = std::hypot(
            rock->getPosX() - m_shipModel->x(), rock->getPosY() - m_shipModel->y());
        if (distance > CAPTURE_FAR && !rock->intersectCheck(ship)) {
            rock->setLeavingShip(false);
        }
        return false;
    }
    const QPointF position(rock->getPosX(), rock->getPosY());
    // The ship can be poking through a thin wall at this point (e.g. having
    // rotated into it), as it's only pushed clear after the ricochets have
    // moved (see bounceShip()). A ricochet on the far side of the wall
    // mustn't then be captured, or hit the ship, through it.
    if (ship->isVisible() && rock->intersectCheck(ship)
        && !wallBetween(QPointF(m_shipModel->x(), m_shipModel->y()), position)) {
        if (!ballastFull()
            && (rock->isCaught() || (captureActive() && inCaptureAngle(position)))) {
            // Taken on board, as ballast, which lasts until it's fired and
            // hits something
            rock->setIsActive(false);
            rock->setVisible(false);
            rock->clearTimeToLive();
            // It may have been captured before getting clear of the ejector
            // which ejected it, which it mustn't then be able to pass through
            // when it's fired
            rock->setLeavingEjector(nullptr);
            m_ballast.push_back(rock);
            m_ricochetHits.push_back(
                { RicochetHit::Target::Captured, position, 0.0, rock.get() });
            if (ballastFull()) {
                m_captureOn = false;
            }
        } else {
            ricochetHitsShip(rock);
        }
        return true;
    }
    return false;
}

bool GameModel::inCaptureAngle(QPointF point) const
{
    const auto& ship = *m_shipModel;
    const QPointF offset = point - QPointF(ship.x(), ship.y());
    const double distance = std::hypot(offset.x(), offset.y());
    if (distance < 1e-9) {
        return false;
    }
    // The ship's direction: its rotation is anticlockwise from up, and y is down
    const QPointF forward(-utils::sine(ship.rotation()), -utils::cosine(ship.rotation()));
    const double cosine = QPointF::dotProduct(offset, forward) / distance;
    return cosine >= std::cos(CAPTURE_HALF_ANGLE * std::numbers::pi / 180.0);
}

bool GameModel::inCaptureField(QPointF point) const
{
    const QPointF offset = point - QPointF(m_shipModel->x(), m_shipModel->y());
    return captureActive() && inCaptureAngle(point)
        && std::hypot(offset.x(), offset.y()) <= CAPTURE_FAR;
}

QPointF GameModel::captureVelocity(QPointF point, QPointF velocity) const
{
    const auto& ship = *m_shipModel;
    const QPointF centre(ship.x(), ship.y());
    // Slowed relative to the ship (which moves by -(dX, dY) each tick), so
    // it's carried along with it
    const QPointF shipVelocity(-ship.dX(), -ship.dY());
    velocity = shipVelocity + (velocity - shipVelocity) * CAPTURE_DAMPING;
    // Pulled towards the nose, so it arrives within the field's angle
    const QPointF forward(-utils::sine(ship.rotation()), -utils::cosine(ship.rotation()));
    const QPointF towards = centre + forward * CAPTURE_NEAR - point;
    const double distance = std::hypot(towards.x(), towards.y());
    if (distance > 1e-9) {
        velocity += towards / distance * CAPTURE_PULL;
    }
    return velocity;
}

void GameModel::setCaptureHeld(bool held)
{
    m_captureOn = held && m_captureCharge > 0.0 && !ballastFull();
    if (held && ballastFull() && m_gameState == GameState::Running) {
        m_captureFailure = CaptureFailure::BallastFull;
    }
}

void GameModel::tickCapture()
{
    if (m_captureOn) {
        ++m_captureTicks;
        m_captureCharge -= 1.0 / (CAPTURE_SECONDS * TICKS_PER_SECOND);
        // (Allowing for rounding, so it lasts exactly CAPTURE_SECONDS from full)
        if (m_captureCharge < 1e-9) {
            m_captureCharge = 0.0;
            m_captureOn = false;
            m_captureFailure = CaptureFailure::OutOfCharge;
        }
    } else if (m_captureCharge < 1.0) {
        m_captureCharge += 1.0 / (CAPTURE_RECHARGE_SECONDS * TICKS_PER_SECOND);
        if (m_captureCharge > 1.0 - 1e-9) {
            m_captureCharge = 1.0;
        }
    }
}

bool GameModel::captureActive() const
{
    return m_captureOn;
}

GameModel::CaptureFailure GameModel::takeCaptureFailure()
{
    return std::exchange(m_captureFailure, CaptureFailure::None);
}

double GameModel::captureCharge() const
{
    return m_captureCharge;
}

int GameModel::captureTicks() const
{
    return m_captureTicks;
}

void GameModel::eject(const std::shared_ptr<GameShape>& ejector)
{
    const auto& settings = *ejector->getEjector();
    auto rock = newSmallRock();
    // Its direction turns with the ejector, which turns clockwise
    const double angle = (settings.angle - ejector->getTotalRotation()) * std::numbers::pi / 180.0;
    const QPointF direction(-std::sin(angle), -std::cos(angle));
    const QPointF position = QPointF(ejector->getPosX(), ejector->getPosY())
        + direction * (shapeRadius(*ejector) + shapeRadius(*rock) + EJECT_CLEARANCE);
    rock->setPos(position.x(), position.y());
    if (touchesWall(*rock)) {
        return;
    }
    rock->setRicochet(direction * settings.speed, settings.ticksToLive);
    rock->setLeavingEjector(ejector.get());
    rock->setEjected(true);
    m_arenaSounds.push_back({ ArenaSound::Kind::Ejection, position });
    addShapeBelowShip(std::move(rock));
}

void GameModel::addShapeBelowShip(std::shared_ptr<GameShape> shape)
{
    auto ship = std::ranges::find(m_allDynamicGameShapes, m_shipModel->shipGameShape());
    m_allDynamicGameShapes.insert(ship, std::move(shape));
}

void GameModel::removeFinishedEjectedRicochets()
{
    std::erase_if(m_allDynamicGameShapes, [&](const std::shared_ptr<GameShape>& shape) {
        return shape->isEjected() && !shape->IsActive() && !shape->isImploding()
            && std::ranges::find(m_ballast, shape) == m_ballast.end();
    });
}

int GameModel::capturedRicochets() const
{
    return static_cast<int>(m_ballast.size());
}

bool GameModel::ballastFull() const
{
    return capturedRicochets() >= MAX_BALLAST;
}

void GameModel::setBallast(int count)
{
    for (const auto& rock : m_ballast) {
        std::erase(m_allDynamicGameShapes, rock);
    }
    m_ballast.clear();
    for (int i = 0; i < std::clamp(count, 0, MAX_BALLAST); ++i) {
        auto rock = newSmallRock();
        rock->setRicochet({ 0, 0 }, std::nullopt);
        rock->setIsActive(false);
        rock->setVisible(false);
        // (So it's removed once it's fired and finished with)
        rock->setEjected(true);
        m_ballast.push_back(rock);
        addShapeBelowShip(std::move(rock));
    }
}

bool GameModel::fireBallast()
{
    const auto& ship = *m_shipModel;
    if (m_gameState != GameState::Running || m_ballast.empty()
        || !ship.shipGameShape()->isVisible()) {
        return false;
    }
    const std::shared_ptr<GameShape> rock = m_ballast.back();
    // Just clear of the ship's nose
    const double radius = shapeRadius(*rock);
    const QPointF forward(-utils::sine(ship.rotation()), -utils::cosine(ship.rotation()));
    const QPointF centre(ship.x(), ship.y());
    const QPointF position = centre + forward * (CAPTURE_NEAR + radius + FIRE_CLEARANCE);
    const QPointF previous(rock->getPosX(), rock->getPosY());

    // Walk it out there from the ship's centre, rather than putting it straight
    // there, so it can't skip over (or land inside) anything in between:
    // collisions are only found where outlines cross (see
    // Shape::intersectCheck())
    rock->setVelocity(forward * FIRE_SPEED);
    rock->setLeavingShip(true);
    rock->setCaught(false);
    rock->setIsActive(true);
    rock->setVisible(true);
    m_ballast.pop_back();
    const QPointF offset = position - centre;
    const int steps = std::max(
        1, static_cast<int>(std::ceil(std::hypot(offset.x(), offset.y()) / RICOCHET_MAX_STEP)));
    for (int step = 1; step <= steps; ++step) {
        const QPointF at = centre + offset * (static_cast<double>(step) / steps);
        rock->setPos(at.x(), at.y());
        if (touchesWall(*rock)) {
            // No room to fire: keep it on board
            rock->setPos(previous.x(), previous.y());
            rock->setIsActive(false);
            rock->setVisible(false);
            m_ballast.push_back(rock);
            return false;
        }
        if (ricochetHit(rock)) {
            // Hit something (e.g. a breakable or ejector) right by the ship
            return true;
        }
    }
    return true;
}

void GameModel::ricochetHitsShip(const std::shared_ptr<GameShape>& rock)
{
    auto& ship = *m_shipModel;
    const QPointF velocity = rock->getVelocity();
    const QPointF shipCentre(ship.x(), ship.y());
    const QPointF rockCentre(rock->getPosX(), rock->getPosY());

    // Knock the ship as if it had hit a (moving) wall
    auto contact = ship.shipGameShape()->contact(rock);
    if (!contact) {
        // The directions of the lines it touches cancel out, so push the ship
        // directly away from it
        QPointF away = shipCentre - rockCentre;
        double length = std::hypot(away.x(), away.y());
        if (length < 1e-9) {
            away = velocity;
            length = std::hypot(away.x(), away.y());
        }
        if (length > 1e-9) {
            contact = Shape::Contact { shipCentre, away / length };
        }
    }
    if (contact) {
        knockShip(*contact, velocity, RICOCHET_INVERSE_MASS);
    }

    const double speed = std::hypot(velocity.x(), velocity.y());
    const double damage = std::min(
        speed * (RICOCHET_DAMAGE_MIN + utils::rnd(RICOCHET_DAMAGE_MAX - RICOCHET_DAMAGE_MIN)),
        1.0);
    m_shield = std::max(m_shield - damage, 0.0);
    m_shipModel->setShieldLevel(m_shield);

    implodeRicochet(*rock);
    // As when its time to live is up, one which started stationary respawns
    rock->setRespawnDue(rock->respawns());
    m_ricochetHits.push_back({ RicochetHit::Target::Ship, rockCentre, damage, rock.get() });
}

void GameModel::implodeRicochet(GameShape& rock)
{
    if (rock.isImploding() || !rock.IsActive()) {
        return;
    }
    rock.implode();
    m_arenaSounds.push_back({ ArenaSound::Kind::Implosion, { rock.getPosX(), rock.getPosY() } });
}

void GameModel::respawnRicochet(GameShape& rock)
{
    const QPointF position = rock.spawnPosition();
    const auto& ship = *m_shipModel;
    const double distance = std::hypot(position.x() - ship.x(), position.y() - ship.y());
    if (ship.shipGameShape()->isVisible()
        && distance < shapeRadius(*ship.shipGameShape()) + rock.spawnRadius() + RESPAWN_CLEARANCE) {
        return; // try again next tick
    }
    rock.respawn();
    m_arenaSounds.push_back({ ArenaSound::Kind::Ejection, position });
}

std::vector<RicochetHit> GameModel::takeRicochetHits()
{
    return std::exchange(m_ricochetHits, {});
}

std::vector<ArenaSound> GameModel::takeArenaSounds()
{
    return std::exchange(m_arenaSounds, {});
}

double GameModel::knockShip(
    const Shape::Contact& contact, QPointF obstacleVelocity, double obstacleInverseMass)
{
    auto& ship = *m_shipModel;
    const QPointF& n = contact.normal;
    // Where the ship was hit, relative to its centre
    QPointF r = contact.point - QPointF(ship.x(), ship.y());
    // Spin in radians per tick, in the same sense as Shape::rotate() (the
    // ship's shape is rotated the opposite way to its rotation)
    double spin = -ship.spin() * std::numbers::pi / 180.0;
    // Note the ship moves by -(dX, dY) each tick
    QPointF motion(-ship.dX(), -ship.dY());
    // How fast the part of the ship which was hit is moving towards the
    // obstacle, including from spin
    QPointF pointMotion = motion + QPointF(-r.y(), r.x()) * spin - obstacleVelocity;
    double impactSpeed = -QPointF::dotProduct(pointMotion, n);
    if (impactSpeed <= 0.0) {
        return 0.0;
    }
    // The impulse from the obstacle bounces the hit part of the ship back off
    // it. A hit away from the centre (e.g. on a wing) puts some of that into
    // spinning the ship, and less into deflecting it. A lighter obstacle
    // (one which isn't fixed, like a wall) gives less of a bounce.
    double leverage = r.x() * n.y() - r.y() * n.x();
    double impulse = (1.0 + BOUNCE_RESTITUTION) * impactSpeed
        / (1.0 + obstacleInverseMass + leverage * leverage / SHIP_MOMENT_OF_INERTIA);
    motion += n * impulse;
    spin += leverage * impulse / SHIP_MOMENT_OF_INERTIA;

    // Friction slows the motion along the obstacle (relative to it)
    QPointF relative = motion - obstacleVelocity;
    QPointF towards = n * QPointF::dotProduct(relative, n);
    QPointF along = relative - towards;
    double alongSpeed = std::hypot(along.x(), along.y());
    if (alongSpeed > 0.0) {
        along *= std::max(alongSpeed - BOUNCE_FRICTION * impulse, 0.0) / alongSpeed;
    }
    motion = obstacleVelocity + along + towards;
    ship.setDx(-motion.x());
    ship.setDy(-motion.y());
    ship.setSpin(-spin * 180.0 / std::numbers::pi);
    return impactSpeed;
}

Impact GameModel::bounceShip()
{
    auto& ship = *m_shipModel;
    auto contact = shipContact();
    QPointF move = ship.lastMove();
    std::optional<QPointF> normal;
    double impactSpeed = 0.0;
    // Whether everything the ship hit is soft
    bool soft = !shipTouchesHardObstacle();

    if (contact) {
        normal = contact->normal;
        impactSpeed = knockShip(*contact, {}, 0.0);
    }

    // Go back to where the ship was before this tick's move. Unless it rotated
    // into something (or a special object moved into it) it's then clear.
    ship.revertPosition();
    bool pushed = shipTouchesObstacle();
    if (pushed && shipTouchesHardObstacle()) {
        soft = false;
    }

    // Rotating is never blocked by an obstacle, as that can leave the ship
    // unable to turn away from it; the ship is pushed clear instead. Only if
    // that isn't possible (e.g. somewhere too narrow to turn) is the rotation
    // undone.
    if (!pushShipClear()) {
        ship.revertPosition();
        ship.revertRotation();
        pushShipClear();
    }

    // Still make this tick's move, apart from any part of it into the
    // obstacle, so the ship keeps going when grazing it rather than pausing
    if (normal) {
        QPointF slide = move - *normal * std::min(QPointF::dotProduct(move, *normal), 0.0);
        double clearX = ship.x();
        double clearY = ship.y();
        ship.setShipX(clearX + slide.x());
        ship.setShipY(clearY + slide.y());
        if (!pushShipClear()) {
            ship.setShipX(clearX);
            ship.setShipY(clearY);
        }
    }

    return Impact { std::max(impactSpeed, 0.0), pushed, soft };
}

double GameModel::gravitationalPull() const
{
    double strongest = 0.0;
    for (const auto& shape : m_allDynamicGameShapes) {
        QPointF pull = gravityPull(*shape, m_shipModel->x(), m_shipModel->y());
        strongest = std::max(strongest, std::hypot(pull.x(), pull.y()));
    }
    return strongest;
}

double GameModel::shield() const
{
    return m_shield;
}

namespace {

// The speed an impact counts as for the shield
double shieldImpactSpeed(const Impact& impact)
{
    // Being pushed clear counts as at least a graze
    return impact.pushed ? std::max(impact.speed, SHIELD_DAMAGE_MIN_SPEED) : impact.speed;
}

} // namespace

bool GameModel::cushioned(const Impact& impact)
{
    return impact.soft && shieldImpactSpeed(impact) < SOFT_WALL_DAMAGE_MIN_SPEED;
}

void GameModel::shieldImpact(const Impact& impact)
{
    const double impactSpeed = shieldImpactSpeed(impact);
    if (impactSpeed < SHIELD_DAMAGE_MIN_SPEED || cushioned(impact)) {
        return;
    }
    double severity = std::min(
        (impactSpeed - SHIELD_DAMAGE_MIN_SPEED)
            / (SHIELD_DAMAGE_MAX_SPEED - SHIELD_DAMAGE_MIN_SPEED),
        1.0);
    double damage = SHIELD_DAMAGE_MIN + (1.0 - SHIELD_DAMAGE_MIN) * severity;
    if (m_ticksSinceShieldDamage >= SHIELD_IMPACT_TICKS) {
        m_recentShieldDamage = 0.0;
    }
    if (damage > m_recentShieldDamage) {
        m_shield = std::max(m_shield - (damage - m_recentShieldDamage), 0.0);
        m_recentShieldDamage = damage;
    }
    m_ticksSinceShieldDamage = 0;
    m_shipModel->setShieldLevel(m_shield);
}

void GameModel::rechargeShield(double amount)
{
    m_shield = std::min(m_shield + amount, 1.0);
    m_shipModel->setShieldLevel(m_shield);
}

void GameModel::setShield(double value)
{
    m_shield = std::clamp(value, 0.0, 1.0);
    m_shipModel->setShieldLevel(m_shield);
}

void GameModel::tick()
{
    m_scheduler.processSchedule();
    ++m_ticksSinceShieldDamage;

    if (m_gameState == GameState::Exploding) {
        m_shipModel->setIsExploding(true);
        m_shipModel->setVisible(false);
        m_scheduler.doAfter(
            ScheduleEventName::Exploding, 40, [&]() { setGameState(GameState::Dead); });
    }
    if (m_breakableExploding) {
        m_breakableExplosionShape->setVisible(true);
        const QPointF position
            = m_breakableExplosionPosition.value_or(QPointF(m_shipModel->x(), m_shipModel->y()));
        m_breakableExplosionShape->setPos(position.x(), position.y());
        m_breakableExplosionShape->resize(1.2);
        m_scheduler.doAfter(ScheduleEventName::BreakableExploding, 40, [&]() {
            m_breakableExploding = false;
            buildBreakableExplosionShape();
        });
    }
    m_shipModel->tick(m_gameState == GameState::Exploding);
    if (m_gameState == GameState::Running) {
        tickCapture();
    } else if (m_gameState == GameState::Exploding) {
        m_captureOn = false;
    }

    // (Ejected ricochets are added after going through the shapes)
    std::vector<std::shared_ptr<GameShape>> ejecting;
    for (const auto& shape : m_allDynamicGameShapes) {
        shape->tickImplosion();
        if (m_gameState == GameState::Running) {
            if (shape->respawnDue() && !shape->isImploding()) {
                respawnRicochet(*shape);
            }
            shape->tickMaterialisation();
        }
        if (shape->getGameShapeType() != GameShapeType::SPECIAL || !shape->IsActive()) {
            continue;
        }
        if (m_gameState == GameState::Running) {
            shape->move();
            if (shape->ricochets()) {
                moveRicochet(shape);
            }
            if (shape->IsActive() && shape->ejectionDue()) {
                ejecting.push_back(shape);
            }
            if (shape->ageOneTick()) {
                // Its time to live is up
                implodeRicochet(*shape);
                shape->setRespawnDue(shape->respawns());
            }
            if (!shape->IsActive()) {
                continue;
            }
        }
        if (shape->getGravity() != 0.f) {

            if (shape->getScale() >= 1.01f) {
                shape->setPulsateAmount(-0.001f);
            }
            if (shape->getScale() <= 0.99) {
                shape->setPulsateAmount(0.001f);
            }
            shape->resize(shape->getScale() + shape->getPulsateAmount());

            // Note the ship moves by -(dX, dY) each tick
            auto& ship = shipModel();
            QPointF pull = gravityPull(*shape, ship.x(), ship.y());
            ship.setDx(ship.dX() - pull.x());
            ship.setDy(ship.dY() - pull.y());
        }
    }
    for (const auto& ejector : ejecting) {
        eject(ejector);
    }
    removeFinishedEjectedRicochets();
    for (auto& field : m_gravityFields) {
        if (field.shape->IsActive()) {
            tickGravityField(field);
        }
    }
}

const std::vector<std::shared_ptr<GameShape>>& GameModel::getAllDynamicObjects() const
{
    return m_allDynamicGameShapes;
}

void GameModel::togglePause()
{
    if (m_gameState == GameState::Paused) {
        m_gameState = GameState::Running;
    } else {
        m_gameState = GameState::Paused;
    }
}

bool GameModel::gameIsPaused()
{
    return m_gameState == GameState::Paused;
}

GameState GameModel::getGameState()
{
    return m_gameState;
}

void GameModel::setGameState(GameState state)
{
    m_gameState = state;
}

void GameModel::setBreakableExploding(bool value, std::optional<QPointF> position)
{
    m_breakableExploding = value;
    m_breakableExplosionPosition = position;
    m_breakableExplosionShape->setVisible(value);
}

} // namespace amaze
} // namespace marengo
