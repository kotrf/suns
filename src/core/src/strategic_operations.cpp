#include "suns/orbital_habitats.hpp"
#include "suns/science_samples.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/deep_space.hpp"
#include "suns/planetary_recovery.hpp"
#include "suns/unknown_objects.hpp"
#include "suns/interstellar_medium.hpp"
#include "suns/stations.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/communications.hpp"
#include "suns/equipment.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/fleet_recycling.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

#include "flight_sensor_fields.hpp"
#include "fleet_ratings.hpp"

namespace suns {
namespace {
constexpr double epsilon = 1e-6;
bool active_electronics(const Fleet&, std::uint64_t turn);

template<class F> void components(const GameState& state, const Fleet& fleet, F visit)
{
    for (const auto& stack : fleet_ship_stacks(fleet))
        if (const auto* design = find_ship_design(state, stack.design))
            for (auto component : design->components) visit(component_spec(component), stack.count);
}

double combined_rating(const GameState& state, const Fleet& fleet, double ShipComponentSpec::*rating)
{
    const auto best = detail::best_fleet_rating(state, fleet, [rating](const ShipDesign& design) {
        double remaining = 1;
        for (auto component : design.components)
            remaining *= 1 - std::clamp(detail::component_ratings(component).*rating / 100, 0.0, 1.0);
        return 1 - remaining;
    });
    return std::min(best, 0.95);
}

template<class Visitor>
void visit_stationary_sensor_interference(const GameState& state, std::optional<PlayerId> owner, bool includeArea, Visitor visit)
{
    const auto vortex = [&](const auto& object) {
        if (object.kind == UnknownObjectKind::IonVortex)
            visit(PlayerId{0}, object.position, kIonVortexRadiusLy, [] { return kIonVortexInterference; });
    };
    if (state.mediumObserver) {
        if (const auto* player = owner ? find_player(state, *owner) : nullptr)
            for (const auto& observation : player->objectKnowledge)
                if (observation.receivedTurn && observation.receivedTurn <= state.turn
                    && observation.level >= ObjectKnowledgeLevel::Classified) vortex(observation);
    } else {
        for (const auto& object : state.unknownObjects) vortex(object);
    }
    for (const auto& station : state.orbitalStations) {
        if (owner && station.owner == *owner) continue;
        const auto* planet = find_planet(state, station.planet);
        const auto* star = planet ? find_star(state, planet->star) : nullptr;
        if (!star) continue;
        if (includeArea && !state.mediumObserver && station_area_jammer_active(station))
            visit(station.owner, star->position, kAreaJammerRangeLy, [] { return kAreaJammerSensorReduction; });
        visit(station.owner, star->position, 30.0, [&] {
            double remaining = 1;
            for (const auto component : station.components)
                remaining *= 1 - detail::component_ratings(component).jammingPercent / 100;
            return 1 - remaining;
        });
    }
}

template<class Visitor>
void visit_fleet_sensor_interference(const GameState& state, const Fleet& fleet, std::uint64_t turn, bool includeArea, Visitor visit)
{
    if (!active_electronics(fleet, turn)) return;
    if (includeArea && !state.mediumObserver)
        visit(fleet.position, kAreaJammerRangeLy, [&] {
            return fleet_area_jammer_active(state, fleet, turn) ? kAreaJammerSensorReduction : 0.0;
        });
    // Ordinary interference needs a fitted jammer. Avoid deriving both
    // scanner ranges of every unrelated ship for every receiving radio.
    const double strength = combined_rating(state, fleet, &ShipComponentSpec::jammingPercent);
    if (strength > 0)
        visit(fleet.position, std::max(30.0, fleet_sensor_range(state, fleet)), [strength] { return strength; });
}

template<class Visitor>
void visit_sensor_interference(const GameState& state, PlayerId owner, std::uint64_t turn, bool includeArea, Visitor visit)
{
    visit_stationary_sensor_interference(state, owner, includeArea, [&](PlayerId, Position center, double radius, auto strength) {
        visit(center, radius, strength);
    });
    for (const auto& fleet : state.fleets)
        if (fleet.owner != owner) visit_fleet_sensor_interference(state, fleet, turn, includeArea, visit);
}

double interference_strength(const GameState& state, PlayerId owner, Position position, std::uint64_t turn, bool includeArea)
{
    double strength = 0;
    visit_sensor_interference(state, owner, turn, includeArea, [&](Position center, double radius, auto field_strength) {
        if (distance_between(position, center) <= radius) strength = std::max(strength, field_strength());
    });
    return std::min(0.75, strength);
}

bool has_area_jammer(std::span<const ShipComponentType> components)
{
    return std::find(components.begin(), components.end(), ShipComponentType::AreaJammer) != components.end();
}

std::optional<double> entry_fraction(Position start, Position end, Position center, double radius)
{
    if (distance_between(start, center) <= radius + epsilon) return 0;
    const double dx = end.x - start.x, dy = end.y - start.y;
    const double px = start.x - center.x, py = start.y - center.y;
    const double a = dx*dx + dy*dy;
    if (a <= epsilon*epsilon) return {};
    const double b = 2*(px*dx + py*dy), c = px*px + py*py - radius*radius;
    const double discriminant = b*b - 4*a*c;
    if (discriminant < 0) return {};
    const double t = (-b - std::sqrt(discriminant))/(2*a);
    return t >= -epsilon && t <= 1 + epsilon
        ? std::optional<double>{std::clamp(t, 0.0, 1.0)} : std::nullopt;
}

void stage_intel(GameState& state, Player& player, StrategicIntel intel, Position source,FleetId observer=0)
{
    intel.deliveryTurn = fleet_report_delivery_turn(state,player.id,source,intel.observedTurn,observer);
    intel.transmissionFleet = held_report_source(state,player.id,source,intel.observedTurn,observer);
    const auto similar = [&](const StrategicIntel& old) {
        return old.type == intel.type && old.id == intel.id && old.observedTurn == intel.observedTurn;
    };
    if (std::any_of(player.strategicIntel.begin(), player.strategicIntel.end(), similar)) return;
    auto old = std::find_if(player.pendingStrategicIntel.begin(), player.pendingStrategicIntel.end(), similar);
    if (old == player.pendingStrategicIntel.end()) player.pendingStrategicIntel.push_back(intel);
    else if (intel.deliveryTurn < old->deliveryTurn) *old = intel;
    else return;
    if(intel.deliveryTurn!=kAwaitingTransmission) record_report_transmission(state,player.id,source,intel.observedTurn,observer);
}

bool science_once(GameState& state, Fleet& fleet, std::uint64_t key,
    Position target, StarId star, ResearchField field, std::uint32_t points, std::uint64_t turn)
{
    auto p = std::find_if(state.players.begin(), state.players.end(), [&](const auto& p) { return p.id == fleet.owner; });
    if (p == state.players.end() || std::any_of(p->fieldScience.begin(), p->fieldScience.end(),
        [&](const auto& r) { return r.key == key; })) return false;
    const auto delivery = dispatch_report_delivery_turn(state,p->id,fleet.position,turn,fleet.id);
    p->fieldScience.push_back({key, delivery, held_report_source(state,p->id,fleet.position,turn,fleet.id)});
    queue_player_report(state, p->id, PlayerReportKind::ScientificData, fleet.position,
        turn, star, 0, fleet.id, 0, ProductionKind::Research, points, field, 0, {}, 0, target);
    p->pendingPlayerReports.back().scientificDataId=scientific_data_id(p->pendingPlayerReports.back(),p->id,key);
    return true;
}

std::vector<FleetId> sorted_fleets(const GameState& state)
{
    std::vector<FleetId> ids;
    for (const auto& f : state.fleets) ids.push_back(f.id);
    std::sort(ids.begin(), ids.end());
    return ids;
}
Fleet* fleet_by_id(GameState& state, FleetId id)
{
    auto f = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const auto& f) { return f.id == id; });
    return f == state.fleets.end() ? nullptr : &*f;
}
}

