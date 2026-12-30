#include "suns/orbital_habitats.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/survey_probes.hpp"
#include "suns/exotic_materials.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/planetary_recovery.hpp"
#include "suns/unknown_objects.hpp"
#include "suns/interstellar_medium.hpp"

#include "suns/communications.hpp"
#include "suns/transport_lines.hpp"
#include "suns/wormholes.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/scanners.hpp"
#include "suns/deep_space.hpp"
#include "fleet_sensor_sweep.hpp"
#include "flight_sensor_fields.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <tuple>
#include <utility>

namespace suns {

namespace {

Player* mutable_player(GameState& state, PlayerId id)
{
    const auto it = std::find_if(state.players.begin(), state.players.end(), [id](const Player& player) {
        return player.id == id;
    });
    return it == state.players.end() ? nullptr : &*it;
}

std::uint64_t stable_event_id(const PendingSurveyReport& report, PlayerId recipient)
{
    // FNV-1a over the stable event payload. Replays therefore reproduce the
    // same IDs without persisting UI unread state in the simulation.
    std::uint64_t hash = 1469598103934665603ULL;
    auto mix = [&](std::uint64_t value) {
        for (int byte = 0; byte < 8; ++byte) {
            hash ^= (value >> (byte * 8)) & 0xffULL;
            hash *= 1099511628211ULL;
        }
    };
    mix(static_cast<std::uint64_t>(GameEventKind::SystemSurveyed));
    mix(recipient);
    mix(report.star);
    mix(report.sourceFleet);
    mix(report.observedTurn);
    mix(report.deliveryTurn);
    mix(static_cast<std::uint64_t>(report.level));
    return hash;
}

GameEventKind event_kind(PlayerReportKind kind)
{
    switch (kind) {
    case PlayerReportKind::FleetArrived: return GameEventKind::FleetArrived;
    case PlayerReportKind::RouteCompleted: return GameEventKind::RouteCompleted;
    case PlayerReportKind::FleetStalledForFuel: return GameEventKind::FleetStalledForFuel;
    case PlayerReportKind::ProductionCompleted: return GameEventKind::ProductionCompleted;
    case PlayerReportKind::ColonyFounded: return GameEventKind::ColonyFounded;
    case PlayerReportKind::ProductionWaitingForMinerals: return GameEventKind::ProductionWaitingForMinerals;
    case PlayerReportKind::FleetTargetLost: return GameEventKind::FleetTargetLost;
    case PlayerReportKind::FleetsMerged: return GameEventKind::FleetsMerged;
    case PlayerReportKind::FleetScrapStatus: return GameEventKind::FleetScrapStatus;
    case PlayerReportKind::DecoyBroadcastStatus: return GameEventKind::DecoyBroadcastStatus;
    case PlayerReportKind::RadioSilenceEnded: return GameEventKind::RadioSilenceEnded;
    case PlayerReportKind::FleetFittingScanned: return GameEventKind::FleetFittingScanned;
    case PlayerReportKind::ProductionWaitingForShipyard:
        return GameEventKind::ProductionWaitingForShipyard;
    case PlayerReportKind::PrecursorArtifactsDiscovered:
        return GameEventKind::PrecursorArtifactsDiscovered;
    case PlayerReportKind::ResearchLevelCompleted:
        return GameEventKind::ResearchLevelCompleted;
    case PlayerReportKind::GroundInvasionWon: return GameEventKind::GroundInvasionWon;
    case PlayerReportKind::GroundInvasionLost: return GameEventKind::GroundInvasionLost;
    case PlayerReportKind::LandingBlocked: return GameEventKind::LandingBlocked;
    case PlayerReportKind::GroundDefenseWon: return GameEventKind::GroundDefenseWon;
    case PlayerReportKind::ColonyLost: return GameEventKind::ColonyLost;
    case PlayerReportKind::FreightDelivered: return GameEventKind::FreightDelivered;
    case PlayerReportKind::TransportLineDelivery: return GameEventKind::FreightDelivered;
    case PlayerReportKind::RemoteMiningOutput: return GameEventKind::RemoteMiningOutput;
    case PlayerReportKind::NativeOrbitalRadiationLoss: return GameEventKind::NativeOrbitalRadiationLoss;
    case PlayerReportKind::NativeOrbitalSupportRestored: return GameEventKind::NativeOrbitalSupportRestored;
    case PlayerReportKind::NativeOrbitalReserveUsed: return GameEventKind::NativeOrbitalReserveUsed;
    case PlayerReportKind::NativeOrbitalSupportFailure: return GameEventKind::NativeOrbitalSupportFailure;
    case PlayerReportKind::RemoteGeologyObserved: return GameEventKind::RemoteGeologyObserved;
    case PlayerReportKind::EnemyFleetDetected: return GameEventKind::EnemyFleetDetected;
    case PlayerReportKind::EnemyFleetLost: return GameEventKind::EnemyFleetLost;
    case PlayerReportKind::FleetMobilityRestored: return GameEventKind::FleetMobilityRestored;
    case PlayerReportKind::SpaceBattle: return GameEventKind::SpaceBattle;
    case PlayerReportKind::Bombardment: return GameEventKind::Bombardment;
    case PlayerReportKind::MineStrike: return GameEventKind::MineStrike;
    case PlayerReportKind::ScientificData: return GameEventKind::ScientificData;
    case PlayerReportKind::EmissionDetected: return GameEventKind::EmissionDetected;
    case PlayerReportKind::EnemyFleetReclassified: return GameEventKind::EnemyFleetReclassified;
    case PlayerReportKind::SensorInterferenceChanged: return GameEventKind::SensorInterferenceChanged;
    case PlayerReportKind::PlanetaryAftermath: return GameEventKind::PlanetaryAftermath;
    case PlayerReportKind::UnknownObjectObserved: return GameEventKind::UnknownObjectObserved;
    case PlayerReportKind::InterstellarMediumObserved: return GameEventKind::InterstellarMediumObserved;
    case PlayerReportKind::StargateTransit: return GameEventKind::StargateTransit;
    case PlayerReportKind::StargateTransitFailed: return GameEventKind::StargateTransitFailed;
    case PlayerReportKind::MobileStargateTransit: return GameEventKind::MobileStargateTransit;
    case PlayerReportKind::MobileStargateTransitFailed: return GameEventKind::MobileStargateTransitFailed;
    case PlayerReportKind::OutpostDeployed: return GameEventKind::OutpostDeployed;
    case PlayerReportKind::OutpostDeploymentFailed: return GameEventKind::OutpostDeploymentFailed;
    case PlayerReportKind::EngineeringProgress: return GameEventKind::EngineeringProgress;
    case PlayerReportKind::EngineeringPaused: return GameEventKind::EngineeringPaused;
    case PlayerReportKind::EngineeringResumed: return GameEventKind::EngineeringResumed;
    case PlayerReportKind::EngineeringCaptured: return GameEventKind::EngineeringCaptured;
    case PlayerReportKind::EngineeringDismantled: return GameEventKind::EngineeringDismantled;
    case PlayerReportKind::OutpostFuelExhausted: return GameEventKind::OutpostFuelExhausted;
    case PlayerReportKind::SampleRecovered: return GameEventKind::SampleRecovered;
    case PlayerReportKind::SampleRetained: return GameEventKind::SampleRetained;
    case PlayerReportKind::SampleDelivered: return GameEventKind::SampleDelivered;
    case PlayerReportKind::SampleDepleted: return GameEventKind::SampleDepleted;
    case PlayerReportKind::SampleHoldFull: return GameEventKind::SampleHoldFull;
    case PlayerReportKind::XenocrystalDiscovered: return GameEventKind::XenocrystalDiscovered;
    case PlayerReportKind::XenocrystalAcquired: return GameEventKind::XenocrystalAcquired;
    case PlayerReportKind::XenocrystalDepleted: return GameEventKind::XenocrystalDepleted;
    case PlayerReportKind::OrbitalBaseStatus: return GameEventKind::OrbitalBaseStatus;
    case PlayerReportKind::ResonanceProjectStatus: return GameEventKind::ResonanceProjectStatus;
    }
    return GameEventKind::FleetArrived;
}

GameEventSeverity event_severity(PlayerReportKind kind)
{
    if (kind == PlayerReportKind::NativeOrbitalRadiationLoss
        || kind == PlayerReportKind::NativeOrbitalReserveUsed || kind == PlayerReportKind::NativeOrbitalSupportFailure
        || kind == PlayerReportKind::SpaceBattle || kind == PlayerReportKind::Bombardment
        || kind == PlayerReportKind::MineStrike || kind == PlayerReportKind::EmissionDetected) return GameEventSeverity::Warning;
    if (kind == PlayerReportKind::ColonyLost) return GameEventSeverity::Critical;
    return kind == PlayerReportKind::OrbitalBaseStatus || kind == PlayerReportKind::EngineeringPaused || kind == PlayerReportKind::OutpostDeploymentFailed || kind == PlayerReportKind::OutpostFuelExhausted
            || kind == PlayerReportKind::StargateTransitFailed || kind == PlayerReportKind::MobileStargateTransitFailed
            || kind == PlayerReportKind::EnemyFleetDetected
            || kind == PlayerReportKind::FleetStalledForFuel
            || kind == PlayerReportKind::FleetTargetLost
            || kind == PlayerReportKind::ProductionWaitingForMinerals
            || kind == PlayerReportKind::ProductionWaitingForShipyard
            || kind == PlayerReportKind::GroundInvasionLost
            || kind == PlayerReportKind::LandingBlocked
        ? GameEventSeverity::Warning
        : GameEventSeverity::Information;
}

std::uint64_t stable_event_id(const PendingPlayerReport& report, PlayerId recipient)
{
    std::uint64_t hash = 1469598103934665603ULL;
    auto mix = [&](std::uint64_t value) {
        for (int byte = 0; byte < 8; ++byte) {
            hash ^= (value >> (byte * 8)) & 0xffULL;
            hash *= 1099511628211ULL;
        }
    };
    mix(static_cast<std::uint64_t>(event_kind(report.kind)));
    mix(recipient);
    if(report.scientificDataId) mix(report.scientificDataId);
    mix(report.observedTurn);
    mix(report.deliveryTurn);
    mix(report.star);
    mix(report.planet);
    mix(report.fleet);
    mix(report.shipDesign);
    mix(static_cast<std::uint64_t>(report.productionKind));
    mix(report.quantity);
    mix(static_cast<std::uint64_t>(report.researchField));
    mix(report.technologyLevel);
    if (report.kind >= PlayerReportKind::Bombardment) {
        mix(std::bit_cast<std::uint64_t>(report.contactPosition.x));
        mix(std::bit_cast<std::uint64_t>(report.contactPosition.y));
        mix(report.deliveredColonists);
    }
    if (report.emission) {
        mix(report.emission->emittedTurn);
        mix(std::uint64_t(report.emission->channel));
        if (report.emission->activity != SignalActivity::Unclassified) mix(std::uint64_t(report.emission->activity));
    }
    if(report.objectObservation) {
        const auto& x=*report.objectObservation; mix(x.id); mix(std::uint64_t(x.level));
        mix(x.kind ? std::uint64_t(*x.kind)+1 : 0);
        mix(std::bit_cast<std::uint64_t>(x.position.x)); mix(std::bit_cast<std::uint64_t>(x.position.y));
        if(x.velocity) {mix(std::bit_cast<std::uint64_t>(x.velocity->x));mix(std::bit_cast<std::uint64_t>(x.velocity->y));}
    }
    if (report.mediumObservation) {
        const auto& x=*report.mediumObservation; mix(x.id); mix(std::uint64_t(x.level));
        for (double value:{x.center.x,x.center.y,x.radiusX,x.radiusY,x.densityMinimum,x.densityMaximum})
            mix(std::bit_cast<std::uint64_t>(value));
    }
    if(report.aftermath) {
        const auto& a=*report.aftermath;
        mix(a.planet); mix(a.factoriesMinimum); mix(a.factoriesMaximum); mix(a.minesMinimum); mix(a.minesMaximum);
        mix(a.contaminationMinimum); mix(a.contaminationMaximum); mix(a.exact);
    }
    if (report.sensorStatus) {
        mix(report.sensorStatus->fleet); mix(report.sensorStatus->colony); mix(report.sensorStatus->interferencePercent);
        if (report.sensorStatus->fastLinkJammed) mix(1);
    }
    if(report.contact) { mix(std::uint64_t(report.contact->quality)); mix(report.contact->sourceFleet); mix(report.contact->sourceColony); mix(report.contact->jammed); }
    if (report.battle) {
        mix(std::bit_cast<std::uint64_t>(report.battle->position.x));
        mix(std::bit_cast<std::uint64_t>(report.battle->position.y));
        for (const auto& unit : report.battle->units) { mix(unit.fleet); mix(unit.design); if(unit.station) mix(unit.station); }
    }
    if (report.losses) {
        mix(static_cast<std::uint64_t>(report.losses->kind));
        mix(report.losses->ownColonistsLost);
        mix(report.losses->opposingColonistsLost);
        mix(report.losses->ownInstallationsLost);
        mix(report.losses->opposingInstallationsLost);
        mix(report.losses->ownShipsLost);
    }
    // A receiving colony gets one aggregated freight report per year.
    // The manifest is part of the stable identity even when replaying a turn.
    if (report.kind == PlayerReportKind::FreightDelivered || report.kind == PlayerReportKind::StargateTransit
        || report.kind == PlayerReportKind::MobileStargateTransit
        || report.kind == PlayerReportKind::RemoteMiningOutput
        || report.kind == PlayerReportKind::NativeOrbitalRadiationLoss
        || report.kind == PlayerReportKind::NativeOrbitalSupportRestored || report.kind == PlayerReportKind::NativeOrbitalReserveUsed
        || report.kind == PlayerReportKind::NativeOrbitalSupportFailure) {
        mix(std::bit_cast<std::uint64_t>(report.deliveredMinerals.ironium));
        mix(std::bit_cast<std::uint64_t>(report.deliveredMinerals.boranium));
        mix(std::bit_cast<std::uint64_t>(report.deliveredMinerals.germanium));
        mix(report.deliveredColonists);
    }
    if (report.kind == PlayerReportKind::EnemyFleetDetected
        || report.kind == PlayerReportKind::EnemyFleetLost) {
        mix(report.contactOwner);
        mix(std::bit_cast<std::uint64_t>(report.contactPosition.x));
        mix(std::bit_cast<std::uint64_t>(report.contactPosition.y));
    }
    return hash;
}

std::optional<PendingSurveyReport> read_system_survey(
    const GameState& state, PlayerId playerId, StarId star, FleetId sourceFleet,
    std::uint64_t observationTurn, SurveyLevel level, bool finalSurfaceObservation)
{
    if (level < SurveyLevel::OrbitalSurvey && survey_level(state, playerId, star) > level) return std::nullopt;
    std::optional<PlayerId> observedOwner;
    if (level >= SurveyLevel::OrbitalSurvey) {
        if (const auto* planet = find_planet_at_star(state, star)) observedOwner = planet->owner;
    }
    PendingSurveyReport candidate{
        .star = star, .sourceFleet = sourceFleet, .observedTurn = observationTurn, .level = level, .observedOwner = observedOwner,
    };
    candidate.planetSnapshot = capture_planet_survey(state, playerId, star, level, observationTurn);
    if (finalSurfaceObservation && candidate.planetSnapshot) {
        if (candidate.planetSnapshot->surfaceMinerals) candidate.planetSnapshot->surfaceMinerals->finalSurface = true;
        if(candidate.planetSnapshot->habitat)candidate.planetSnapshot->habitat->stationEvidenceTime=3*candidate.observedTurn+2;
        if (!candidate.planetSnapshot->xenocrystal) {
            if (const auto* p = find_planet_at_star(state, star); p && (p->owner == playerId || known_xenocrystal(state, playerId, p->id)))
                candidate.planetSnapshot->xenocrystal = XenocrystalObservation{{0, 0,
                    (!p->owner || p->owner == playerId) ? p->xenocrystal.surface : 0, 0}, observationTurn, false, 0, 1};
        } else candidate.planetSnapshot->xenocrystal->stockPhase = 1;
        const auto* p = find_planet_at_star(state, star);
        if (p && p->owner == playerId && candidate.planetSnapshot->xenocrystal)
            candidate.planetSnapshot->xenocrystal->colony = XenocrystalObservation::Colony{playerId, p->population, p->mines};
    }
    return candidate;
}

void publish_survey_report(GameState& state, PlayerId playerId, Position sourcePosition,
    PendingSurveyReport candidate, const CommunicationRoute* dispatchedRoute = nullptr)
{
    auto* player = mutable_player(state, playerId);
    if (!player) return;
    const auto observationTurn = candidate.observedTurn;
    const auto sourceFleet = candidate.sourceFleet;
    const auto deliveryTurn = dispatchedRoute
        ? observationTurn + dispatchedRoute->propagationTurns + dispatchedRoute->receiverDelay
        : fleet_report_delivery_turn(state, playerId, sourcePosition, observationTurn, sourceFleet);
    candidate.deliveryTurn = deliveryTurn;
    if (!dispatchedRoute)
        candidate.transmissionFleet = held_report_source(state, playerId, sourcePosition, observationTurn, sourceFleet);
    const auto star = candidate.star;
    const auto level = candidate.level;
    const auto phase = [](const auto& r) {
        if (r.planetSnapshot && r.planetSnapshot->habitat
            && r.planetSnapshot->habitat->nativeOrbit.station
            && r.planetSnapshot->habitat->nativeOrbit.servicedTurn == r.observedTurn
            && r.planetSnapshot->habitat->nativeOrbit.growthAppliedTurn == r.observedTurn) return 2;
        return r.planetSnapshot &&
        ((r.planetSnapshot->surfaceMinerals && r.planetSnapshot->surfaceMinerals->finalSurface)
          || (r.planetSnapshot->xenocrystal && r.planetSnapshot->xenocrystal->stockPhase)) ? 1 : 0; };
    const auto dominated = std::any_of(player->pendingSurveyReports.begin(), player->pendingSurveyReports.end(),
        [&](const PendingSurveyReport& report) {
            return report.star == star && report.level >= level && report.deliveryTurn <= deliveryTurn
                && !(report.observedTurn == observationTurn && phase(candidate) > phase(report))
                && (level < SurveyLevel::BasicScan || report.observedTurn >= observationTurn)
                && (report.planetSnapshot || !candidate.planetSnapshot);
        });
    if (dominated) return;

    std::erase_if(player->pendingSurveyReports, [&](const PendingSurveyReport& report) {
        return report.star == star && report.level <= level && report.deliveryTurn >= deliveryTurn
            && !(report.observedTurn == observationTurn && phase(report) != phase(candidate))
            && (report.level < SurveyLevel::BasicScan || report.observedTurn <= observationTurn);
    });
    player->pendingSurveyReports.push_back(std::move(candidate));
    if (dispatchedRoute) detail::record_dispatched_report(state, playerId, sourcePosition, observationTurn, *dispatchedRoute);
    else if (deliveryTurn != kAwaitingTransmission) record_report_transmission(state, playerId, sourcePosition, observationTurn, sourceFleet);
}

SurveyLevel best_observed_level(const GameState& state, PlayerId playerId, StarId star)
{
    auto level = survey_level(state, playerId, star);
    const auto* player = find_player(state, playerId);
    if (!player) return level;
    for (const auto& report : player->pendingSurveyReports) {
        if (report.star == star) level = std::max(level, report.level);
    }
    return level;
}

} // namespace

std::uint64_t scientific_data_id(const PendingPlayerReport& report,PlayerId recipient,std::uint64_t objective)
{
    auto identity=report;identity.deliveryTurn=0;identity.scientificDataId=0;
    auto hash=stable_event_id(identity,recipient);
    for(int byte=0;byte<8;++byte) {hash^=(objective>>(byte*8))&0xffULL;hash*=1099511628211ULL;}
    return hash?hash:1;
}

void queue_survey_report(GameState& state, PlayerId owner, StarId star, FleetId fleet,
    Position position, std::uint64_t turn, SurveyLevel level, bool finalSurfaceObservation)
{
    if (auto reading = read_system_survey(state, owner, star, fleet, turn, level, finalSurfaceObservation))
        publish_survey_report(state, owner, position, std::move(*reading));
}

std::optional<SurfaceMineralObservation> known_surface_minerals(const GameState& state, PlayerId owner, PlanetId id)
{
    const auto* p = find_planet(state, id);
    const auto* player = find_player(state, owner);
    if (!p || !player) return std::nullopt;
    for (const auto& k : player->surveyKnowledge) if (k.star == p->star && k.planetSnapshot) {
        if (k.planetSnapshot->surfaceMinerals) return k.planetSnapshot->surfaceMinerals;
        // Historical owner reports already carried exact stock before v110.
        if (k.observedOwner == owner && k.planetSnapshot->habitat)
            return SurfaceMineralObservation{k.planetSnapshot->habitat->minerals, k.observedTurn, true};
    }
    return std::nullopt;
}

const RemoteGeologyObservation* known_remote_geology(const GameState& state, PlayerId owner, PlanetId id)
{
    const auto* player = find_player(state, owner);
    if (!player) return nullptr;
    const auto at = std::lower_bound(player->remoteGeology.begin(), player->remoteGeology.end(), id,
        [](const auto& estimate, PlanetId planet) { return estimate.planet < planet; });
    return at != player->remoteGeology.end() && at->planet == id ? &*at : nullptr;
}

bool remote_geology_bands_valid(const MineralCargo& bands)
{
    const auto valid = [](double value) { return value >= 0 && value <= 90 && std::fmod(value, 10) == 0; };
    return valid(bands.ironium) && valid(bands.boranium) && valid(bands.germanium);
}

void publish_surface_mineral_reports(GameState& state, std::uint64_t turn)
{
    for (const auto& p : state.planets) {
        if (p.owner) continue;
        const auto* star = find_star(state, p.star);
        if (!star) continue;
        // Measuring a known world's stock must not turn a scannerless
        // colonizer into a planetary survey instrument. Pending real surveys
        // qualify too, so their final stock can travel in the same year's outbox.
        for (const auto& f : state.fleets) if (same_position(f.position, star->position)
            && best_observed_level(state, f.owner, star->id) >= SurveyLevel::OrbitalSurvey)
            queue_survey_report(state, f.owner, star->id, f.id, f.position, turn, SurveyLevel::OrbitalSurvey, true);
    }
}

void queue_player_report(
    GameState& state,
    PlayerId recipient,
    PlayerReportKind kind,
    Position sourcePosition,
    std::uint64_t observationTurn,
    StarId star,
    PlanetId planet,
    FleetId fleet,
    ShipDesignId shipDesign,
    ProductionKind productionKind,
    std::uint32_t quantity,
    ResearchField researchField,
    std::uint8_t technologyLevel,
    MineralCargo deliveredMinerals,
    std::uint64_t deliveredColonists,
    Position contactPosition,
    PlayerId contactOwner,
    std::optional<OperationalLossReport> losses,FleetId observer)
{
    auto* player = mutable_player(state, recipient);
    if (!player) return;
    // The colony or source gate reports the event after the fleet is gone.
    const bool fromColony = kind == PlayerReportKind::ColonyFounded
        || (kind == PlayerReportKind::StargateTransitFailed && static_cast<std::int32_t>(quantity) < 0);
    const auto source = observer ? observer : fromColony ? FleetId{0} : fleet;
    const auto deliveryTurn = dispatch_report_delivery_turn(state,recipient,sourcePosition,observationTurn,source);
    player->pendingPlayerReports.push_back({
        kind,
        observationTurn,
        deliveryTurn,
        star,
        planet,
        fleet,
        shipDesign,
        productionKind,
        sourcePosition,
        quantity,
        researchField,
        technologyLevel,
        deliveredMinerals,
        deliveredColonists,
        contactPosition,
        contactOwner,
        {},
        losses,
    });
    player->pendingPlayerReports.back().transmissionFleet =
        held_report_source(state,recipient,sourcePosition,observationTurn,source);
    if(kind==PlayerReportKind::ScientificData)
        player->pendingPlayerReports.back().scientificDataId=scientific_data_id(player->pendingPlayerReports.back(),recipient);
}

namespace {
double sensor_sweep_cloud_slope(const GameState& state)
{
    // The gradient of each quartic cloud profile is bounded by twice its peak
    // density divided by its shortest axis. Overlap adds the individual bounds.
    double slope = 0;
    if (state.interstellarMediumEnabled)
        for (const auto& cloud : state.interstellarClouds)
            slope += 2 * cloud.density / std::min(cloud.radiusX, cloud.radiusY);
    return slope;
}

struct SweepInterference {
    const detail::FlightSensorFields* fields{};
    double factor{1.0};
    std::optional<std::vector<SensorInterferenceSpan>> spans;

