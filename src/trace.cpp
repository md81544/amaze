#include "trace.h"
#include "gamemodel.h"
#include "utils.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <map>
#include <memory>

namespace marengo {
namespace amaze {

namespace {

// Hundredths of a unit are plenty, and keep the JSON small
double rounded(double value)
{
    return std::round(value * 100.0) / 100.0;
}

const char* endName(TracedRicochet::End end)
{
    switch (end) {
        case TracedRicochet::End::Running:
            return "running";
        case TracedRicochet::End::TimeToLive:
            return "timeToLive";
        case TracedRicochet::End::Breakable:
            return "breakable";
        case TracedRicochet::End::Ejector:
            return "ejector";
        case TracedRicochet::End::Ship:
            return "ship";
        case TracedRicochet::End::Captured:
            return "captured";
    }
    return "running";
}

TracedRicochet::End endFor(RicochetHit::Target target)
{
    switch (target) {
        case RicochetHit::Target::Breakable:
            return TracedRicochet::End::Breakable;
        case RicochetHit::Target::Ship:
            return TracedRicochet::End::Ship;
        case RicochetHit::Target::Captured:
            return TracedRicochet::End::Captured;
        case RicochetHit::Target::Ejector:
            return TracedRicochet::End::Ejector;
    }
    return TracedRicochet::End::TimeToLive;
}

QPointF positionOf(const GameShape& shape)
{
    return { shape.getPosX(), shape.getPosY() };
}

} // namespace

Trace traceLevel(
    const std::string& levelFile, const std::string& dataDir, int ticks, unsigned int seed)
{
    utils::seedRandom(seed);
    GameModel model(dataDir);
    model.levelLoad(levelFile);
    model.setGameState(GameState::Running);
    auto& ship = model.shipModel();
    ship.setVisible(false);

    // The level's special objects and breakables, in the order the level
    // file gives them (which levelLoad() keeps), so they can be told apart by
    // their index in the file
    std::map<const GameShape*, int> specialIndex;
    std::map<const GameShape*, int> breakableIndex;
    for (const auto& shape : model.getAllDynamicObjects()) {
        if (shape->getGameShapeType() == GameShapeType::SPECIAL) {
            specialIndex.emplace(shape.get(), static_cast<int>(specialIndex.size()));
        } else if (shape->getGameShapeType() == GameShapeType::BREAKABLE) {
            breakableIndex.emplace(shape.get(), static_cast<int>(breakableIndex.size()));
        }
    }
    auto indexIn = [](const std::map<const GameShape*, int>& indexes,
                      const GameShape* shape) -> std::optional<int> {
        if (auto it = indexes.find(shape); it != indexes.end()) {
            return it->second;
        }
        return std::nullopt;
    };

    Trace trace;
    trace.ticks = ticks;
    trace.seed = seed;
    // The ricochets being traced, and which of trace.ricochets each is. (The
    // shapes are held on to, as the model drops ejected ricochets once
    // they've imploded.)
    std::map<std::shared_ptr<GameShape>, std::size_t> tracing;
    auto startTracing = [&](int tick) {
        for (const auto& shape : model.getAllDynamicObjects()) {
            if (shape->getGameShapeType() != GameShapeType::SPECIAL || !shape->ricochets()
                || !shape->IsActive() || tracing.contains(shape)) {
                continue;
            }
            TracedRicochet ricochet;
            ricochet.specialObject = indexIn(specialIndex, shape.get());
            if (!ricochet.specialObject) {
                ricochet.ejector = indexIn(specialIndex, shape->leavingEjector());
            }
            ricochet.startTick = tick;
            ricochet.points.push_back(positionOf(*shape));
            tracing.emplace(shape, trace.ricochets.size());
            trace.ricochets.push_back(std::move(ricochet));
        }
    };

    startTracing(0);
    for (int tick = 1; tick <= ticks; ++tick) {
        // The ship stays where it is, whatever pulls it
        ship.setDx(0.0);
        ship.setDy(0.0);
        model.tick();
        model.takeArenaSounds();
        std::map<const GameShape*, RicochetHit> hits;
        for (const RicochetHit& hit : model.takeRicochetHits()) {
            hits.emplace(hit.ricochet, hit);
        }
        for (auto it = tracing.begin(); it != tracing.end();) {
            const auto& shape = it->first;
            TracedRicochet& ricochet = trace.ricochets[it->second];
            ricochet.points.push_back(positionOf(*shape));
            if (shape->IsActive()) {
                ++it;
                continue;
            }
            // It has imploded (at its position now)
            if (auto hit = hits.find(shape.get()); hit != hits.end()) {
                ricochet.end = endFor(hit->second.target);
                if (hit->second.target == RicochetHit::Target::Breakable) {
                    ricochet.struck = indexIn(breakableIndex, hit->second.struck);
                } else if (hit->second.target == RicochetHit::Target::Ejector) {
                    ricochet.struck = indexIn(specialIndex, hit->second.struck);
                }
            } else {
                ricochet.end = TracedRicochet::End::TimeToLive;
            }
            it = tracing.erase(it);
        }
        // Those ejected, or respawned, this tick
        startTracing(tick);
    }
    return trace;
}

std::string traceToJson(const Trace& trace)
{
    QJsonArray ricochets;
    for (const auto& ricochet : trace.ricochets) {
        QJsonObject object;
        if (ricochet.specialObject) {
            object["specialObject"] = *ricochet.specialObject;
        }
        if (ricochet.ejector) {
            object["ejector"] = *ricochet.ejector;
        }
        object["startTick"] = ricochet.startTick;
        QJsonArray points;
        for (const QPointF& point : ricochet.points) {
            points.append(QJsonArray { rounded(point.x()), rounded(point.y()) });
        }
        object["points"] = points;
        object["end"] = endName(ricochet.end);
        if (ricochet.struck) {
            object["struck"] = *ricochet.struck;
        }
        ricochets.append(object);
    }
    QJsonObject root;
    root["traceVersion"] = 1;
    root["ticksPerSecond"] = TICKS_PER_SECOND;
    root["ticks"] = trace.ticks;
    root["seed"] = static_cast<qint64>(trace.seed);
    root["ricochets"] = ricochets;
    return QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString();
}

} // namespace amaze
} // namespace marengo