bool collect_field_science_once(GameState& state,Fleet& fleet,std::uint64_t key,Position target,StarId star,
    ResearchField field,std::uint32_t points,std::uint64_t turn)
{ return science_once(state,fleet,key,target,star,field,points,turn); }

double minefield_radius(const Minefield& field) { return std::sqrt(std::max(0.0, field.mines)); }
std::uint8_t minefield_safe_warp(std::uint8_t kind) { return kind == 1 ? 6 : kind == 2 ? 5 : 4; }

double ship_design_cloak_fraction(const ShipDesign& design)
{
    double remaining = 1;
    for (const auto component : design.components)
        remaining *= 1 - std::clamp(detail::component_ratings(component).cloakPercent / 100, 0.0, 1.0);
    return std::min(0.95, 1 - remaining);
}

double fleet_cloak_fraction(const GameState& state, const Fleet& fleet)
{
    // The most visible stack reveals the group. Identical ships do not multiply cloak strength.
    double cloak = 0.95;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        const auto* design = find_ship_design(state, stack.design);
        cloak = std::min(cloak, design ? ship_design_cloak_fraction(*design) : 0.0);
    }
    return cloak;
}
double fleet_tachyon_fraction(const GameState& state, const Fleet& fleet)
{ return combined_rating(state, fleet, &ShipComponentSpec::tachyonPercent); }

double sensor_interference(const GameState& state,PlayerId owner,Position position,std::uint64_t turn)
{
    if (!turn) turn = state.turn;
    const auto strength = interference_strength(state, owner, position, turn, true);
    if (state.mediumObserver && fast_communication_jammed_at(state, owner, position, turn))
        return std::max(strength, kAreaJammerSensorReduction);
    return strength;
}

double fleet_sensor_interference_factor(const GameState& state, const Fleet& fleet)
{
    if (fleet.damagePercent >= 100 || (fleet.outpost != OutpostKind::None && !outpost_online(fleet)))
        return 1.0;
    const auto mitigation = detail::best_fleet_rating(state, fleet, [](const ShipDesign& design) {
        return std::find(design.components.begin(), design.components.end(), ShipComponentType::CountermeasureArray)
            != design.components.end() ? 0.5 : 0.0;
    });
    return 1.0 - mitigation;
}

double sensor_interference(const GameState& state, const Fleet& receiver, std::uint64_t turn)
{
    const auto interference = sensor_interference(state, receiver.owner, receiver.position, turn);
    return interference > 0 ? interference * fleet_sensor_interference_factor(state, receiver) : 0.0;
}

bool fleet_has_area_jammer(const GameState& state, const Fleet& fleet)
{
    const auto fitted = [&](ShipDesignId id) {
        const auto* design = find_ship_design(state, id);
        return design && has_area_jammer(design->components);
    };
    if (fleet.ships.empty()) return fitted(fleet.design);
    return std::any_of(fleet.ships.begin(), fleet.ships.end(), [&](const auto& stack) {
        return stack.count && fitted(stack.design);
    });
}

bool fleet_area_jammer_active(const GameState& state, const Fleet& fleet, std::uint64_t turn)
{
    return fleet.damagePercent < 100 && active_electronics(fleet, turn)
        && (fleet.outpost == OutpostKind::None || outpost_online(fleet)) && fleet_has_area_jammer(state, fleet);
}

bool station_area_jammer_active(const OrbitalStation& station)
{
    return station.damagePercent < 100 && has_area_jammer(station.components);
}

std::vector<Position> hostile_area_jammers(const GameState& state, PlayerId owner, std::uint64_t turn)
{
    std::vector<Position> positions;
    if (state.mediumObserver) return positions;
    if (std::any_of(state.shipDesigns.begin(), state.shipDesigns.end(), [](const auto& design) {
            return has_area_jammer(design.components);
        })) {
        for (const auto& fleet : state.fleets)
            if (fleet.owner != owner && fleet_area_jammer_active(state, fleet, turn)) positions.push_back(fleet.position);
    }
    for (const auto& station : state.orbitalStations) {
        if (station.owner == owner || !station_area_jammer_active(station)) continue;
        const auto* planet = find_planet(state, station.planet);
        if (const auto* star = planet ? find_star(state, planet->star) : nullptr) positions.push_back(star->position);
    }
    return positions;
}

