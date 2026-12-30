#include "suns/stations.hpp"
#include "suns/native_orbital.hpp"
#include "suns/orbital_bases.hpp"
#include "suns/communications.hpp"
#include "suns/exotic_materials.hpp"
#include "suns/propulsion.hpp"
#include "suns/ship_refit.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace suns {
bool OrbitalDepotRefueling::refuel(const GameState& state, PlanetId colony, Fleet& fleet)
{
    const auto* station = find_orbital_station_at_planet(state, colony);
    if (!station || station->owner != fleet.owner
        || !orbital_station_has_module(*station, OrbitalStationModule::RefuelingDepot)) return false;
    const auto capacity = fleet_fuel_capacity(state, fleet);
    if (station->hull == OrbitalStationHullType::OrbitalDock) {
        auto& remaining = remaining_.try_emplace(station->id, kOrbitalDockAnnualFuelMg).first->second;
        const auto supplied = std::min(remaining, fuel_after_change(capacity, -fleet.fuel));
        fleet.fuel = std::min(capacity, fuel_after_change(fleet.fuel, supplied));
        remaining = fuel_after_change(remaining, -supplied);
    } else {
        fleet.fuel = capacity;
    }
    return true;
}

double estimated_orbital_departure_fuel(const GameState& state, PlanetId colony, const Fleet& fleet)
{
    const auto* station = find_orbital_station_at_planet(state, colony);
    if (!station || station->owner != fleet.owner
        || !orbital_station_has_module(*station, OrbitalStationModule::RefuelingDepot)) return fleet.fuel;
    const auto capacity = fleet_fuel_capacity(state, fleet);
    if (station->hull != OrbitalStationHullType::OrbitalDock) return capacity;

    auto remaining = kOrbitalDockAnnualFuelMg;
    auto departureFuel = fleet.fuel;
    const auto refitting = fleets_under_refit(state);
    for (const auto& other : state.fleets) {
        if (other.id > fleet.id || other.owner != fleet.owner || !same_position(other.position, fleet.position)) continue;
        const bool departing = other.id == fleet.id;
        if (!departing && refitting.contains(other.id)) continue;
        const auto tank = departing ? capacity : fleet_fuel_capacity(state, other);
        const auto generated = other.outpost == OutpostKind::None ? fleet_fuel_generation(state, other) : 0.0;
        const auto fuel = std::min(tank, fuel_after_change(other.fuel, generated));
        if (departing) departureFuel = fuel;
        else remaining = fuel_after_change(remaining, -fuel_after_change(tank, -fuel));
    }
    // Use the received tank as the starting point when planning asks again.
    return std::min(capacity, std::max(fleet.fuel, fuel_after_change(departureFuel, remaining)));
}

bool ship_fits_shipyard(OrbitalStationHullType hull, const ShipDesign& design)
{
    return hull != OrbitalStationHullType::OrbitalDock || ship_design_mass(design) <= kOrbitalDockShipMassKt;
}

bool shipyard_can_build(const GameState& state, const Planet& colony, const ShipDesign& design)
{
    const auto* station = find_orbital_station_at_planet(state, colony.id);
    return station && station->owner == colony.owner
        && orbital_station_has_module(*station, OrbitalStationModule::Shipyard)
        && ship_fits_shipyard(station->hull, design);
}