    double strength_at(const GameState& state, PlayerId owner, Position position, std::uint64_t turn) const
    {
        return factor * (fields ? detail::flight_sensor_interference(*fields, owner, position)
            : sensor_interference(state, owner, position, turn));
    }
};

bool sweep_reaches_target(const GameState& state, const detail::FleetSensorSweep& sweep,
    Position target, double range, std::uint64_t turn, double cloudSlope, SweepInterference& interference)
{
    const auto start = sweep.start, end = sweep.end;
    const double dx = end.x - start.x, dy = end.y - start.y;
    const double lengthSquared = dx * dx + dy * dy;
    const double projection = lengthSquared > 0 ? ((target.x - start.x) * dx + (target.y - start.y) * dy) / lengthSquared : 0;
    const double closest = std::clamp(projection, 0.0, 1.0);
    const auto position = [&](double t) { return Position{start.x + t * dx, start.y + t * dy}; };
    if (range == 0) return within_range(position(closest), target, 0);
    if (distance_between(position(closest), target) > range) return false;
    const auto margin = [&](double t, double localRange) {
        const auto sample = position(t);
        const auto distance = distance_between(sample, target);
        if (distance > localRange || cloudSlope == 0) return localRange - distance;
        return localRange * medium_active_sensor_factor(state, sample)
            * medium_active_path_factor(state, sample, target) - distance;
    };
    const auto covered = [&](double t) {
        return margin(t, range * (1 - interference.strength_at(state, sweep.owner, position(t), turn))) >= 0;
    };
    if (covered(closest)) return true;
    if (lengthSquared == 0) return false;

    if (!interference.spans) {
        interference.spans = interference.fields
            ? detail::flight_sensor_interference_spans(*interference.fields, sweep.owner, start, end)
            : sensor_interference_spans(state, sweep.owner, start, end, turn);
    }
    const auto flightLength = std::sqrt(lengthSquared);
    for (const auto& span : *interference.spans) {
        const auto localRange = range * (1 - interference.factor * span.strength);
        const auto nearest = std::clamp(projection, span.begin, span.end);
        if (distance_between(position(nearest), target) > localRange) continue;
        const auto at = [&](double t) {
            const auto value = margin(t, localRange);
            // At a field boundary, a positive margin also gives an accessible
            // point immediately inside this span. An exact fit must be checked there.
            return value > 0 || (value == 0 && ((t > span.begin && t < span.end) || covered(t)));
        };
        if (at(nearest)) return true;
        if (cloudSlope == 0) continue;
        if (at(span.begin) || at(span.end)) return true;

        // Varying cloud density can put the best observation away from the
        // closest pass. Bound the change in margin to skip impossible subspans.
        // Path-average density varies at half the local density bound.
        const auto marginSlope = 1 + (0.20 + 0.30 / 2) * cloudSlope * localRange;
        const auto search = [&](const auto& recurse, double begin, double finish) -> bool {
            const auto mid = (begin + finish) * 0.5;
            const auto value = margin(mid, localRange);
            if (value >= 0) return true;
            const auto width = (finish - begin) * flightLength;
            if (width <= 0.01 || value + marginSlope * width * 0.5 < 0) return false;
            return recurse(recurse, begin, mid) || recurse(recurse, mid, finish);
        };
        if (search(search, span.begin, span.end)) return true;
    }
    return false;
}

double geological_scanner_range(const GameState& state, const Fleet& fleet, std::uint64_t turn)
{
    if (state.mediumObserver || !fleet_active_sensors(fleet, turn)
        || (fleet.outpost != OutpostKind::None && !outpost_online(fleet))) return 0;
    double range = 0;
    for (const auto& stack : fleet_ship_stacks(fleet))
        if (const auto* design = find_ship_design(state, stack.design))
            for (const auto component : design->components)
                if (const auto* scanner = scanner_technology(component))
                    range = std::max(range, scanner->geologicalRange);
    return range;
}

void read_remote_geology(const GameState& state, const detail::FleetSensorSweep& sweep, std::uint64_t turn,
    double cloudSlope, SweepInterference& interference, std::vector<PendingPlayerReport>& readings)
{
    if (sweep.geologicalRange <= 0) return;
    for (const auto& star : state.stars) {
        if (same_position(sweep.end, star.position)
            || !sweep_reaches_target(state, sweep, star.position, sweep.geologicalRange, turn, cloudSlope, interference)) continue;
        const auto* planet = find_planet_at_star(state, star.id);
        if (!planet || planet_geology_known(state, sweep.owner, planet->id)) continue;
        const auto c = planet_mineral_concentration(state, *planet);
        const auto band = [](double value) { return std::floor(std::clamp(value, 0.0, 99.0) / 10) * 10; };
        readings.push_back({
            .kind = PlayerReportKind::RemoteGeologyObserved,
            .observedTurn = turn,
            .star = star.id,
            .planet = planet->id,
            .fleet = sweep.fleet,
            .position = sweep.end,
            .deliveredMinerals = {band(c.ironium), band(c.boranium), band(c.germanium)},
        });
    }
}

void publish_remote_geology(GameState& state, PlayerId owner, std::vector<PendingPlayerReport>& readings,
    const CommunicationRoute* dispatchedRoute = nullptr)
{
    auto* player = mutable_player(state, owner);
    if (!player || readings.empty()) return;
    const auto& first = readings.front();
    const auto turn = first.observedTurn;
    const auto position = first.position;
    const auto source = first.fleet;
    const auto carrier = dispatchedRoute ? 0 : held_report_source(state, owner, position, turn, source);
    const auto route = dispatchedRoute ? *dispatchedRoute
        : carrier ? CommunicationRoute{} : communication_route(state, owner, position, turn);
    const auto delivery = carrier ? kAwaitingTransmission : turn + route.propagationTurns + route.receiverDelay;
    bool added = false;
    for (auto& reading : readings) {
        const auto matches = [&](const auto& report) {
            return report.kind == PlayerReportKind::RemoteGeologyObserved && report.planet == reading.planet;
        };
        if (std::any_of(player->pendingPlayerReports.begin(), player->pendingPlayerReports.end(), [&](const auto& report) {
                return matches(report) && report.transmissionFleet == carrier
                    && report.observedTurn >= turn && report.deliveryTurn <= delivery;
            })) continue;
        std::erase_if(player->pendingPlayerReports, [&](const auto& report) {
            return matches(report) && report.transmissionFleet == source && report.observedTurn < turn;
        });
        reading.deliveryTurn = delivery;
        reading.transmissionFleet = carrier;
        player->pendingPlayerReports.push_back(std::move(reading));
        added = true;
    }
    if (added && !carrier) detail::record_dispatched_report(state, owner, position, turn, route);
}
} // namespace

std::optional<detail::FleetSensorSweep> detail::prepare_fleet_sensor_sweep(
    GameState& state, const Fleet& fleet, Position start, Position end, std::uint64_t turn)
{
    FleetSensorSweep sweep{fleet.owner, fleet.id, start, end};
    if (fleet_active_sensors(fleet, turn) && fleet_has_scanner(state, fleet)) {
        sweep.scannerRange = fleet_sensor_range(state, fleet);
        sweep.penetratingRange = fleet_penetrating_sensor_range(state, fleet);
    }
    sweep.geologicalRange = geological_scanner_range(state, fleet, turn);
    sweep.anomalyDetector = !state.wormholes.empty() && fleet_has_anomaly_detector(state, fleet);
    if (!sweep.scannerRange && sweep.geologicalRange <= 0 && !sweep.anomalyDetector) return std::nullopt;
    sweep.interferenceFactor = fleet_sensor_interference_factor(state, fleet);
    if (!fleet_transmits(fleet, turn) && held_report_source(state, fleet.owner, end, turn, fleet.id)) {
        // Only the passive anomaly detector can make a flyby observation
        // without transmission. Keep it in the onboard outbox immediately.
        observe_wormhole_sweep(state, fleet, start, end, turn);
        return std::nullopt;
    }
    return sweep;
}

std::optional<detail::FleetSensorReadings> detail::read_fleet_sensor_sweep(
    const GameState& state, const FleetSensorSweep& sweep, std::uint64_t turn, const FlightSensorFields* fields)
{
    FleetSensorReadings readings{sweep.owner, sweep.fleet, sweep.end, turn};
    SweepInterference interference{fields, sweep.interferenceFactor};
    if (!state.wormholes.empty()) {
        const auto range = sweep.scannerRange.value_or(0.0) * (1 - interference.strength_at(state, sweep.owner, sweep.end, turn))
            * medium_active_sensor_factor(state, sweep.end);
        read_wormhole_sweep(state, sweep, range, readings);
    }
    const auto cloudSlope = sensor_sweep_cloud_slope(state);
    read_remote_geology(state, sweep, turn, cloudSlope, interference, readings.geology);

    if (sweep.scannerRange) {
        for (const auto& star : state.stars) {
            if (!sweep_reaches_target(state, sweep, star.position, *sweep.scannerRange, turn, cloudSlope, interference)) continue;
            const auto level = sweep.penetratingRange > 0 && sweep_reaches_target(state, sweep,
                star.position, sweep.penetratingRange, turn, cloudSlope, interference)
                ? SurveyLevel::BasicScan
                : SurveyLevel::SystemScan;
            if (auto survey = read_system_survey(state, sweep.owner, star.id, sweep.fleet, turn, level, false))
                readings.surveys.push_back(std::move(*survey));
        }
    }
    if (readings.wormholes.empty() && readings.geology.empty() && readings.surveys.empty()) return std::nullopt;
    return readings;
}

void detail::dispatch_fleet_sensor_readings(GameState& state, FleetSensorReadings&& readings)
{
    const auto route = communication_route(state, readings.owner, readings.source, readings.observedTurn);
    dispatch_wormhole_readings(state, readings, route);
    publish_remote_geology(state, readings.owner, readings.geology, &route);
    for (auto& survey : readings.surveys)
        publish_survey_report(state, readings.owner, readings.source, std::move(survey), &route);
}

void observe_fleet_sensor_sweep(
    GameState& state,
    const Fleet& fleet,
    Position start,
    Position end,
    std::uint64_t observationTurn)
{
    const auto sweep = detail::prepare_fleet_sensor_sweep(state, fleet, start, end, observationTurn);
    if (!sweep) return;
    if (auto readings = detail::read_fleet_sensor_sweep(state, *sweep, observationTurn))
        detail::dispatch_fleet_sensor_readings(state, std::move(*readings));
}

void observe_current_sensor_coverage(GameState& state, std::uint64_t observationTurn, FleetId onlyFleet)
{
    struct ColonyScanner { const Planet* planet; Position position; double range; std::optional<CommunicationRoute> route{}; };
    struct FleetScanner { Fleet* fleet; double range, penetrating; std::optional<CommunicationRoute> route{}; };
    // Several stars can be visible from the same radio. Resolve the path
    // only on the first reading. The normal report filter still decides
    // whether anything is emitted, and silent sources keep their outboxes.
    const auto publish = [&](PlayerId owner, StarId star, FleetId fleet, Position source,
                             SurveyLevel level, std::optional<CommunicationRoute>& route) {
        auto reading = read_system_survey(state, owner, star, fleet, observationTurn, level, false);
        if (!reading) return;
        if (!route && !held_report_source(state, owner, source, observationTurn, fleet))
            route = communication_route(state, owner, source, observationTurn);
        publish_survey_report(state, owner, source, std::move(*reading), route ? &*route : nullptr);
    };
    const auto factor = [&](PlayerId owner, Position position) {
        return (1 - sensor_interference(state, owner, position, observationTurn)) * medium_active_sensor_factor(state, position);
    };
    std::vector<ColonyScanner> colonies;
    if (!onlyFleet) for (const auto& planet : state.planets) {
        const auto radar = planetary_radar_range(planet.radar);
        if (!planet.owner || radar <= 0) continue;
        if (const auto* star = find_star(state, planet.star))
            colonies.push_back({&planet, star->position, radar * factor(planet.owner, star->position)});
    }
    std::vector<FleetScanner> fleets;
    for (auto& fleet : state.fleets) {
        if ((onlyFleet && fleet.id != onlyFleet) || !fleet_active_sensors(fleet, observationTurn)
            || !fleet_has_scanner(state, fleet)) continue;
        const auto range = fleet_sensor_range(state, fleet);
        const auto signal = (1 - sensor_interference(state, fleet, observationTurn))
            * medium_active_sensor_factor(state, fleet.position);
        fleets.push_back({&fleet, range * signal, fleet_penetrating_sensor_range(state, fleet) * signal});
    }
    for (const auto& star : state.stars) {
        for (auto& scanner : colonies) {
            const auto& planet = *scanner.planet;
            if (within_range(scanner.position, star.position, scanner.range)
                && within_range(scanner.position, star.position,
                    scanner.range * medium_active_path_factor(state, scanner.position, star.position))) {
                publish(planet.owner, star.id, 0, scanner.position,
                    star.id == planet.star ? SurveyLevel::GeologicalSurvey : SurveyLevel::SystemScan, scanner.route);
            }
        }

        for (auto& scanner : fleets) {
            auto& fleet = *scanner.fleet;
            if (!within_range(fleet.position, star.position, scanner.range)) continue;
            const auto medium=medium_active_path_factor(state,fleet.position,star.position);
            if (within_range(fleet.position, star.position, scanner.range * medium)) {
                auto level = SurveyLevel::SystemScan;
                if (same_position(fleet.position, star.position)) {
                    const auto known = (fleet.probe.configured || probe_capable(state, fleet)) ? probe_survey_level(fleet, star.id)
                        : best_observed_level(state, fleet.owner, star.id);
                    if (known < SurveyLevel::OrbitalSurvey) level = SurveyLevel::OrbitalSurvey;
                    else if (known < SurveyLevel::GeologicalSurvey) level = SurveyLevel::GeologicalSurvey;
                    else level = SurveyLevel::DeepSurvey;
                } else if (within_range(fleet.position, star.position, scanner.penetrating * medium)) {
                    level = SurveyLevel::BasicScan;
                }
                if (!state.mediumObserver && (fleet.probe.configured || probe_capable(state, fleet)))
                    record_probe_survey(fleet, star.id, level, observationTurn);
                publish(fleet.owner, star.id, fleet.id, fleet.position, level, scanner.route);
            }
        }
    }
    const auto cloudSlope = sensor_sweep_cloud_slope(state);
    for (const auto& fleet : state.fleets) {
        if (onlyFleet && fleet.id != onlyFleet) continue;
        const auto range = geological_scanner_range(state, fleet, observationTurn);
        if (range <= 0) continue;
        const detail::FleetSensorSweep sweep{
            .owner = fleet.owner, .fleet = fleet.id, .start = fleet.position, .end = fleet.position, .geologicalRange = range,
        };
        SweepInterference interference{nullptr, fleet_sensor_interference_factor(state, fleet)};
        std::vector<PendingPlayerReport> readings;
        read_remote_geology(state, sweep, observationTurn, cloudSlope, interference, readings);
        publish_remote_geology(state, fleet.owner, readings);
    }
}

void observe_enemy_fleet_contacts(GameState& state,std::uint64_t turn)
{ observe_reconnaissance(state,turn); }

std::vector<GameEvent> deliver_due_survey_reports(GameState& state)
{
    std::vector<GameEvent> events;
    for (auto& player : state.players) {
        std::stable_sort(player.pendingSurveyReports.begin(), player.pendingSurveyReports.end(),
            [](const PendingSurveyReport& lhs, const PendingSurveyReport& rhs) {
                if (lhs.deliveryTurn != rhs.deliveryTurn) return lhs.deliveryTurn < rhs.deliveryTurn;
                if (lhs.observedTurn != rhs.observedTurn) return lhs.observedTurn < rhs.observedTurn;
                if (lhs.star != rhs.star) return lhs.star < rhs.star;
                return lhs.level > rhs.level;
            });

        std::vector<PendingSurveyReport> due;
        for (const auto& report : player.pendingSurveyReports) {
            if (report.deliveryTurn > state.turn) break;
            due.push_back(report);
        }

        std::stable_sort(due.begin(), due.end(), [](const PendingSurveyReport& lhs, const PendingSurveyReport& rhs) {
            if (lhs.star != rhs.star) return lhs.star < rhs.star;
            if (lhs.observedTurn != rhs.observedTurn) return lhs.observedTurn < rhs.observedTurn;
            if (lhs.level != rhs.level) return lhs.level > rhs.level;
            return lhs.sourceFleet < rhs.sourceFleet;
        });
        for (const auto& report : due) {
            const auto existing = std::find_if(
                player.surveyKnowledge.begin(), player.surveyKnowledge.end(),
                [&](const SystemSurveyKnowledge& entry) { return entry.star == report.star; });
            const bool newerNativeEconomy = report.planetSnapshot && report.planetSnapshot->habitat
                && report.planetSnapshot->habitat->nativeOrbit.station
                && report.planetSnapshot->habitat->nativeOrbit.servicedTurn == report.observedTurn
                && report.planetSnapshot->habitat->nativeOrbit.growthAppliedTurn == report.observedTurn
                && (existing == player.surveyKnowledge.end() || (existing->observedTurn <= report.observedTurn
                    && (!existing->planetSnapshot || !existing->planetSnapshot->habitat
                        || existing->planetSnapshot->habitat->nativeOrbit.growthAppliedTurn < report.observedTurn)));
            const auto* observedPlanet = find_planet_at_star(state, report.star);
            const auto oldExotic = observedPlanet ? known_xenocrystal(state, player.id, observedPlanet->id) : std::nullopt;
            const auto incomingExotic = report.planetSnapshot ? report.planetSnapshot->xenocrystal : std::nullopt;
            const auto oldStock = observedPlanet ? known_surface_minerals(state, player.id, observedPlanet->id) : std::nullopt;
            const auto incomingStock = report.planetSnapshot ? report.planetSnapshot->surfaceMinerals : std::nullopt;
            const bool newerStock = incomingStock && (!oldStock
                || std::pair(incomingStock->observedTurn, incomingStock->finalSurface)
                    > std::pair(oldStock->observedTurn, oldStock->finalSurface)
                || (newerNativeEconomy && incomingStock->observedTurn == oldStock->observedTurn));
            const bool newerExotic = incomingExotic && (!oldExotic || incomingExotic->observedTurn > oldExotic->observedTurn
                || (incomingExotic->observedTurn == oldExotic->observedTurn && incomingExotic->stockPhase > oldExotic->stockPhase)
                || (newerNativeEconomy && incomingExotic->observedTurn == oldExotic->observedTurn)
                || (incomingExotic->depositSurveyed && (!oldExotic->depositSurveyed
                    || incomingExotic->depositObservedTurn > oldExotic->depositObservedTurn)));
            const auto previousLevel = survey_level(state, player.id, report.star);
            if (previousLevel > report.level
                && report.level < SurveyLevel::OrbitalSurvey) continue;
            if (!newerExotic && !newerStock && !newerNativeEconomy && existing != player.surveyKnowledge.end()
                && existing->level == report.level
                && (existing->observedTurn > report.observedTurn
                    || (existing->observedTurn == report.observedTurn
                        && (existing->planetSnapshot || !report.planetSnapshot)))) continue;
            const auto previousObservedTurn = existing == player.surveyKnowledge.end() ? 0 : existing->observedTurn;
            set_survey_level(state, player.id, report.star, report.level, report.observedTurn, false);
            const auto updated = std::find_if(player.surveyKnowledge.begin(), player.surveyKnowledge.end(),
                [&](const auto& entry) { return entry.star == report.star; });
            if (updated != player.surveyKnowledge.end()
                && (report.observedTurn >= previousObservedTurn
                    || (previousLevel < SurveyLevel::OrbitalSurvey && report.level >= SurveyLevel::OrbitalSurvey))
                && !(oldExotic && incomingExotic && oldExotic->observedTurn == incomingExotic->observedTurn
                    && oldExotic->stockPhase > incomingExotic->stockPhase)
                && (report.level >= SurveyLevel::OrbitalSurvey || updated->level < SurveyLevel::OrbitalSurvey))
            {
                auto evidence=report.planetSnapshot;
                merge_received_habitat_station(evidence,updated->planetSnapshot,player);
                updated->planetSnapshot=std::move(evidence);
            }
            if (updated != player.surveyKnowledge.end() && updated->planetSnapshot) {
                updated->planetSnapshot->surfaceMinerals = newerStock ? incomingStock : oldStock;
                if (newerExotic) {
                    auto merged = oldExotic.value_or(*incomingExotic);
                    if (!oldExotic || incomingExotic->observedTurn > oldExotic->observedTurn
                        || (incomingExotic->observedTurn == oldExotic->observedTurn && incomingExotic->stockPhase >= oldExotic->stockPhase)) {
                        merged.site.surface = incomingExotic->site.surface;
                        merged.site.extractedLastYear = incomingExotic->site.extractedLastYear;
                        merged.observedTurn = incomingExotic->observedTurn;
                        merged.stockPhase = incomingExotic->stockPhase;
                        merged.colony = incomingExotic->colony;
                    }
                    if (incomingExotic->depositSurveyed && (!oldExotic || !oldExotic->depositSurveyed
                        || incomingExotic->depositObservedTurn >= oldExotic->depositObservedTurn)) {
                        merged.depositSurveyed = true; merged.depositObservedTurn = incomingExotic->depositObservedTurn;
                        merged.site.original = incomingExotic->site.original; merged.site.remaining = incomingExotic->site.remaining;
                    }
                    updated->planetSnapshot->xenocrystal = merged;
                }
                else if (oldExotic) updated->planetSnapshot->xenocrystal = oldExotic;
            }
            if (newerExotic && incomingExotic->site.original && (!oldExotic || !oldExotic->site.original)) {
                GameEvent discovery;
                discovery.id = stable_event_id(report, player.id) ^ 0x58454e4f43525953ULL;
                discovery.turn = state.turn; discovery.observedTurn = incomingExotic->observedTurn;
                discovery.recipient = player.id; discovery.kind = GameEventKind::XenocrystalDiscovered;
                discovery.star = report.star; discovery.planet = observedPlanet->id; discovery.fleet = report.sourceFleet;
                if (const auto* star = find_star(state, report.star)) discovery.position = star->position;
                discovery.quantity = incomingExotic->site.remaining;
                events.push_back(discovery);
            }
            if (report.level >= SurveyLevel::OrbitalSurvey) {
                const auto knowledge = std::find_if(
                    player.surveyKnowledge.begin(), player.surveyKnowledge.end(),
                    [&](const SystemSurveyKnowledge& entry) { return entry.star == report.star; });
                if (knowledge != player.surveyKnowledge.end()
                    && report.observedTurn >= knowledge->observedTurn)
                    knowledge->observedOwner = report.observedOwner;
            }
            if (updated != player.surveyKnowledge.end() && updated->observedOwner == player.id
                && updated->planetSnapshot && updated->planetSnapshot->habitat) {
                const auto& habitat = *updated->planetSnapshot->habitat;
                if (habitat.station && habitat.station->owner == player.id) {
                    // A received station can prove a conversion before its
                    // original operational report arrives. Retire only that
                    // source durably; later outages must not resurrect it.
                    // Recovery/founding messages keep their own delivery dates.
                    std::erase_if(state.pendingFleetLossContacts, [&](const auto& loss) {
                        if (loss.lastContact.owner != player.id) return false;
                        const auto& known = loss.lastContact.telemetry;
                        if (known.outpost == OutpostKind::OrbitalShipyard
                            && known.orbitalBase.planet == habitat.station->planet
                            && habitat.stationEvidenceTime / 3 > known.observedTurn) return true;
                        if (habitat.nativeOrbit.station != habitat.station->id) return false;
                        return std::any_of(player.pendingPlayerReports.begin(),player.pendingPlayerReports.end(),
                            [&](const auto& founding) {
                                return founding.kind == PlayerReportKind::ColonyFounded
                                    && founding.fleet == loss.lastContact.id
                                    && founding.planet == habitat.station->planet
                                    && founding.observedTurn <= habitat.stationEvidenceTime / 3;
                            });
                    });
                }
            }
            if (report.level <= previousLevel) continue;

            const auto* planet = find_planet_at_star(state, report.star);
            const auto* star = find_star(state, report.star);
            const auto knownHabitability = planet
                ? known_planet_habitability(state, player.id, planet->id).value_or(0)
                : 0;
            const auto artifactHint = planet && report.level >= SurveyLevel::DeepSurvey
                ? known_precursor_artifact_hint(state, player.id, planet->id).value_or(false)
                : false;
            events.push_back({
                stable_event_id(report, player.id),
                state.turn,
                report.observedTurn,
                player.id,
                GameEventKind::SystemSurveyed,
                GameEventSeverity::Information,
                report.star,
                planet ? planet->id : 0,
                report.sourceFleet,
                0,
                ProductionKind::ColonyShip,
                star ? star->position : Position{},
                knownHabitability,
                report.level,
                ResearchField::Electronics,
                0,
                artifactHint,
            });
        }

        std::erase_if(player.pendingSurveyReports, [&](const PendingSurveyReport& report) {
            return report.deliveryTurn <= state.turn
                || (survey_level(state, player.id, report.star) > report.level
                    && report.level < SurveyLevel::OrbitalSurvey);
        });
    }
    return events;
}

std::vector<GameEvent> deliver_due_player_reports(GameState& state)
{
    deliver_reconnaissance(state);
    std::vector<GameEvent> events;
    for (auto& player : state.players) {
        prune_transport_receipts(player,state.turn);
        discard_redundant_emission_reports(player, state.turn);
        std::stable_sort(player.pendingPlayerReports.begin(), player.pendingPlayerReports.end(),
            [](const PendingPlayerReport& lhs, const PendingPlayerReport& rhs) {
                if (lhs.deliveryTurn != rhs.deliveryTurn) return lhs.deliveryTurn < rhs.deliveryTurn;
                if (lhs.observedTurn != rhs.observedTurn) return lhs.observedTurn < rhs.observedTurn;
                if (lhs.kind != rhs.kind) return lhs.kind < rhs.kind;
                if (lhs.fleet != rhs.fleet) return lhs.fleet < rhs.fleet;
                return lhs.planet < rhs.planet;
            });

        for (const auto& report : player.pendingPlayerReports) {
            if (report.deliveryTurn > state.turn) break;
            if (report.kind == PlayerReportKind::RemoteGeologyObserved) {
                if (planet_geology_known(state, player.id, report.planet)) continue;
                const auto at = std::lower_bound(player.remoteGeology.begin(), player.remoteGeology.end(), report.planet,
                    [](const auto& estimate, PlanetId planet) { return estimate.planet < planet; });
                const RemoteGeologyObservation incoming{report.planet, report.fleet, report.observedTurn, report.deliveredMinerals};
                if (at == player.remoteGeology.end() || at->planet != report.planet)
                    player.remoteGeology.insert(at, incoming);
                else {
                    if (at->observedTurn >= incoming.observedTurn) continue;
                    const bool changed = at->bandLower.ironium != incoming.bandLower.ironium
                        || at->bandLower.boranium != incoming.bandLower.boranium
                        || at->bandLower.germanium != incoming.bandLower.germanium;
                    *at = incoming;
                    if (!changed) continue;
                }
            }
            if(report.kind==PlayerReportKind::TransportLineDelivery) {
                receive_transport_receipt(player,report,state.turn);
                continue; // The ordinary colony manifest remains the single Freight/History economic event.
            }
            if(report.kind==PlayerReportKind::ScientificData) {
                const auto id=report.scientificDataId?report.scientificDataId:scientific_data_id(report,player.id);
                const auto at=std::lower_bound(player.receivedScientificData.begin(),player.receivedScientificData.end(),id);
                if(at!=player.receivedScientificData.end() && *at==id) continue;
                player.receivedScientificData.insert(at,id);
            }
            auto medium=report.mediumObservation;
            if (medium) {
                medium->receivedTurn=state.turn;
                auto current=std::find_if(player.mediumKnowledge.begin(),player.mediumKnowledge.end(),
                    [&](const auto& x) { return x.id==medium->id; });
                const bool upgraded=current==player.mediumKnowledge.end() || medium->level>current->level;
                if (upgraded || (medium->level==current->level && medium->observedTurn>current->observedTurn)) {
                    if (current==player.mediumKnowledge.end()) player.mediumKnowledge.push_back(*medium);
                    else *current=*medium;
                }
                if (!upgraded) continue; // Refresh routine measurements without annual briefings.
            }
            auto object=report.objectObservation;
            if(object) {
                object->receivedTurn=state.turn;
                auto current=std::find_if(player.objectKnowledge.begin(),player.objectKnowledge.end(),
                    [&](const auto& x){return x.id==object->id;});
                // A study is a finite discovery per empire, including when an
                // already delivered packet is replayed or copied in an outbox.
                if(report.kind==PlayerReportKind::ScientificData && current!=player.objectKnowledge.end()
                    && current->level==ObjectKnowledgeLevel::Studied) continue;
                const bool upgraded=current==player.objectKnowledge.end() || object->level>current->level;
                const bool moving=(object->kind && unknown_object_is_moving(*object->kind))
                    || (current!=player.objectKnowledge.end() && current->kind && unknown_object_is_moving(*current->kind));
                if(moving && current!=player.objectKnowledge.end()) {
                    // Classification accumulates; a moving position has its own
                    // chronology. Late study must not rewind a newer fix, and a
                    // fresh coarse detection must not pretend to be an old fix.
                    const auto level=std::max(current->level,object->level);
                    const auto kind=object->kind ? object->kind : current->kind;
                    if(object->observedTurn>current->observedTurn
                        || (object->observedTurn==current->observedTurn && object->uncertainty<current->uncertainty)) *current=*object;
                    current->level=level;current->kind=kind;
                } else if(upgraded || (object->level==current->level && object->observedTurn>current->observedTurn)) {
                    if(current==player.objectKnowledge.end()) player.objectKnowledge.push_back(*object);
                    else *current=*object;
                }
                if(report.kind==PlayerReportKind::UnknownObjectObserved && !upgraded) continue;
            }
            auto aftermath=report.aftermath;
            if(aftermath) {
                aftermath->receivedTurn=state.turn;
                auto current=std::find_if(player.planetaryAftermath.begin(),player.planetaryAftermath.end(),
                    [&](const auto& a){return a.planet==report.planet;});
                const bool newer=current==player.planetaryAftermath.end() || aftermath->observedTurn>current->observedTurn
                    || (aftermath->observedTurn==current->observedTurn && aftermath->exact && !current->exact);
                const bool changed=current==player.planetaryAftermath.end() || !same_aftermath_estimate(*current,*aftermath);
                if(newer) {
                    if(current==player.planetaryAftermath.end()) player.planetaryAftermath.push_back(*aftermath);
                    else *current=*aftermath;
                }
                // Routine unchanged measurements refresh the date without a
                // new briefing every year. Old packets never roll knowledge back.
                if(report.kind==PlayerReportKind::PlanetaryAftermath && (!newer || !changed)) continue;
            }
            if(report.sensorStatus) {
                const auto current=std::find_if(player.sensorStatus.begin(),player.sensorStatus.end(),[&](const auto& x){return x.fleet==report.fleet && x.colony==report.planet;});
                if(current!=player.sensorStatus.end() && current->observedTurn>report.observedTurn) continue;
            }
            if(report.contact) {
                const auto current=std::find_if(player.enemyContacts.begin(),player.enemyContacts.end(),[&](const auto& c){return c.fleet==report.fleet;});
                if(current!=player.enemyContacts.end() && current->observedTurn>report.observedTurn) continue;
            }
            if(report.contact || report.sensorStatus) {
                const auto id=stable_event_id(report,player.id);
                if(std::any_of(events.begin(),events.end(),[&](const auto& e){return e.id==id;})
                    || std::any_of(player.history.begin(),player.history.end(),[&](const auto& h){return std::any_of(h.milestones.begin(),h.milestones.end(),[&](const auto& m){return m.eventId==id;});})) continue;
            }
            if (report.fitting) {
                const auto& fitting = *report.fitting;
                const auto old = std::find_if(player.fleetFittings.begin(), player.fleetFittings.end(),
                    [&](const auto& known) { return known.fleet == fitting.fleet; });
                if (old == player.fleetFittings.end()) player.fleetFittings.push_back(fitting);
                else if (fitting.observedTurn > old->observedTurn
                    || (fitting.observedTurn == old->observedTurn
                        && fitting.designs.size() > old->designs.size())) *old = fitting;
                else continue;
            }
            apply_received_station_battle(player,report);
            if (report.kind == PlayerReportKind::ScientificData) apply_scientific_data(state, player, report, events);
            const auto quantity = static_cast<std::int32_t>(report.quantity);
            auto severity = event_severity(report.kind);
            if (quantity < 0 && report.kind == PlayerReportKind::StargateTransit) severity = GameEventSeverity::Warning;
            if (quantity < 0 && report.kind == PlayerReportKind::StargateTransitFailed) severity = GameEventSeverity::Critical;
            if ((report.kind == PlayerReportKind::FleetScrapStatus || report.kind == PlayerReportKind::DecoyBroadcastStatus)
                && report.quantity > 2) severity = GameEventSeverity::Warning;
            if (report.kind == PlayerReportKind::XenocrystalDepleted
                || (report.kind == PlayerReportKind::ResonanceProjectStatus && report.quantity > kResonanceWork)) severity = GameEventSeverity::Warning;
            if (report.kind==PlayerReportKind::OrbitalBaseStatus && report.quantity>0 && !report.deliveredColonists) severity=GameEventSeverity::Information;
            if(report.sensorStatus) severity=report.quantity?GameEventSeverity::Warning:GameEventSeverity::Information;
            if (report.battle) {
                bool survivors = false, losses = false;
                for (const auto& unit : report.battle->units) if (unit.owner == player.id) {
                    survivors |= unit.survivingShips > 0;
                    losses |= unit.survivingShips < unit.initialShips;
                }
                severity = !survivors ? GameEventSeverity::Critical
                    : losses || report.battle->stalemate ? GameEventSeverity::Warning : GameEventSeverity::Information;
            }
            events.push_back({
                stable_event_id(report, player.id),
                state.turn,
                report.observedTurn,
                player.id,
                event_kind(report.kind),
                severity,
                report.star,
                report.planet,
                report.fleet,
                report.shipDesign,
                report.productionKind,
                medium ? medium->center : object ? object->position : report.kind == PlayerReportKind::EnemyFleetDetected
                        || report.kind == PlayerReportKind::EnemyFleetLost || report.kind == PlayerReportKind::EnemyFleetReclassified
                        || report.kind == PlayerReportKind::ScientificData || report.kind == PlayerReportKind::EmissionDetected
                        || report.kind == PlayerReportKind::FleetFittingScanned
                    ? report.contactPosition : report.position,
                quantity,
                SurveyLevel::Detected,
                report.researchField,
                report.technologyLevel,
                false,
                report.deliveredMinerals,
                report.deliveredColonists,
                report.contactOwner,
                0,
                report.battle,
                report.losses,
                report.contact,
                report.sensorStatus,
                report.emission,
                aftermath,
                object,
                medium,
                VisitorProfile::Freight,
                report.terraformingHabitability,
            });
        }

        std::erase_if(player.pendingPlayerReports, [&](const PendingPlayerReport& report) {
            return report.deliveryTurn <= state.turn;
        });
    }
    std::erase_if(state.pendingFleetLossContacts, [&](const auto& contact) {
        return contact.deliveryTurn <= state.turn;
    });
    return events;
}

} // namespace suns