namespace {

void append_fleet_sensor_fields(const GameState& state, const Fleet& fleet, std::uint64_t turn,
    detail::FlightSensorFields& snapshot)
{
    visit_fleet_sensor_interference(state, fleet, turn, true, [&](Position center, double radius, auto strength) {
        const auto value = strength();
        if (value > 0) snapshot.fields.push_back({fleet.owner, center, radius, value});
    });
}

template<class Visit>
void visit_flight_sensor_fields(const detail::FlightSensorFields& snapshot, PlayerId owner, Visit visit)
{
    for (const auto& field : snapshot.fields)
        if (!field.owner || field.owner != owner)
            visit(field.center, field.radius, [&] { return field.strength; });
}

template<class Visit, class StrengthAt>
std::vector<SensorInterferenceSpan> interference_spans(Position start, Position end, Visit visit, StrengthAt strengthAt)
{
    const auto dx = end.x - start.x, dy = end.y - start.y;
    const auto lengthSquared = dx * dx + dy * dy;
    if (lengthSquared == 0) return {{0, 1, strengthAt(start)}};
    std::vector<SensorInterferenceSpan> fields;
    std::vector<double> cuts{0, 1};
    visit([&](Position center, double radius, auto field_strength) {
        const auto x = center.x - start.x, y = center.y - start.y;
        const auto cross = x * dy - y * dx;
        const auto reachSquared = radius * radius - cross * cross / lengthSquared;
        if (reachSquared < 0) return;
        const auto centerTime = (x * dx + y * dy) / lengthSquared;
        const auto halfTime = std::sqrt(reachSquared / lengthSquared);
        const auto begin = std::max(0.0, centerTime - halfTime), end = std::min(1.0, centerTime + halfTime);
        if (begin > end) return;
        const auto strength = std::min(0.75, field_strength());
        if (strength <= 0) return;
        fields.push_back({begin, end, strength});
        cuts.push_back(begin);
        cuts.push_back(end);
    });
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    std::vector<SensorInterferenceSpan> spans;
    for (std::size_t i = 1; i < cuts.size(); ++i) {
        const auto begin = cuts[i - 1], end = cuts[i];
        double strength = 0;
        // A field that only touches the flight at a cut affects the boundary point only.
        for (const auto& field : fields)
            if (field.begin < end && field.end > begin) strength = std::max(strength, field.strength);
        spans.push_back({begin, end, strength});
    }
    return spans;
}

} // namespace

detail::FlightSensorFields detail::stationary_flight_sensor_fields(const GameState& state, std::uint64_t turn)
{
    FlightSensorFields snapshot;
    visit_stationary_sensor_interference(state, std::nullopt, true,
        [&](PlayerId owner, Position center, double radius, auto strength) {
            const auto value = strength();
            if (value > 0) snapshot.fields.push_back({owner, center, radius, value});
        });
    // Arrivals can change the fuel reserve of any deployed outpost. Record
    // offline outposts too so a later refuel cannot add an earlier field.
    for (const auto& fleet : state.fleets)
        if (fleet.outpost != OutpostKind::None) record_fleet_sensor_fields(state, fleet, turn, snapshot);
    return snapshot;
}

void detail::record_fleet_sensor_fields(
    const GameState& state, const Fleet& fleet, std::uint64_t turn, FlightSensorFields& snapshot)
{
    if (snapshot.recordedFleets.insert(fleet.id).second) append_fleet_sensor_fields(state, fleet, turn, snapshot);
}

void detail::finish_flight_sensor_fields(const GameState& state, std::uint64_t turn, FlightSensorFields& snapshot)
{
    for (const auto& fleet : state.fleets)
        if (!snapshot.recordedFleets.contains(fleet.id)) append_fleet_sensor_fields(state, fleet, turn, snapshot);
}

double detail::flight_sensor_interference(const FlightSensorFields& snapshot, PlayerId owner, Position position)
{
    double strength = 0;
    visit_flight_sensor_fields(snapshot, owner, [&](Position center, double radius, auto field_strength) {
        if (distance_between(position, center) <= radius) strength = std::max(strength, field_strength());
    });
    return std::min(0.75, strength);
}

std::vector<SensorInterferenceSpan> detail::flight_sensor_interference_spans(
    const FlightSensorFields& snapshot, PlayerId owner, Position start, Position end)
{
    return interference_spans(start, end,
        [&](auto visit) { visit_flight_sensor_fields(snapshot, owner, visit); },
        [&](Position position) { return flight_sensor_interference(snapshot, owner, position); });
}

std::vector<SensorInterferenceSpan> sensor_interference_spans(
    const GameState& state, PlayerId owner, Position start, Position end, std::uint64_t turn)
{
    return interference_spans(start, end,
        [&](auto visit) { visit_sensor_interference(state, owner, turn, true, visit); },
        [&](Position position) { return sensor_interference(state, owner, position, turn); });
}

double strategic_sensor_range(const GameState& state,const Fleet& detector,std::uint64_t turn)
{
    if(!turn) turn=state.turn;
    if(!fleet_active_sensors(detector,turn)) return 0;
    return fleet_sensor_range(state,detector)*(1-sensor_interference(state,detector,turn))
        *medium_active_sensor_factor(state,detector.position);
}

double fleet_detection_range(const GameState& state, const Fleet& target, double range, double tachyon, bool passive,
    std::uint64_t turn)
{
    const double cloak = fleet_cloak_fraction(state, target) * (1 - tachyon);
    double reflected = range * (1 - cloak);
    if (passive) {
        // Mass includes the fitted equipment and cargo. Sublinear scaling
        // keeps even heavy fleets below the ordinary active scanner range.
        const double massFactor = std::clamp(std::pow(fleet_gross_mass(state, target) / 100, 0.2), 0.60, 2.0);
        const auto observedTurn = turn ? turn : state.turn;
        double motion = 0.5;
        const auto flight = target.flightSignature;
        if (flight.warp && target.lastMovedTurn == observedTurn) {
            motion += 0.14 * flight.warp;
            if (flight.warp <= flight.freeWarp) motion *= 0.8;
        }
        reflected *= 0.25 * massFactor * motion;
    }
    return reflected;
}
bool colony_detects_fleet(const GameState& state, const Planet& colony, const Fleet& target,std::uint64_t turn)
{
    if(!turn) turn=state.turn;
    const auto* star = find_star(state, colony.star);
    return total_colony_population(colony) && colony.radar!=PlanetaryRadarLevel::None && star && distance_between(star->position, target.position)
        <= fleet_detection_range(state, target, planetary_radar_range(colony.radar)*(1-sensor_interference(state,colony.owner,star->position,turn))
            *medium_active_sensor_factor(state,star->position)*medium_active_path_factor(state,star->position,target.position)) + epsilon;
}
bool detector_detects_fleet(const GameState& state, const Fleet& detector, const Fleet& target,std::uint64_t turn)
{
    if(!turn) turn=state.turn;
    const bool passive = !fleet_active_sensors(detector,turn);
    const double range = passive ? fleet_sensor_range(state, detector)*(1-sensor_interference(state,detector,turn)) : strategic_sensor_range(state, detector,turn);
    return fleet_has_scanner(state, detector) && distance_between(detector.position, target.position)
        <= fleet_detection_range(state, target, range*(passive?1:medium_active_path_factor(state,detector.position,target.position)),
            fleet_tachyon_fraction(state, detector), passive, turn) + epsilon;
}