std::span<const StargateSpec> stargate_technologies()
{
    // Initial Suns! balance. The specialist pays for both endpoints; research
    // alone neither creates nor upgrades a physical gate.
    static const std::array<StargateSpec, 3> gates{{
        {ShipComponentType::JumpGate, "Jump Gate 160 / 450", 160, 450, 8, 8, 9,
            40, {0, 0, 50}, false, OrbitalStationHullType::Starbase},
        {ShipComponentType::NetworkStargate, "Network Gate 750 / 1200", 750, 1200, 14, 14, 9,
            160, {40, 20, 160}, true, OrbitalStationHullType::Starbase},
        {ShipComponentType::InfinityStargate, "Infinity / Infinity Gate", 0, 0, 24, 24, 16,
            600, {150, 100, 400}, true, OrbitalStationHullType::Fortress},
    }};
    return gates;
}
const StargateSpec* stargate_spec(ShipComponentType component)
{
    for (const auto& gate : stargate_technologies()) if (gate.component == component) return &gate;
    return nullptr;
}
const StargateSpec* station_stargate(const OrbitalStation& station)
{
    const StargateSpec* result = nullptr;
    for (auto component : station.components) if (const auto* gate = stargate_spec(component)) {
        if (result || !station_hull_at_least(station.hull, gate->minimumHull)) return nullptr;
        result = gate;
    }
    return result;
}
bool stargate_component_available(const GameState& s, PlayerId owner, ShipComponentType component)
{
    const auto* player = find_player(s, owner);
    const auto* gate = stargate_spec(component);
    return player && gate && (!gate->specialistOnly
        || player->race.primaryTrait == PrimaryRaceTrait::StargateSpecialist)
        && technology_level(s, owner, ResearchField::Energy) >= gate->energy
        && technology_level(s, owner, ResearchField::Electronics) >= gate->electronics
        && technology_level(s, owner, ResearchField::Construction) >= gate->construction;
}
std::span<const StationHullSpec> station_hulls()
{
    // Initial Suns! station balance, separate from the reference ship hulls.
    static const std::array<StationHullSpec,5> specs{{
        {OrbitalStationHullType::OrbitalDock,"Orbital Dock",0,2,2,2,400,24,{12,6,8},OrbitalStationHullType::OrbitalDock},
        {OrbitalStationHullType::Starbase,"Starbase",9,6,6,4,1600,160,{70,40,60},OrbitalStationHullType::Starbase},
        {OrbitalStationHullType::Fortress,"Fortress",16,12,12,6,6000,500,{200,160,180},OrbitalStationHullType::Fortress},
        {OrbitalStationHullType::NativeCitadel,"Orbital Citadel",6,8,8,6,2400,240,{100,60,80},OrbitalStationHullType::Starbase,true},
        {OrbitalStationHullType::NativeBastion,"Orbital Bastion",14,16,16,8,9000,750,{300,240,270},OrbitalStationHullType::Fortress,true},
    }};
    return specs;
}
const StationHullSpec& station_hull_spec(OrbitalStationHullType hull)
{
    const auto specs = station_hulls();
    const auto i = static_cast<std::size_t>(hull);
    if (i >= specs.size()) throw std::invalid_argument("Unknown station hull");
    return specs[i];
}
bool station_hull_at_least(OrbitalStationHullType hull, OrbitalStationHullType minimum)
{ return station_hull_spec(hull).tier >= station_hull_spec(minimum).tier; }
bool station_hull_available(const GameState& s, PlayerId owner, OrbitalStationHullType hull)
{
    if (unsigned(hull) > unsigned(kLastOrbitalStationHull)) return false;
    const auto* player = find_player(s, owner);
    const auto& spec = station_hull_spec(hull);
    return player && (!spec.nativeOnly || native_orbital_race(s,owner))
        && technology_level(s,owner,ResearchField::Construction) >= spec.construction;
}
bool station_component_supported(ShipComponentType component)
{
    const auto s = component_spec(component);
    return stargate_spec(component) || radiation_screen_protection(component) || component == ShipComponentType::AreaJammer
        || s.kind == ShipComponentKind::BeamWeapon || s.kind == ShipComponentKind::Torpedo
        || s.kind == ShipComponentKind::Armor || s.kind == ShipComponentKind::Shield
        || (s.kind == ShipComponentKind::Electrical && (s.initiativeBonus || s.accuracyBonusPercent
            || s.jammingPercent || s.beamBonusPercent || s.beamDeflectionPercent || s.battleMovementPenalty));
}
bool station_loadout_valid(const StationLoadout& fit)
{
    if (static_cast<unsigned>(fit.hull) > static_cast<unsigned>(kLastOrbitalStationHull)) return false;
    const auto& h = station_hull_spec(fit.hull);
    if (fit.components.size() > std::size_t(h.weapons+h.defenses+h.electronics)) return false;
    unsigned weapons=0, defenses=0, electronics=0;
    for (auto c : fit.components) {
        if (static_cast<unsigned>(c) > static_cast<unsigned>(kLastShipComponent)
            || !station_component_supported(c)) return false;
        if (const auto* gate = stargate_spec(c); gate && !station_hull_at_least(fit.hull,gate->minimumHull)) return false;
        const auto kind = component_spec(c).kind;
        if (kind == ShipComponentKind::BeamWeapon || kind == ShipComponentKind::Torpedo) ++weapons;
        else if (kind == ShipComponentKind::Armor || kind == ShipComponentKind::Shield
            || radiation_screen_protection(c)) ++defenses;
        else ++electronics;
    }
    const auto gates = std::count_if(fit.components.begin(), fit.components.end(),
        [](auto c) { return stargate_spec(c) != nullptr; });
    const auto screens = std::count_if(fit.components.begin(),fit.components.end(),
        [](auto c) { return radiation_screen_protection(c) != 0; });
    return weapons <= h.weapons && defenses <= h.defenses && electronics <= h.electronics
        && screens <= 1 && gates <= 1 && (!gates || fit.hull != OrbitalStationHullType::OrbitalDock);
}
bool station_loadout_available(const GameState& s, PlayerId owner, const StationLoadout& fit)
{
    const auto* p = find_player(s,owner);
    return p && station_loadout_valid(fit)
        && station_hull_available(s,owner,fit.hull)
        && std::all_of(fit.components.begin(),fit.components.end(),[&](auto c) {
            if (radiation_screen_protection(c) && !native_orbital_race(s,owner)) return false;
            if (stargate_spec(c)) return stargate_component_available(s, owner, c);
            return component_available_to_player(s,owner,c);
        });
}
bool stargate_station_available(const GameState& s, PlayerId owner, PlanetId id)
{
    const auto planet = std::find_if(s.planets.begin(), s.planets.end(),
        [=](const Planet& p) { return p.id == id && p.owner == owner; });
    const auto station = find_orbital_station_at_planet(s, id);
    const auto* player = find_player(s, owner);
    const auto* gate = station ? station_stargate(*station) : nullptr;
    return planet != s.planets.end() && station && station->owner == owner
        && std::isfinite(station->damagePercent) && station->damagePercent < 100.0
        && gate && player && (!gate->specialistOnly
            || player->race.primaryTrait == PrimaryRaceTrait::StargateSpecialist);
}
bool stargate_cargo_allowed(const GameState& s, const Fleet& fleet)
{
    const auto* player = find_player(s, fleet.owner);
    return player && (player->race.primaryTrait == PrimaryRaceTrait::StargateSpecialist
        || (!fleet.colonists && mineral_cargo_mass(fleet.minerals) <= 0.000001 && !fleet.xenocrystal));
}
double StargateLoad::overload_damage() const
{
    const auto excess = [](double actual, double limit) {
        return limit > 0 ? std::max(0.0, actual / limit - 1) : 0.0;
    };
    return std::min(100.0, 25 * (excess(massKt, maximumMassKt) + excess(distanceLy, rangeLy)));
}