std::string fleet_task_name(FleetTask task)
{
    switch (task) {
    case FleetTask::None: return "Idle";
    case FleetTask::RemoteMining: return "Remote mining";
    case FleetTask::Bombardment: return "Bombard enemy colony";
    case FleetTask::LayMines: return "Lay minefields";
    case FleetTask::SweepMines: return "Sweep hostile mines";
    case FleetTask::FieldResearch: return "Field research";
    case FleetTask::Salvage: return "Recover wreckage";
    case FleetTask::DeployOutpost: return "Deploy deep-space outpost";
    case FleetTask::RecoverSample: return "Recover scientific specimen";
    }
    return "Unknown task";
}
bool fleet_task_equipment_available(const GameState& state, const Fleet& fleet, FleetTask task)
{
    if (task == FleetTask::None) return true;
    if (fleet.damagePercent >= 100 || fleet.outpost != OutpostKind::None) return false;
    if (task == FleetTask::DeployOutpost) return fleet.colonists == 0
        && fleet_construction_kit(state, fleet) != OutpostKind::None;
    if (task == FleetTask::RemoteMining) return fleet_can_remote_mine(state, fleet);
    bool bombs = false, miners = false, beams = false;
    components(state, fleet, [&](const auto& s, auto) {
        bombs |= s.kind == ShipComponentKind::Bomb;
        miners |= s.minesPerYear > 0;
        beams |= s.kind == ShipComponentKind::BeamWeapon && s.weaponPower > 0;
    });
    switch (task) {
    case FleetTask::Bombardment: return bombs;
    case FleetTask::LayMines: return miners;
    case FleetTask::SweepMines: return beams;
    case FleetTask::FieldResearch: return fleet_has_scanner(state, fleet);
    case FleetTask::Salvage: return fleet_has_scanner(state, fleet) && fleet_cargo_capacity(state, fleet) > 0;
    case FleetTask::RecoverSample: return fleet_has_scanner(state, fleet) && fleet_cargo_capacity(state, fleet) >= kScienceSampleMass;
    default: return false;
    }
}

bool strategic_task_available(const GameState& state, const Fleet& fleet, FleetTask task)
{
    return task == FleetTask::None || (!fleet.destination && !fleet.targetFleet
        && fleet.waypointQueue.empty() && fleet_task_equipment_available(state, fleet, task)
        && (task != FleetTask::DeployOutpost || outpost_deployment_error(state, fleet, fleet.position).empty()));
}

std::string fleet_work_order_error(const GameState& state, const Fleet& fleet, Position destination,
    FleetArrivalActionKind action)
{
    return fleet_work_order_error(state, fleet, destination, FleetArrivalAction{action});
}

std::string fleet_work_order_error(const GameState& state, const Fleet& fleet, Position destination,
    const FleetArrivalAction& intent)
{
    const auto action = intent.kind;
    const auto task = arrival_work_task(action);
    if (action == FleetArrivalActionKind::ScrapFleet && fleet.outpost != OutpostKind::None)
        return "Use the installation's decommission controls before Scrap Fleet.";
    if (action == FleetArrivalActionKind::BroadcastDecoy && !decoy_probe_available(state, fleet))
        return "Broadcast Decoy requires a lone Survey Probe with a Decoy Transmitter.";
    if (action == FleetArrivalActionKind::ScanOnce && !fleet_has_scanner(state, fleet))
        return "Scan once requires a fitted scanner.";
    if (action == FleetArrivalActionKind::DeployOutpost) return outpost_deployment_error(state, fleet, destination);
    if (!task) return {};
    if (!fleet_task_equipment_available(state, fleet, *task)) {
        switch (*task) {
        case FleetTask::LayMines: return "Lay minefields requires fitted mine-laying equipment.";
        case FleetTask::SweepMines: return "Sweeping requires fitted beam weapons.";
        case FleetTask::Bombardment: return "Bombardment requires fitted bombs.";
        case FleetTask::FieldResearch: return "Field research requires a scanner.";
        case FleetTask::Salvage: return "Wreck recovery requires a scanner and cargo capacity.";
        case FleetTask::RemoteMining: return "Remote Mining requires a mining fleet.";
        default: return "The fleet cannot perform this work.";
        }
    }
    const auto star = std::find_if(state.stars.begin(), state.stars.end(),
        [&](const auto& s) { return same_position(s.position, destination); });
    const auto* player = find_player(state, fleet.owner);
    if (*task == FleetTask::Bombardment) {
        const auto* planet = star != state.stars.end() ? find_planet_at_star(state, star->id) : nullptr;
        const auto owner = planet ? known_planet_owner(state, fleet.owner, planet->id) : std::nullopt;
        if (!owner || *owner == 0 || *owner == fleet.owner)
            return "Bombardment requires a known enemy colony at the waypoint.";
    }
    if (*task == FleetTask::FieldResearch && star == state.stars.end()) {
        const bool wormhole = player && std::any_of(player->wormholeKnowledge.begin(), player->wormholeKnowledge.end(),
            [&](const auto& end) { return !end.collapsed && distance_between(end.lastPosition, destination) <= 10 + epsilon; });
        const bool object=player && std::any_of(player->objectKnowledge.begin(),player->objectKnowledge.end(),
            [&](const auto& x) {
                return !object_observation_expired(x, state.turn)
                    && (distance_between(x.position, destination) + x.uncertainty <= object_study_radius(state, fleet) + 1e-6
                        || object_course_contains(x, destination));
            });
        if (!wormhole && !object) return "Field research needs a system, reported wormhole within 10 ly, or an object area within the fitted study radius (up to 20 ly). Classify uncertain areas or fit stronger scanners.";
    }
    if (*task == FleetTask::RecoverSample) {
        const auto target = intent.recoveryTarget ? intent.recoveryTarget
            : science_recovery_target(state, fleet.owner, destination);
        if (!target || target > 0x7fffffffU || !sample_observation_received(state, fleet.owner, target))
            return "Specimen recovery requires a received completed study of the selected object and 5 kt of cargo capacity.";
    }
    if (*task == FleetTask::Salvage) {
        const bool wreck = player && std::any_of(player->strategicIntel.begin(), player->strategicIntel.end(),
            [&](const auto& object) { return object.type == StrategicObjectKind::Wreck && object.deliveryTurn <= state.turn
                && distance_between(object.position, destination) <= 10 + epsilon; });
        if (!wreck) return "Wreck recovery requires reported wreckage within 10 ly of the waypoint.";
    }
    return {};
}

void resolve_bombardments(GameState& state, std::uint64_t turn)
{
    for (const auto id : sorted_fleets(state)) {
        auto* f = fleet_by_id(state, id);
        if (!f || f->task != FleetTask::Bombardment || !strategic_task_available(state, *f, f->task)) continue;
        for (auto& planet : state.planets) {
            const auto* star = find_star(state, planet.star);
            if (!planet.owner || planet.owner == f->owner || !star || !same_position(star->position, f->position)) continue;
            const auto* station=find_orbital_station_at_planet(state,planet.id);
            if(station && station->owner!=f->owner && station_has_weapons(*station)) continue;
            const auto defender = planet.owner;
            const auto population = planet.population;
            double survival = 1, minimum = 0, installations = 0, reverting = 0, contamination = 0;
            components(state, *f, [&](const auto& s, auto count) {
                if (s.kind != ShipComponentKind::Bomb) return;
                if (s.unterraformingBomb) { reverting += count; return; }
                const double coverage = s.smartBomb ? std::clamp(double(population)/2'500'000, 0.1, 1.0) : 1;
                survival *= std::pow(1 - std::clamp(s.bombPopulationPercent*coverage/100, 0.0, 1.0), count);
                minimum += double(s.bombMinimumKills)*count;
                installations += double(s.bombInstallations)*count;
                contamination += double(s.bombContamination)*count;
            });
            const auto coverage=colony_defense_coverage(planet);
            const auto killed = std::uint64_t(std::min(double(population), std::floor(std::max(minimum, std::floor(population*(1-survival)))*(1-coverage))));
            installations=std::floor(installations*(1-coverage/2));
            const auto previousContamination=planet.warDamage.contamination;
            planet.warDamage.contamination=std::uint8_t(std::min(100.0,previousContamination+std::ceil(contamination*(1-coverage))));
            const bool contaminated=planet.warDamage.contamination!=previousContamination;
            planet.observedHabitability.reset();
            planet.population -= killed;
            auto removed = std::uint32_t(std::min({installations,
                double(planet.industry) + planet.mines + planet.defenses
                    + (planet.radar != PlanetaryRadarLevel::None ? 1.0 : 0.0),
                double(std::numeric_limits<std::uint32_t>::max())}));
            // A scanner is physical infrastructure, not an immortal free
            // sensing perk. Installation hits can knock out one radar tier.
            const bool radarHit = removed > 0 && planet.radar != PlanetaryRadarLevel::None;
            if (radarHit) {
                planet.radar = planet.radar == PlanetaryRadarLevel::Full
                    ? PlanetaryRadarLevel::Local : PlanetaryRadarLevel::None;
                --removed;
            }
            const auto defenses=std::min(std::uint32_t(planet.defenses), (removed+2)/3);
            planet.defenses-=defenses; removed-=defenses;
            auto factories = std::min(planet.industry, removed/2 + removed%2);
            const auto mines = std::min(planet.mines,removed-factories);
            factories += std::min(planet.industry-factories,removed-factories-mines);
            removed = factories + mines + defenses + (radarHit ? 1U : 0U);
            planet.industry -= factories; planet.mines -= mines;
            planet.advancedFactories = std::min(planet.advancedFactories, planet.industry);
            planet.advancedMines = std::min(planet.advancedMines, planet.mines);
            planet.warDamage.factoriesDestroyed+=factories;
            planet.warDamage.minesDestroyed+=mines;
            if(killed || removed || reverting || contaminated) planet.warDamage.lastBombardmentTurn=turn;
            if (reverting > 0 && planet.naturalEnvironment) {
                auto restore = [&](std::uint8_t& current, std::uint8_t natural) {
                    const int step = int(std::min(reverting, 100.0));
                    current = std::uint8_t(current < natural ? std::min(int(natural), current+step)
                        : std::max(int(natural), current-step));
                };
                restore(planet.environment.temperature, planet.naturalEnvironment->temperature);
                restore(planet.environment.gravity, planet.naturalEnvironment->gravity);
                restore(planet.environment.radiation, planet.naturalEnvironment->radiation);
            }
            if (!killed && !removed && !reverting && !contaminated) continue;
            for (auto recipient : {f->owner, defender}) {
                queue_player_report(state, recipient, PlayerReportKind::Bombardment, star->position,
                    turn, star->id, planet.id, f->id, 0,
                    ProductionKind::ColonyShip, removed, ResearchField::Weapons, 0, {}, killed, {}, 0,
                    OperationalLossReport{OperationalLossKind::Bombardment,
                        recipient == defender ? killed : 0, recipient == defender ? 0 : killed,
                        recipient == defender ? removed : 0, recipient == defender ? 0 : removed});
                if(auto player=std::find_if(state.players.begin(),state.players.end(),[&](const auto& p){return p.id==recipient;}); player!=state.players.end())
                    player->pendingPlayerReports.back().aftermath=observe_planet_aftermath(planet,recipient==defender,turn);
            }
            if (!total_colony_population(planet)) {
                queue_player_report(state, defender, PlayerReportKind::ColonyLost, star->position, turn, star->id, planet.id);
                planet.nativeOrbit = {}; // Empty-colony cleanup also removes the housing link.
                planet.owner = 0;
                planet.radar = PlanetaryRadarLevel::None;
                planet.homeworld = false;
                planet.productionQueue.clear();
                std::erase_if(state.orbitalStations, [&](const auto& s) { return s.planet == planet.id; });
            }
        }
    }
}

void advance_minefields(GameState& state)
{
    for (auto& field : state.minefields) field.mines *= 0.95;
    std::erase_if(state.minefields, [](const auto& f) { return f.mines < 1; });
}