std::optional<StargateLoad> stargate_load(const GameState& state, const Fleet& fleet, PlanetId source, PlanetId destination)
{
    if (!source || !destination || source == destination || !stargate_station_available(state, fleet.owner, source)
        || !stargate_station_available(state, fleet.owner, destination)) return {};
    const auto* start = find_star(state, find_planet(state, source)->star);
    const auto* finish = find_star(state, find_planet(state, destination)->star);
    if (!start || !finish) return {};
    const auto* from = station_stargate(*find_orbital_station_at_planet(state, source));
    const auto* to = station_stargate(*find_orbital_station_at_planet(state, destination));
    const auto limit = [](double a, double b) {
        return a == 0 ? b : b == 0 ? a : std::min(a, b);
    };
    const auto mass = fleet_gross_mass(state, fleet);
    const auto distance = distance_between(start->position, finish->position);
    if (!std::isfinite(mass) || !std::isfinite(distance)) return {};
    return StargateLoad{mass, limit(from->maximumMassKt, to->maximumMassKt),
        distance, limit(from->rangeLy, to->rangeLy)};
}

std::string stargate_transfer_error(const GameState& s, PlayerId owner, FleetId fleetId,
    PlanetId source, PlanetId destination, bool resonant, bool onboard, bool allowOverload)
{
    if (allowOverload && (resonant || !onboard)) return "Overloaded transit requires an ordinary onboard gate step.";
    if (!source || !destination || source == destination
        || !stargate_station_available(s, owner, source)
        || !stargate_station_available(s, owner, destination))
        return "Two distinct, surviving, owned gates are required.";
    const auto atPlanet = [&](PlanetId id) -> const Planet* {
        const auto p = std::find_if(s.planets.begin(), s.planets.end(),
            [id](const Planet& candidate) { return candidate.id == id; });
        return p == s.planets.end() ? nullptr : &*p;
    };
    const auto* a = atPlanet(source);
    const auto* b = atPlanet(destination);
    const auto* start = a ? find_star(s, a->star) : nullptr;
    const auto* finish = b ? find_star(s, b->star) : nullptr;
    const auto fleet = std::find_if(s.fleets.begin(), s.fleets.end(),
        [=](const Fleet& f) { return f.id == fleetId && f.owner == owner; });
    if (!start || !finish || fleet == s.fleets.end()) return "Fleet or gate system is unavailable.";
    if (fleet->outpost != OutpostKind::None) return "Deployed outposts are permanently anchored.";
    if (!same_position(fleet->position, start->position)
        || (!onboard && (fleet->destination || fleet->targetFleet || !fleet->waypointQueue.empty()
        || fleet->repeatOrders || fleet->task != FleetTask::None)))
        return "Fleet must be idle at the source gate with no route or work task.";
    if (!onboard && (!fleet->pendingCommands.empty() || !fleet_has_instant_link(s, *fleet)))
        return "A live command link and no commands in transit are required.";
    if (fleet->lastMovedTurn > s.turn) return "A gate hop requires a separate movement year.";
    if (!std::isfinite(fleet->damagePercent) || fleet->damagePercent >= 100) return "An immobilized fleet cannot transit.";
    if (!stargate_cargo_allowed(s, *fleet))
        return "Generalist gates cannot transport cargo or colonists.";
    const auto load = stargate_load(s, *fleet, source, destination);
    if (!load) return "Invalid fleet mass or gate distance.";
    if (!allowOverload && load->maximumMassKt > 0 && load->massKt > load->maximumMassKt)
        return "Loaded gross fleet mass exceeds an endpoint's limit.";
    const bool extendedRangeNeeded = load->rangeLy > 0 && load->distanceLy > load->rangeLy;
    if (!allowOverload && load->rangeLy > 0 && load->distanceLy > load->rangeLy * (resonant ? 2 : 1))
        return "Distance exceeds an endpoint's range.";
    if (resonant) {
        if (!extendedRangeNeeded) return "Ordinary gate range suffices; no resonance is needed.";
        if (!resonant_gate_technology_available(s, owner))
            return "Resonance requires Energy 18, Electronics 18 and Construction 16.";
        if (a->xenocrystal.surface < kResonantGateCrystals)
            return "Resonance requires 8 physically delivered xenocrystals at the source colony.";
    }
    return {};
}
bool stargate_transfer_valid(const GameState& s, PlayerId owner, FleetId fleetId,
    PlanetId source, PlanetId destination, bool resonant)
{
    return stargate_transfer_error(s, owner, fleetId, source, destination, resonant).empty();
}
bool transfer_fleet_through_stargate(GameState& s, PlayerId owner, FleetId fleetId,
    PlanetId source, PlanetId destination, bool resonant, bool onboard, OrbitalDepotRefueling* depotFuel, bool allowOverload)
{
    if (!stargate_transfer_error(s, owner, fleetId, source, destination, resonant, onboard, allowOverload).empty()) return false;
    if (resonant) {
        auto& colony = *std::find_if(s.planets.begin(), s.planets.end(),
            [=](const Planet& candidate) { return candidate.id == source; });
        colony.xenocrystal.surface -= kResonantGateCrystals;
    }
    const auto* p = std::find_if(s.planets.begin(), s.planets.end(),
        [=](const Planet& candidate) { return candidate.id == destination; }).operator->();
    const auto* star = find_star(s, p->star);
    auto fleet = std::find_if(s.fleets.begin(), s.fleets.end(),
        [=](const Fleet& candidate) { return candidate.id == fleetId && candidate.owner == owner; });
    // Sample mass before depot service using the same load as the transit check.
    if (allowOverload) {
        const auto penalty = stargate_load(s, *fleet, source, destination)->overload_damage();
        fleet->damagePercent = std::min(100.0, fleet->damagePercent + penalty);
        // An accepted overload can be fatal before the receiving gate. The
        // onboard route resolver reports the loss and consumes the fleet.
        if (fleet->damagePercent >= 100) return true;
    }
    if (depotFuel) depotFuel->refuel(s, source, *fleet);
    fleet->lastMovedTurn = s.turn + 1;
    fleet->position = star->position;
    // All fuel stays onboard. Physical movement precedes the normal telemetry
    // stage; no instant report of a remote destination is manufactured here.
    return true;
}
bool preview_stargate_transfer(GameState& s, PlayerId owner, const GateFleetOrder& order,
    OrbitalDepotRefueling* depotFuel)
{
    if (order.resonant) {
        const auto known = known_xenocrystal(s, owner, order.source);
        const auto fleet = std::find_if(s.fleets.begin(), s.fleets.end(), [&](const auto& f) { return f.id == order.fleet; });
        if (!known || known->observedTurn != s.turn || !known->stockPhase
            || fleet == s.fleets.end() || fleet->telemetry.observedTurn != s.turn) return false;
    }
    const auto fleet = std::find_if(s.fleets.begin(), s.fleets.end(), [&](const auto& f) { return f.id == order.fleet && f.owner == owner; });
    if (fleet != s.fleets.end() && communication_delay_turns(s, owner, fleet->position) > 0) {
        if (!stargate_transfer_error(s, owner, order.fleet, order.source, order.destination, order.resonant, true).empty()) return false;
        const auto* source = find_planet(s, order.source);
        const auto* star = source ? find_star(s, source->star) : nullptr;
        if (!star) return false;
        FleetArrivalAction action{FleetArrivalActionKind::TransitStargate};
        action.gateSource = order.source; action.gateDestination = order.destination; action.gateResonant = order.resonant;
        return submit_fleet_route_command(s, owner, fleet->id, star->position, fleet->warp, action, {});
    }
    return transfer_fleet_through_stargate(s, owner, order.fleet, order.source, order.destination,
        order.resonant, false, depotFuel);
}
StationLoadout station_loadout(const OrbitalStation& s)
{ return {s.hull,s.components,orbital_station_has_module(s,OrbitalStationModule::Shipyard),orbital_station_has_module(s,OrbitalStationModule::RefuelingDepot)}; }
std::uint32_t station_build_cost(const StationLoadout& fit)
{
    auto cost = station_hull_spec(fit.hull).cost;
    // Basic dock prices already include both services; removing a service
    // does not refund a hull or generate free refit material.
    for (auto c : fit.components) cost += component_spec(c).buildCost;
    return cost;
}
MineralCargo station_mineral_cost(const StationLoadout& fit)
{
    auto cost = station_hull_spec(fit.hull).minerals;
    for (auto c : fit.components) {
        const auto m = component_mineral_cost(c);
        cost.ironium += m.ironium; cost.boranium += m.boranium; cost.germanium += m.germanium;
    }
    return cost;
}
double station_armor(const OrbitalStation& s)
{
    double armor=station_hull_spec(s.hull).armor;
    for(auto c:s.components) armor+=component_spec(c).armor;
    return armor;
}
double station_shields(const OrbitalStation& s)
{
    double shields=0;
    for(auto c:s.components) shields+=component_spec(c).shields;
    return shields;
}
std::uint8_t station_radiation_screen(const OrbitalStation& s)
{
    std::uint8_t result=0;
    for (const auto c:s.components) result=std::max(result,radiation_screen_protection(c));
    return result;
}
bool station_has_weapons(const OrbitalStation& s)
{ return std::any_of(s.components.begin(),s.components.end(),[](auto c) { return component_spec(c).weaponPower > 0; }); }
bool station_refit_over_capacity(const GameState& s, const Planet& p, const StationConstruction& work)
{
    const auto* station = native_orbital_station(s,p);
    return station && work.refitStation == station->id && station_loadout_valid(work.loadout)
        && p.nativeOrbit.population > native_orbital_capacity(work.loadout.hull);
}
bool station_construction_valid(const GameState& s, const Planet& p, const StationConstruction& work)
{
    if (orbital_base_at(s, p.id)) return false;
    if (!p.owner || !station_loadout_available(s,p.owner,work.loadout)) return false;
    const auto* existing = find_orbital_station_at_planet(s,p.id);
    if (native_orbital_race(s, p.owner) && p.nativeOrbit.station
        && (p.nativeOrbit.station != work.refitStation
            || p.nativeOrbit.population > native_orbital_capacity(work.loadout.hull))) return false;
    return work.refitStation ? existing && existing->id == work.refitStation && existing->owner == p.owner : !existing;
}
bool queue_station_construction(GameState& s, PlayerId owner, const QueueStationOrder& order)
{
    const auto p=std::find_if(s.planets.begin(),s.planets.end(),[&](const auto& p) { return p.id==order.colony && p.owner==owner; });
    if(p==s.planets.end() || !station_construction_valid(s,*p,order.construction)
        || std::any_of(p->productionQueue.begin(),p->productionQueue.end(),[](const auto& i) { return i.kind==ProductionKind::OrbitalStation; })) return false;
    ProductionItem item{ProductionKind::OrbitalStation,station_build_cost(order.construction.loadout)};
    item.station=order.construction; p->productionQueue.push_back(std::move(item)); return true;
}
bool complete_station_construction(GameState& s, const Planet& p, const StationConstruction& work)
{
    if(!station_construction_valid(s,p,work)) return false;
    auto existing=std::find_if(s.orbitalStations.begin(),s.orbitalStations.end(),[&](const auto& o) { return o.planet==p.id; });
    OrbitalStation station;
    station.id=work.refitStation ? work.refitStation : s.nextOrbitalStationId++;
    station.owner=p.owner; station.planet=p.id; station.hull=work.loadout.hull;
    station.name=p.name+" "+station_hull_spec(station.hull).name;
    station.components=work.loadout.components;
    if(work.loadout.shipyard) station.modules.push_back(OrbitalStationModule::Shipyard);
    if(work.loadout.refueling) station.modules.push_back(OrbitalStationModule::RefuelingDepot);
    if(existing==s.orbitalStations.end()) s.orbitalStations.push_back(std::move(station));
    else *existing=std::move(station);
    return true;
}
const OrbitalStation* known_orbital_station(const GameState& s,PlayerId owner,PlanetId planet)
{
    if (native_orbital_race(s, owner)) {
        // A paid remote founding can create physical housing before HQ learns
        // ownership. An absent received fit must not fall back to that hull.
        const auto* empire = find_player(s, owner);
        const auto* world = find_planet(s, planet);
        if (world) for (const auto& record : empire->surveyKnowledge)
            if (record.star == world->star && record.observedOwner == owner
                && record.planetSnapshot && record.planetSnapshot->habitat) {
                const auto& observation = *record.planetSnapshot->habitat;
                return observation.station ? &*observation.station : nullptr;
            }
        return nullptr;
    }
    const PendingStationContact* earliest=nullptr;
    for(const auto& c:s.pendingStationContacts) if(c.lastContact.owner==owner && c.lastContact.planet==planet && c.deliveryTurn>s.turn)
        if(!earliest || c.observedTurn<earliest->observedTurn) earliest=&c;
    if(earliest) return &earliest->lastContact;
    const auto* station=find_orbital_station_at_planet(s,planet);
    return station && station->owner==owner ? station : nullptr;
}
bool colony_defenses_available(const GameState& s,PlayerId owner)
{ const auto* p=find_player(s,owner); return p && p->technology.levels[std::size_t(ResearchField::Energy)]>=1; }
double colony_defense_coverage(const Planet& p)
{ return 1-std::pow(0.97,std::min(p.defenses,kMaximumColonyDefenses)); }
} // namespace suns