Position minefield_navigation_endpoint(const GameState& state, const Fleet& fleet, Position end)
{
    double earliest = 1;
    for (const auto& field : state.minefields) {
        if (field.owner == fleet.owner || fleet.warp <= minefield_safe_warp(field.kind)) continue;
        const auto entry = entry_fraction(fleet.position,end,field.position,minefield_radius(field));
        if (entry) earliest = std::min(earliest,*entry);
    }
    return {fleet.position.x + earliest*(end.x-fleet.position.x), fleet.position.y + earliest*(end.y-fleet.position.y)};
}

bool apply_minefield_crossing(GameState& state, Fleet& fleet, Position start, Position& end,
    std::span<const Minefield> navigationFields)
{
    Minefield* first = nullptr;
    double fraction = 2;
    const auto fields = navigationFields.empty() ? std::span<const Minefield>{state.minefields} : navigationFields;
    for (const auto& field : fields) {
        if (field.owner == fleet.owner || fleet.warp <= minefield_safe_warp(field.kind)) continue;
        const auto entry = entry_fraction(start, end, field.position, minefield_radius(field));
        if (entry && (*entry < fraction || (*entry == fraction && first && field.id < first->id))) {
            const auto physical = std::find_if(state.minefields.begin(), state.minefields.end(),
                [&](const auto& f) { return f.id == field.id; });
            if (physical != state.minefields.end()) { fraction = *entry; first = &*physical; }
        }
    }
    if (!first) return false;
    end = {start.x + fraction*(end.x-start.x), start.y + fraction*(end.y-start.y)};
    const auto source = end;
    double armor = 0;
    for (const auto& s : fleet_ship_stacks(fleet))
        if (const auto* d = find_ship_design(state, s.design)) armor += std::max(1.0, ship_design_armor(*d))*s.count;
    const double consumed = std::min(first->mines, first->kind == 1 ? 100.0 : 50.0);
    first->mines -= consumed;
    if (first->kind != 2) fleet.damagePercent = std::min(100.0,
        fleet.damagePercent + 100*consumed*(first->kind == 1 ? 12 : 4)/std::max(1.0, armor));
    const auto delivery = dispatch_report_delivery_turn(state,fleet.owner,source,state.turn+1,fleet.id);
    if (fleet.damagePercent >= 100 && delivery > state.turn + 1) {
        auto contact = fleet_player_view(state, fleet);
        contact.telemetryInTransit = fleet.telemetryInTransit;
        state.pendingFleetLossContacts.push_back({std::move(contact), delivery});
    }
    queue_player_report(state, fleet.owner, PlayerReportKind::MineStrike, source, state.turn+1,
        0, 0, fleet.id, 0, ProductionKind::ColonyShip, std::uint32_t(first->kind), ResearchField::Weapons,
        0, {}, std::uint64_t(std::round(fleet.damagePercent)), {}, 0,
        OperationalLossReport{OperationalLossKind::Mines,
            fleet.damagePercent >= 100 ? fleet.colonists : 0, 0, 0, 0,
            fleet.damagePercent >= 100 ? fleet_ship_count(fleet) : 0});
    fleet.destination.reset(); fleet.arrivalAction.reset(); fleet.waypointQueue.clear();
    fleet.targetFleet = 0; fleet.repeatOrders = false; fleet.routeTemplate.clear(); fleet.task = FleetTask::None;
    for (auto& p : state.players) if (p.id == fleet.owner)
        stage_intel(state, p, {first->id, StrategicObjectKind::Minefield, first->position,
            minefield_radius(*first), first->owner, state.turn+1, 0, first->mines, first->kind}, source);
    return true;
}

void run_strategic_tasks(GameState& state, std::uint64_t turn)
{
    std::erase_if(state.wrecks, [&](const auto& w) { return w.expiresTurn <= turn; });
    for (const auto id : sorted_fleets(state)) {
        auto* fleet = fleet_by_id(state, id);
        if (!fleet || !strategic_task_available(state, *fleet, fleet->task)) continue;
        if (fleet->task == FleetTask::LayMines) {
            std::array<double,3> rates{};
            components(state, *fleet, [&](const auto& s, auto count) {
                if (s.mineFieldKind < 3) rates[s.mineFieldKind] += s.minesPerYear*count;
            });
            for (std::uint8_t kind = 0; kind < 3; ++kind) if (rates[kind] > 0) {
                auto field = std::find_if(state.minefields.begin(), state.minefields.end(), [&](const auto& f) {
                    return f.owner == fleet->owner && f.kind == kind && same_position(f.position, fleet->position);
                });
                if (field == state.minefields.end()) state.minefields.push_back({state.nextMinefieldId++, fleet->owner,
                    fleet->position, std::min(rates[kind], 1e8), kind});
                else field->mines = std::min(1e8, field->mines + rates[kind]);
                auto created = std::find_if(state.minefields.begin(), state.minefields.end(), [&](const auto& f) {
                    return f.owner == fleet->owner && f.kind == kind && same_position(f.position,fleet->position);
                });
                for (auto& p : state.players) if (p.id == fleet->owner)
                    stage_intel(state,p,{created->id,StrategicObjectKind::Minefield,created->position,
                        minefield_radius(*created),created->owner,turn,0,created->mines,kind},fleet->position);
            }
        } else if (fleet->task == FleetTask::SweepMines) {
            double strength = 0;
            components(state, *fleet, [&](const auto& s, auto count) {
                if (s.kind == ShipComponentKind::BeamWeapon) strength += s.weaponPower*count;
            });
            for (auto& field : state.minefields) if (field.owner != fleet->owner
                && distance_between(field.position, fleet->position) <= minefield_radius(field) + 10)
                field.mines = std::max(0.0, field.mines - strength*(field.kind == 1 ? 0.5 : 2));
        } else if (fleet->task == FleetTask::FieldResearch && fleet_active_sensors(*fleet,turn)) {
            for (const auto& star : state.stars) if (same_position(star.position, fleet->position)) {
                const auto* planet = find_planet_at_star(state, star.id);
                // Explicit, finite objectives: stellar observation and a deep planetary survey.
                science_once(state, *fleet, (1ULL<<32)|star.id, star.position, star.id,
                    ResearchField::Energy, 12, turn);
                if (survey_level(state, fleet->owner, star.id) >= SurveyLevel::GeologicalSurvey)
                    science_once(state, *fleet, (2ULL<<32)|star.id, star.position, star.id,
                        ResearchField::Biology, planet && planet->precursorArtifacts.present ? 32 : 12, turn);
            }
            for (const auto& wh : state.wormholes) for (const auto& end : wh.endpoints)
                if (distance_between(end.position, fleet->position) <= 10)
                    science_once(state, *fleet, (3ULL<<32)|end.id, end.position, 0, ResearchField::Propulsion, 24, turn);
            research_unknown_objects(state,*fleet,turn);
        } else if (fleet->task == FleetTask::RecoverSample) {
            recover_science_samples(state, *fleet, turn);
        } else if (fleet->task == FleetTask::Salvage) {
            const auto wreck = std::min_element(state.wrecks.begin(), state.wrecks.end(), [&](const auto& a, const auto& b) {
                const double da = distance_between(a.position, fleet->position), db = distance_between(b.position, fleet->position);
                return da != db ? da < db : a.id < b.id;
            });
            if (wreck == state.wrecks.end() || distance_between(wreck->position, fleet->position) > 10) continue;
            const auto* owner = find_player(state, fleet->owner);
            if (!owner) continue;
            const auto stock = wreck->minerals.ironium + wreck->minerals.boranium + wreck->minerals.germanium;
            if (stock > 0) {
                const auto free = std::max(0.0, fleet_cargo_capacity(state, *fleet) - fleet_cargo_used(state, *fleet));
                const auto fraction = std::min(1.0, free / stock);
                const auto collect = [&](double& aboard, double& remaining) {
                    const auto taken = remaining * fraction;
                    aboard += taken; remaining = std::max(0.0, remaining - taken);
                };
                collect(fleet->minerals.ironium, wreck->minerals.ironium);
                collect(fleet->minerals.boranium, wreck->minerals.boranium);
                collect(fleet->minerals.germanium, wreck->minerals.germanium);
                if (fraction == 1.0) state.wrecks.erase(wreck);
                continue; // Material salvage never becomes a science reward.
            }
            std::size_t field = 0; int novelty = 0;
            for (std::size_t i = 0; i < kResearchFieldCount; ++i) {
                const int gap = int(wreck->technology[i]) - owner->technology.levels[i];
                if (gap > novelty) { novelty = gap; field = i; }
            }
            // Ordinary or obsolete wreckage never becomes a repeatable technology farm.
            if (novelty > 0) science_once(state, *fleet, (4ULL<<32)|wreck->id, wreck->position, 0,
                ResearchField(field), std::uint32_t(std::min(96, novelty*12)), turn);
            state.wrecks.erase(wreck);
        }
    }
    std::erase_if(state.minefields, [](const auto& f) { return f.mines < 1; });
}

bool electronics_program_valid(const ElectronicsProgram& e)
{
    return e.mode<=EmissionMode::RadioSilence
        && ((e.mode==EmissionMode::RadioSilence)==bool(e.resumeTurn))
        && (!e.deception || e.mode==EmissionMode::Standard)
        && (e.mode==EmissionMode::RadioSilence || (!e.burstInterval && !e.firstBurstTurn && !e.activeBurst
            && !e.wakeOnArrival && !e.wakeOnContactOrCombat))
        && ((e.burstInterval!=0)==bool(e.firstBurstTurn)) && e.burstInterval<=100
        && (!e.activeBurst || e.burstInterval) && (!e.firstBurstTurn || e.firstBurstTurn<=e.resumeTurn);
}
bool burst_window(const ElectronicsProgram& e,std::uint64_t turn)
{ return e.mode==EmissionMode::RadioSilence && e.burstInterval && turn>=e.firstBurstTurn && (turn-e.firstBurstTurn)%e.burstInterval==0; }
namespace {
bool active_electronics(const Fleet& f, std::uint64_t turn)
{ return f.electronics.mode==EmissionMode::Standard || (f.electronics.activeBurst && burst_window(f.electronics,turn))
    || (f.electronics.resumeTurn && turn>=f.electronics.resumeTurn); }
}
bool fleet_active_sensors(const Fleet& f, std::uint64_t turn)
{
    return (f.waypointScanTurn && f.waypointScanTurn == turn) || active_electronics(f, turn);
}
std::uint64_t fleet_available_turn(const Fleet& f,std::uint64_t turn)
{
    if(f.electronics.mode==EmissionMode::Passive) return kAwaitingTransmission;
    if(f.electronics.mode!=EmissionMode::RadioSilence) return turn;
    auto next=std::max(turn,f.electronics.resumeTurn);
    if(f.electronics.burstInterval) {
        const auto first=f.electronics.firstBurstTurn;
        const std::uint64_t interval=f.electronics.burstInterval;
        const auto burst=turn<=first?first:turn+(interval-(turn-first)%interval)%interval;
        next=std::min(next,burst);
    }
    return next;
}
std::uint64_t report_transmission_turn(const GameState& state,PlayerId owner,Position position,
    std::uint64_t turn,FleetId observer)
{
    // Local ship/surface exchange uses the colony's transmitter, even when
    // the observing fleet keeps its own long-range transmitter off.
    for (const auto& p : state.planets) if (p.owner == owner && total_colony_population(p))
        if (const auto* star = find_star(state,p.star); star && same_position(star->position,position)) return turn;
    // Away from a friendly colony, an explicit observer uses its own program.
    for (const auto& f : state.fleets) if (observer && f.id == observer && f.owner == owner)
        return fleet_available_turn(f,turn);
    auto earliest = std::numeric_limits<std::uint64_t>::max();
    bool found=false;
    for (const auto& f : state.fleets) if (f.owner == owner && same_position(f.position,position)) {
        found=true;
        earliest = std::min(earliest,fleet_available_turn(f,turn));
    }
    return found ? earliest : turn;
}
std::uint32_t communication_jamming_delay(const GameState& s,PlayerId owner,Position position,std::uint64_t turn)
{
    const auto strength = interference_strength(s, owner, position, turn ? turn : s.turn, false);
    return strength > 0 ? std::uint32_t(std::ceil(std::min(2.0, strength * 2))) : 0;
}
bool fleet_transmits(const Fleet& f,std::uint64_t turn)
{
    return f.electronics.mode==EmissionMode::Standard
        || burst_window(f.electronics,turn) || (f.electronics.resumeTurn && turn>=f.electronics.resumeTurn);
}
void apply_electronics_program(Fleet& fleet, ElectronicsProgram program) { fleet.electronics = program; }
void wake_radio_after_encounter(GameState& state, Fleet& fleet, std::uint64_t turn, bool combat)
{
    const auto& program = fleet.electronics;
    if (state.mediumObserver || program.mode != EmissionMode::RadioSilence
        || !program.wakeOnContactOrCombat || turn >= program.resumeTurn) return;
    apply_electronics_program(fleet, {});
    queue_player_report(state, fleet.owner, PlayerReportKind::RadioSilenceEnded, fleet.position, turn,
        0, 0, fleet.id, fleet.design, ProductionKind::ColonyShip, combat ? 1 : 0);
}
bool submit_electronics_command(GameState& state, PlayerId player, FleetId id, ElectronicsProgram program)
{
    auto* fleet = fleet_by_id(state, id);
    if (!fleet || fleet->owner != player || !electronics_program_valid(program)) return false;
    if (program.deception && (program.mode != EmissionMode::Standard
        || combined_rating(state,*fleet,&ShipComponentSpec::jammingPercent) <= 0)) return false;
    if (program.mode == EmissionMode::RadioSilence && (program.resumeTurn <= state.turn
        || program.resumeTurn > state.turn + 100)) return false;
    if(program.firstBurstTurn && (program.firstBurstTurn<=state.turn || program.firstBurstTurn>state.turn+100)) return false;
    record_command_transmission(state,player,fleet->position,state.turn);
    auto delay = communication_delay_turns(state, player, fleet->position);
    if (!delay) { apply_electronics_program(*fleet, program); return true; }
    std::uint64_t delivery = state.turn + delay;
    fleet->pendingCommands.push_back({state.turn, delivery, {}, {}, program});
    return true;
}

void observe_strategic_objects(GameState& state, std::uint64_t turn, FleetId onlyFleet)
{

    for (auto& player : state.players) {
        for (const auto& detector : state.fleets) {
            if ((onlyFleet && detector.id != onlyFleet) || detector.owner != player.id
                || !fleet_has_scanner(state, detector)) continue;
            const double range = strategic_sensor_range(state, detector,turn);
            if (range > 0) for (const auto& old : player.strategicIntel) {
                if (old.type == StrategicObjectKind::Emission || distance_between(old.position,detector.position) > range*0.5) continue;
                const bool exists = old.type == StrategicObjectKind::Minefield
                    ? std::any_of(state.minefields.begin(),state.minefields.end(),[&](const auto& f) { return f.id == old.id; })
                    : std::any_of(state.wrecks.begin(),state.wrecks.end(),[&](const auto& w) { return w.id == old.id; });
                if (!exists) { auto gone = old; gone.quantity = 0; gone.observedTurn = turn; stage_intel(state,player,gone,detector.position,detector.id); }
            }
            for (const auto& field : state.minefields) if (field.owner == player.id
                || distance_between(field.position, detector.position) <= range*0.5 + minefield_radius(field))
                stage_intel(state, player, {field.id, StrategicObjectKind::Minefield, field.position,
                    minefield_radius(field), field.owner, turn, 0, field.mines, field.kind}, detector.position,detector.id);
            for (const auto& wreck : state.wrecks) if (distance_between(wreck.position, detector.position) <= range)
                stage_intel(state, player, {wreck.id, StrategicObjectKind::Wreck, wreck.position, 10, 0, turn,
                    0, double(wreck.expiresTurn), std::uint8_t(wreck.minerals.ironium + wreck.minerals.boranium + wreck.minerals.germanium > 0)}, detector.position,detector.id);

        }
    }
}

bool same_strategic_intel_subject(const StrategicIntel& left, const StrategicIntel& right)
{
    if (left.type != right.type) return false;
    if (left.type != StrategicObjectKind::Emission) return left.id == right.id;
    // Anonymous evidence is matched by received facts. A physical pulse ID
    // would disclose whether a signal was real or a decoy in a player packet.
    const auto leftTurn = left.emission ? left.emission->emittedTurn : left.observedTurn;
    const auto rightTurn = right.emission ? right.emission->emittedTurn : right.observedTurn;
    return leftTurn == rightTurn && left.kind == right.kind && same_position(left.position, right.position);
}

void deliver_strategic_intel(GameState& state)
{
    deliver_emission_intel(state);
    for (auto& player : state.players) {
        for (const auto& packet : player.pendingStrategicIntel) {
            if (packet.type == StrategicObjectKind::Emission || packet.deliveryTurn > state.turn) continue;
            auto old = std::find_if(player.strategicIntel.begin(), player.strategicIntel.end(), [&](const auto& i) {
                return same_strategic_intel_subject(i, packet);
            });
            if (old == player.strategicIntel.end()) player.strategicIntel.push_back(packet);
            else if (old->observedTurn <= packet.observedTurn) *old = packet;
        }
        std::erase_if(player.pendingStrategicIntel, [&](const auto& i) { return i.deliveryTurn <= state.turn; });
        std::erase_if(player.strategicIntel, [](const auto& i) { return i.type != StrategicObjectKind::Emission && i.quantity <= 0; });
    }
}

void apply_scientific_data(GameState& state, Player& player, const PendingPlayerReport& report, std::vector<GameEvent>& events)
{
    const auto index = std::size_t(report.researchField);
    if (index >= kResearchFieldCount) return;
    auto points = report.quantity;
    while (points && player.technology.levels[index] < kMaximumResearchLevel) {
        const auto next = std::uint8_t(player.technology.levels[index]+1);
        const auto cost = research_level_cost(state, player.id, report.researchField, next);
        auto& progress = player.technology.progress[index];
        const auto spent = std::min(points, cost > progress ? cost-progress : 0);
        points -= spent; progress += spent;
        if (progress < cost) break;
        progress = 0; player.technology.levels[index] = next;
        GameEvent event;
        event.id = (std::uint64_t(player.id)<<48) ^ (state.turn<<16) ^ (index<<8) ^ next ^ 0x5343490000000000ULL;
        event.turn = state.turn; event.observedTurn = report.observedTurn;
        event.recipient = player.id; event.kind = GameEventKind::ResearchLevelCompleted;
        event.researchField = report.researchField; event.technologyLevel = next;
        events.push_back(event);
    }
}
}
