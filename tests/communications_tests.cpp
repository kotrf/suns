#include "suns/communications.hpp"
#include "suns/game_state.hpp"
#include "suns/turn_processor.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/campaign.hpp"
#include "suns/stations.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>

namespace {

using namespace suns;

Fleet& scout(GameState& state)
{
    assert(!state.fleets.empty());
    return state.fleets.front();
}

void colony_radar_bootstraps_detection_and_links()
{
    auto state = make_demo_game();
    state.fleets.clear();
    auto& outpost = state.planets[1];
    outpost.owner = 1;
    outpost.population = 1000; // One working factory builds the receiver.
    outpost.industry = 1;
    outpost.radar = PlanetaryRadarLevel::None;
    outpost.homeworld = false;
    // A nearby colony needs no local scanner to receive instant orders from
    // the homeworld scanner, but it must not extend that scanner's range.
    outpost.productionQueue.clear();
    state.stars[1].position = {100, 0};
    assert(communication_delay_turns(state, 1, state.stars[1].position) == 0);
    assert(outpost.productionQueue.empty());
    state.stars[1].position = {175, 0};
    assert(communication_delay_turns(state, 1, state.stars[1].position) > 0);
    // An explicit build programme can still make an isolated colony connect.
    outpost.productionQueue = {{ProductionKind::LocalRadar, production_cost(ProductionKind::LocalRadar)}};
    state.players.front().technology.researchActive = true;
    state.players.front().technology.researchAllocationPercent = 100;
    assert(planetary_radar_range(outpost.radar) == 0);
    state.stars[3].position = {200, 0}; // Vega was unscanned at start; now in outpost R30.
    assert(survey_level(state, 1, state.stars[3].id) < SurveyLevel::SystemScan);
    assert(communication_delay_turns(state, 1, state.stars[1].position) > 0);
    auto first = TurnProcessor{}.process(state, {});
    assert(first.planets[1].radar == PlanetaryRadarLevel::None);
    const auto built = TurnProcessor{}.process(first, {});
    assert(built.planets[1].radar == PlanetaryRadarLevel::Local);
    assert(built.planets[1].productionQueue.empty());
    assert(communication_delay_turns(built, 1, {175, 0}) == 0);
    assert(planetary_radar_range(built.planets[1].radar) == 30.0);
    auto scanned = TurnProcessor{}.process(built, {});
    assert(survey_level(scanned, 1, scanned.stars[3].id) >= SurveyLevel::SystemScan);

    auto isolated = built;
    isolated.stars[1].position = {220, 0};
    assert(communication_delay_turns(isolated, 1, {220, 0}) > 0);
    isolated.planets[1].industry = 50;
    isolated.planets[1].population = 50'000;
    isolated.planets[1].minerals = {20, 20, 20};
    isolated.players.front().technology.researchAllocationPercent = 0; // Upgrade is ordinary paid production.
    const auto upgraded = TurnProcessor{}.process(isolated,
        {{1, {QueueProductionBatchOrder{2, ProductionKind::PlanetaryRadar, 1, ProductionAutomation::None}}}});
    assert(upgraded.planets[1].radar == PlanetaryRadarLevel::Full);
    assert(planetary_radar_range(upgraded.planets[1].radar) == 150.0);
    assert(communication_delay_turns(upgraded, 1, {220, 0}) == 0);

    auto noHome = built;
    noHome.planets.front().radar = PlanetaryRadarLevel::None;
    assert(communication_delay_turns(noHome, 1, {175, 0}) > 0);
}

void local_commands_remain_immediate()
{
    auto state = generate_game(GalaxyConfig{});
    auto& fleet = scout(state);
    assert(communication_delay_turns(state, 1, fleet.position) == 0);

    MoveFleetOrder move;
    move.fleet = fleet.id;
    move.destination = {25.0, 0.0};
    move.warp = 5; // Within the original Scout's fuel budget for one year.

    TurnProcessor processor;
    const auto next = processor.process(state, {{1, {move}}});
    const auto& moved = next.fleets.front();

    assert(same_position(moved.position, move.destination));
    assert(moved.pendingCommands.empty());
}

void delay_only_queries_match_physical_routes_at_capital_fields()
{
    auto state = make_demo_game();
    state.turn = 2;
    auto& capital = state.planets.front();
    capital.owner = 1;
    capital.homeworld = true;
    capital.population = 1000;
    capital.radar = PlanetaryRadarLevel::Full;
    const auto home = find_star(state, capital.star)->position;
    if (!find_player(state, 2)) state.players.push_back({2, "Interference"});
    const auto design = state.nextShipDesignId++;
    state.shipDesigns.push_back({design, 2, "Receiver jammer", ShipHullType::Destroyer,
        {ShipComponentType::FuelMizer, ShipComponentType::RhinoScanner, ShipComponentType::Jammer50}});
    Fleet enemy;
    enemy.id = state.nextFleetId++;
    enemy.owner = 2;
    enemy.design = design;
    enemy.position = home;
    enemy.ships = {{design, 1}};
    state.fleets.push_back(enemy);
    const auto jammer = enemy.id;

    const auto compare = [&] {
        const auto radius = planetary_radar_range(capital.radar);
        for (const auto atTurn : {std::uint64_t(0), state.turn, state.turn + 2})
            for (const auto position : {home, Position{home.x + radius, home.y},
                     Position{home.x + radius - 0.0000001, home.y},
                     Position{home.x + radius + 0.0000001, home.y},
                     Position{home.x + radius + 0.001, home.y},
                     Position{home.x + 500, home.y}}) {
                const auto route = communication_route(state, 1, position, atTurn);
                assert(communication_delay_turns(state, 1, position, atTurn)
                    == route.propagationTurns + route.receiverDelay);
            }
    };
    // A local root does not imply an interference-free instant link.
    assert(communication_jamming_delay(state, 1, home, state.turn) > 0);
    assert(communication_delay_turns(state, 1, home) > 0);
    compare();
    // Receiver identity may depend on root order when fields overlap. The
    // delay-only shortcut must agree for both orders without changing routes.
    auto overlapping = state;
    auto extraStar = overlapping.stars.front();
    extraStar.id = std::max_element(overlapping.stars.begin(), overlapping.stars.end(),
        [](const auto& a, const auto& b) { return a.id < b.id; })->id + 1;
    extraStar.position = {home.x + 160, home.y};
    overlapping.stars.push_back(extraStar);
    auto extraCapital = capital;
    extraCapital.id = std::max_element(overlapping.planets.begin(), overlapping.planets.end(),
        [](const auto& a, const auto& b) { return a.id < b.id; })->id + 1;
    extraCapital.star = extraStar.id;
    overlapping.planets.push_back(extraCapital);
    for (int order = 0; order < 2; ++order) {
        for (const auto position : {home, Position{home.x + 100, home.y},
                 Position{home.x + 170, home.y}, Position{home.x + 500, home.y}}) {
            const auto route = communication_route(overlapping, 1, position);
            assert(communication_delay_turns(overlapping, 1, position)
                == route.propagationTurns + route.receiverDelay);
        }
        std::reverse(overlapping.planets.begin(), overlapping.planets.end());
    }
    auto enemyFleet = std::find_if(state.fleets.begin(), state.fleets.end(),
        [&](const auto& fleet) { return fleet.id == jammer; });
    enemyFleet->electronics = {EmissionMode::RadioSilence, state.turn + 2};
    assert(communication_delay_turns(state, 1, home) == 0);
    assert(communication_delay_turns(state, 1, home, state.turn + 2) > 0);
    compare();
    capital.radar = PlanetaryRadarLevel::Local;
    compare();
    capital.radar = PlanetaryRadarLevel::None;
    compare();
    capital.radar = PlanetaryRadarLevel::Full;
    capital.population = 0;
    compare();
    capital.population = 1000;
    capital.homeworld = false;
    compare();
    capital.homeworld = true;
    capital.owner = 2;
    compare();
}

void homeworld_scanner_defines_the_initial_network_field()
{
    auto state = generate_game(GalaxyConfig{});
    const auto& home = state.stars.front();
    state.fleets.clear();

    assert(communication_delay_turns(state, 1, home.position) == 0);
    assert(communication_delay_turns(state, 1, {home.position.x + kColonySensorRange, home.position.y}) == 0);
    assert(communication_delay_turns(state, 1, {home.position.x + kColonySensorRange + 0.001, home.position.y}) == 2);
    assert(communication_delay_turns(
        state, 1, {home.position.x + 2.0 * kCommunicationSignalSpeed, home.position.y}) == 2);
    assert(communication_delay_turns(
        state, 1, {home.position.x + 2.0 * kCommunicationSignalSpeed + 0.001, home.position.y}) == 3);
}

void ordinary_scanners_automatically_form_a_relay_chain()
{
    auto state = generate_game(GalaxyConfig{});
    auto& firstRelay = state.fleets.front();
    firstRelay.position = {200.0, 0.0};

    auto secondRelay = firstRelay;
    secondRelay.id = 99;
    secondRelay.position = {300.0, 0.0};
    state.fleets.push_back(secondRelay);

    // Homeworld R150 overlaps Scout A R50; the two scout fields then overlap.
    assert(communication_delay_turns(state, 1, {340.0, 0.0}) == 0);

    // Breaking the first overlap detaches the entire mobile branch. Its local
    // scanner island forwards instantly to Scout A, then the slow signal must
    // cover the physical 201 ly from Scout A to Homeworld (two turns).
    state.fleets.front().position = {201.0, 0.0};
    assert(communication_delay_turns(state, 1, {340.0, 0.0}) == 2);
}

void penetrating_only_scanner_does_not_extend_the_network()
{
    auto state = generate_game(GalaxyConfig{});
    state.shipDesigns.push_back({
        99,
        1,
        "Penetrating-only",
        ShipHullType::Scout,
        {ShipComponentType::FusionDrive, ShipComponentType::PenetratingScanner},
    });
    state.fleets.front().design = 99;
    state.fleets.front().ships = {{99, 1}};
    state.fleets.front().position = {120.0, 0.0};

    // The ship itself is a physical receiver inside colony coverage, so the
    // remote point can reach it in one turn. Its penetrating field still does
    // not turn that point into part of the instantaneous mesh.
    assert(communication_delay_turns(state, 1, {180.0, 0.0}) == 1);
}

void relay_array_extends_comms_without_detecting_contacts()
{
    auto state = generate_game(GalaxyConfig{});
    state.shipDesigns.push_back({99, 1, "Relay ship", ShipHullType::Scout,
        {ShipComponentType::FusionDrive, ShipComponentType::RelayArray}});
    auto& relay = state.fleets.front();
    relay.design = 99;
    relay.ships = {{99, 1}};
    relay.position = {200.0, 0.0};

    assert(!component_available_to_player(state, 1, ShipComponentType::RelayArray));
    assert(!ship_design_available_to_player(state, 1, state.shipDesigns.back()));
    assert(fleet_sensor_range(state, relay) == 0.0);
    assert(fleet_penetrating_sensor_range(state, relay) == 0.0);
    assert(fleet_communication_range(state, relay) == 180.0);
    assert(communication_delay_turns(state, 1, {370.0, 0.0}) == 0);

    state.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Electronics)] = 5;
    assert(component_available_to_player(state, 1, ShipComponentType::RelayArray));
    assert(ship_design_available_to_player(state, 1, state.shipDesigns.back()));
    assert(fleet_sensor_range(state, relay) == 0.0);

    relay.design = kScoutDesignId;
    relay.ships = {{kScoutDesignId, 1}};
    assert(communication_delay_turns(state, 1, {370.0, 0.0}) > 0);
}

void slow_signal_reaches_a_physical_receiver_not_a_field_boundary()
{
    auto state = generate_game(GalaxyConfig{});
    state.fleets.clear();

    // The Homeworld scanner reaches 150 ly, but there is no receiver at x=150.
    // From x=200 the real radio path to Homeworld is 200 ly: two turns, not one.
    assert(communication_delay_turns(state, 1, {200.0, 0.0}) == 2);
}

void nearest_colony_scanner_field_is_used()
{
    auto state = generate_game(GalaxyConfig{});

    // A local receiver is not a second artificial capital. Its field must
    // overlap the actual homeworld network to provide an instant connection.
    auto& relayPlanet = state.planets[1];
    assert(relayPlanet.star == state.stars[1].id);
    relayPlanet.owner = 1;
    relayPlanet.population = 1000;
    relayPlanet.radar = PlanetaryRadarLevel::Local;
    relayPlanet.homeworld = false;
    state.stars[1].position = {175, 0};
    assert(communication_delay_turns(state, 1, {185, 0}) == 0);
    state.stars[1].position = {200, 0};
    assert(communication_delay_turns(state, 1, {210, 0}) > 0);
}

void remote_command_arrives_after_signal_delay()
{
    auto state = generate_game(GalaxyConfig{});
    state.turn = 10;
    auto& fleet = scout(state);
    fleet.position = {420.0, 0.0};
    fleet.destination = Position{600.0, 0.0};
    fleet.warp = 8;
    fleet.fuel = fleet_fuel_capacity(state, fleet);
    fleet.telemetry = FleetTelemetry{
        10,
        fleet.position,
        fleet.destination,
        fleet.warp,
        fleet.fuel,
        0,
        std::nullopt,
        {},
        {},
    };

    assert(communication_delay_turns(state, 1, fleet.position) == 3);

    MoveFleetOrder returnHome;
    returnHome.fleet = fleet.id;
    returnHome.destination = {0.0, 0.0};
    returnHome.warp = 8;

    TurnProcessor processor;
    auto turn11 = processor.process(state, {{1, {returnHome}}});
    assert(turn11.turn == 11);
    assert(turn11.fleets.front().pendingCommands.size() == 1);
    assert(turn11.fleets.front().pendingCommands.front().deliveryTurn == 13);
    assert(turn11.fleets.front().destination.has_value());
    assert(same_position(*turn11.fleets.front().destination, Position{600.0, 0.0}));
    assert(turn11.fleets.front().position.x > 420.0);

    auto turn12 = processor.process(turn11, {});
    assert(turn12.fleets.front().pendingCommands.size() == 1);

    auto turn13 = processor.process(turn12, {});
    assert(turn13.turn == 13);
    assert(turn13.fleets.front().pendingCommands.empty());
    assert(turn13.fleets.front().destination.has_value());
    assert(same_position(*turn13.fleets.front().destination, Position{0.0, 0.0}));

    const auto positionAtDelivery = turn13.fleets.front().position.x;
    auto turn14 = processor.process(turn13, {});
    assert(turn14.fleets.front().position.x < positionAtDelivery);
}

void remote_clear_route_stops_when_command_arrives()
{
    auto state = generate_game(GalaxyConfig{});
    state.turn = 10;
    auto& fleet = scout(state);
    fleet.position = {420.0, 0.0};
    fleet.destination = Position{700.0, 0.0};
    fleet.warp = 8;
    fleet.fuel = fleet_fuel_capacity(state, fleet);
    fleet.telemetry = {10, fleet.position, fleet.destination, fleet.warp, fleet.fuel, 0, std::nullopt, {}, {}};

    const auto visibleAtTransmission = projected_fleet_position(state, fleet);
    MoveFleetOrder stop;
    stop.fleet = fleet.id;
    stop.destination = visibleAtTransmission;
    stop.warp = fleet.warp;

    TurnProcessor processor;
    auto turn11 = processor.process(state, {{1, {stop}}});
    assert(turn11.fleets.front().pendingCommands.size() == 1);
    assert(turn11.fleets.front().pendingCommands.front().program.clearRoute);
    assert(turn11.fleets.front().destination.has_value());

    auto turn12 = processor.process(turn11, {});
    assert(turn12.fleets.front().pendingCommands.size() == 1);

    auto turn13 = processor.process(turn12, {});
    assert(turn13.fleets.front().pendingCommands.empty());
    assert(!turn13.fleets.front().destination.has_value());
    const auto stoppedAt = turn13.fleets.front().position;

    auto turn14 = processor.process(turn13, {});
    assert(same_position(turn14.fleets.front().position, stoppedAt));
}

void stale_telemetry_predicts_without_revealing_route_change()
{
    auto state = generate_game(GalaxyConfig{});
    state.turn = 10;
    auto& fleet = scout(state);
    fleet.position = {420.0, 0.0};
    fleet.destination = Position{600.0, 0.0};
    fleet.warp = 8;
    fleet.fuel = fleet_fuel_capacity(state, fleet);
    fleet.telemetry = FleetTelemetry{
        10,
        fleet.position,
        fleet.destination,
        fleet.warp,
        fleet.fuel,
        0,
        std::nullopt,
        {},
        {},
    };

    MoveFleetOrder returnHome;
    returnHome.fleet = fleet.id;
    returnHome.destination = {0.0, 0.0};
    returnHome.warp = 8;

    TurnProcessor processor;
    auto next = processor.process(state, {{1, {returnHome}}});
    next = processor.process(next, {});
    next = processor.process(next, {}); // command arrives at turn 13
    next = processor.process(next, {}); // actual fleet now starts home

    const auto& actual = next.fleets.front();
    assert(next.turn == 14);
    assert(actual.destination.has_value());
    assert(same_position(*actual.destination, Position{0.0, 0.0}));
    assert(fleet_telemetry_age(next, actual) >= 1);

    const auto playerView = fleet_player_view(next, actual);
    assert(playerView.destination.has_value());
    assert(same_position(*playerView.destination, Position{600.0, 0.0}));
    assert(!same_position(playerView.position, actual.position));
}

void passive_and_silent_receivers_accept_orders_without_acknowledging()
{
    for(auto mode:{EmissionMode::Passive,EmissionMode::RadioSilence}) {
        auto s=make_demo_game(); s.turn=2;
        auto& f=s.fleets.front(); f.electronics={mode,mode==EmissionMode::RadioSilence?20u:0u};
        const auto old=f.telemetry.observedTurn;
        assert(submit_fleet_route_command(s,1,f.id,{25,0},5,{},{}));
        assert(f.pendingCommands.empty() && f.destination && !fleet_transmits(f,s.turn));
        assert(f.telemetry.observedTurn==old); // Receiving sends no acknowledgement.
        assert(submit_fleet_task_command(s,1,f.id,FleetTask::None));
        assert(f.electronics.mode==mode);
        assert(submit_electronics_command(s,1,f.id,{EmissionMode::Standard,0}));
        assert(f.pendingCommands.empty() && f.electronics.mode==EmissionMode::Standard);
    }
    Fleet passive; passive.electronics.mode=EmissionMode::Passive;
    for(std::uint64_t turn=1;turn<=12;++turn) assert(!fleet_transmits(passive,turn));
    assert(fleet_available_turn(passive,3)==kAwaitingTransmission);
}

void silent_slow_reception_preserves_propagation_and_holds_outgoing_reports()
{
    for(auto mode:{EmissionMode::Passive,EmissionMode::RadioSilence}) {
        auto s=make_demo_game(); s.turn=10; s.wormholeRules.spawnChancePerTurn=0;
        auto& f=s.fleets.front(); f.position={420,0}; f.destination.reset();
        f.telemetry.observedTurn=10; f.telemetry.position=f.position; f.telemetry.destination.reset();
        f.electronics={mode,mode==EmissionMode::RadioSilence?30u:0u};
        f.fuel=fleet_fuel_capacity(s,f);
        assert(communication_delay_turns(s,1,f.position)==3);
        assert(submit_fleet_route_command(s,1,f.id,{600,0},5,{},{}));
        assert(f.pendingCommands.front().deliveryTurn==13);
        queue_player_report(s,1,PlayerReportKind::FleetArrived,f.position,10,0,0,f.id);
        assert(s.players[0].pendingPlayerReports.back().deliveryTurn==kAwaitingTransmission);
        assert(s.players[0].pendingPlayerReports.back().transmissionFleet==f.id);
        for(int year=0;year<3;++year) {
            const auto result=TurnProcessor{}.process_with_events(s,{}); s=result.state;
            assert(s.fleets.front().telemetry.observedTurn==10 && s.fleets.front().telemetryInTransit.empty());
            assert(std::none_of(result.events.begin(),result.events.end(),[](const auto& e){return e.kind==GameEventKind::FleetArrived;}));
        }
        assert(s.turn==13 && s.fleets.front().pendingCommands.empty() && s.fleets.front().destination);
        assert(!fleet_transmits(s.fleets.front(),s.turn));
        const auto view=make_player_view(s,1).state;
        assert(view.players[0].pendingPlayerReports.empty() && view.players[0].pendingSensorStatus.empty());
        apply_electronics_program(s.fleets.front(),{});
        const auto sent=s.turn;
        const auto due=sent+communication_delay_turns(s,1,s.fleets.front().position);
        dispatch_fleet_report_outbox(s);
        const auto held=std::find_if(s.players[0].pendingPlayerReports.begin(),s.players[0].pendingPlayerReports.end(),[](const auto& r){return r.kind==PlayerReportKind::FleetArrived;});
        assert(held!=s.players[0].pendingPlayerReports.end() && held->deliveryTurn==due && !held->transmissionFleet);
        assert(deliver_due_player_reports(s).empty());
        // Already transmitted data continues in flight after switching off TX.
        apply_electronics_program(s.fleets.front(),{EmissionMode::Passive,0}); s.turn=due;
        const auto events=deliver_due_player_reports(s);
        assert(std::any_of(events.begin(),events.end(),[](const auto& e){return e.kind==GameEventKind::FleetArrived && e.observedTurn==10;}));
        assert(s.fleets.front().telemetry.observedTurn==10);
    }
}

void friendly_orbit_shares_full_status_over_the_colony_link()
{
    for(auto mode:{EmissionMode::Passive,EmissionMode::RadioSilence}) for(int site=0;site<4;++site) {
        auto s=make_demo_game(); s.wormholeRules.spawnChancePerTurn=0;
        // Homeworld; a nearby radar-free colony; isolated colonies with and
        // without radar. Local exchange never requires a planetary scanner.
        const auto target=site==0?Position{0,0}:site==1?Position{100,0}:Position{420,0};
        if(site) {
            s.stars[1].position=target;
            auto& colony=s.planets[1]; colony.owner=1; colony.population=1000;
            colony.radar=site==2?PlanetaryRadarLevel::Local:PlanetaryRadarLevel::None;
        }
        auto& f=s.fleets.front(); f.position={target.x+25,0}; f.destination=target; f.warp=5;
        f.fuel=fleet_fuel_capacity(s,f); f.electronics={mode,mode==EmissionMode::RadioSilence?30u:0u};
        f.telemetry.position=f.position; f.telemetry.destination.reset(); f.telemetry.colonists=100; f.colonists=200;
        f.telemetry.damagePercent=50; f.damagePercent=12;
        queue_player_report(s,1,PlayerReportKind::FleetArrived,f.position,1,0,0,f.id);
        assert(s.players[0].pendingPlayerReports.back().transmissionFleet==f.id);
        const auto result=TurnProcessor{}.process_with_events(s,{}); s=result.state;
        assert(same_position(s.fleets.front().position,target));
        assert(!fleet_transmits(s.fleets.front(),s.turn) && s.fleets.front().electronics.mode==mode);
        const auto delay=communication_delay_turns(s,1,target);
        assert(fleet_has_instant_link(s,s.fleets.front())==(site<2));
        if(delay) {
            const auto& fleet=s.fleets.front();
            assert(fleet.telemetry.observedTurn==1 && fleet.telemetry.colonists==100);
            assert(fleet.telemetryInTransit.size()==1);
            const auto& packet=fleet.telemetryInTransit.front();
            assert(packet.deliveryTurn==2+delay && packet.telemetry.colonists==200);
            assert(packet.telemetry.damagePercent==fleet.damagePercent && packet.telemetry.fuel==fleet.fuel);
            const auto route=std::find_if(s.players[0].pendingPlayerReports.begin(),s.players[0].pendingPlayerReports.end(),[](const auto& r){return r.kind==PlayerReportKind::RouteCompleted;});
            assert(route!=s.players[0].pendingPlayerReports.end() && route->deliveryTurn==2+delay && !route->transmissionFleet);
            const auto exported=make_player_view(s,1).state;
            assert(exported.fleets.front().colonists==100 && exported.fleets.front().telemetryInTransit.empty());
            assert(exported.players[0].pendingPlayerReports.empty());
            while(s.turn<2+delay) {
                s=TurnProcessor{}.process(s,{});
                if(s.turn<2+delay) assert(s.fleets.front().telemetry.observedTurn==1);
            }
        } else {
            assert(std::count_if(result.events.begin(),result.events.end(),[](const auto& e){return e.kind==GameEventKind::RouteCompleted && e.observedTurn==2;})==1);
            assert(std::none_of(result.events.begin(),result.events.end(),[](const auto& e){return e.kind==GameEventKind::FleetArrived && e.observedTurn==2;}));
        }
        const auto known=confirmed_fleet_telemetry(s,s.fleets.front());
        assert(known.observedTurn==2 && same_position(known.position,target));
        assert(known.colonists==200 && !known.destination && known.electronics.mode==mode);
        assert(fleet_player_view(s,s.fleets.front()).colonists==200);
        const auto report=std::find_if(s.players[0].pendingPlayerReports.begin(),s.players[0].pendingPlayerReports.end(),[](const auto& r){return r.observedTurn==1 && r.kind==PlayerReportKind::FleetArrived;});
        assert(report==s.players[0].pendingPlayerReports.end()); // The local upload also emptied the old outbox.
    }
}

void orbital_snapshot_survives_silent_departure_without_following_hidden_changes()
{
    auto s=make_demo_game(); s.turn=10;
    s.stars[1].position={420,0};
    auto& colony=s.planets[1]; colony.owner=1; colony.population=1000; colony.radar=PlanetaryRadarLevel::None;
    auto& f=s.fleets.front(); f.position={420,0}; f.electronics={EmissionMode::RadioSilence,30};
    f.destination=Position{600,0}; f.waypointQueue={{{750,0},5,{}}};
    f.fuel=147; f.damagePercent=17; f.colonists=200; f.minerals={1,2,3}; f.ships={{f.design,2}};
    f.telemetry.observedTurn=8; f.telemetry.colonists=100;
    publish_fleet_telemetry(s,10);
    assert(f.telemetryInTransit.size()==1 && f.telemetryInTransit.front().deliveryTurn==13);
    assert(report_transmission_turn(s,1,f.position,10,f.id)==10);
    f.position={600,0}; f.fuel=5; f.damagePercent=55; f.colonists=99; f.minerals={}; f.ships={{f.design,3}};
    f.destination=Position{900,0}; f.waypointQueue.clear();
    s.turn=12; publish_fleet_telemetry(s,12); deliver_due_fleet_telemetry(s);
    assert(f.telemetry.observedTurn==8 && f.telemetryInTransit.size()==1);
    s.turn=13; deliver_due_fleet_telemetry(s);
    const auto view=make_player_view(s,1).state.fleets.front();
    assert(view.telemetry.observedTurn==10 && same_position(view.telemetry.position,Position{420,0}));
    assert(view.fuel==147 && view.damagePercent==17 && view.colonists==200 && view.minerals.boranium==2);
    assert(view.ships.size()==1 && view.ships.front().count==2 && view.electronics.mode==EmissionMode::RadioSilence);
    assert(view.destination && same_position(*view.destination,Position{600,0}) && view.waypointQueue.size()==1);
    assert(f.telemetryInTransit.empty() && !fleet_transmits(f,s.turn));
}

void local_status_exchange_requires_an_owned_populated_colony()
{
    for(int site=0;site<3;++site) {
        auto s=make_demo_game(); s.turn=2;
        auto& f=s.fleets.front(); f.position=s.stars[1].position; f.electronics={EmissionMode::Passive,0};
        auto& colony=s.planets[1]; colony.owner=site==0?2:site==1?0:1; colony.population=site==2?0:1000;
        f.telemetry.observedTurn=1; f.telemetry.colonists=100; f.colonists=200;
        publish_fleet_telemetry(s,s.turn);
        assert(f.telemetry.observedTurn==1 && f.telemetryInTransit.empty() && !fleet_has_instant_link(s,f));
        queue_player_report(s,1,PlayerReportKind::FleetArrived,f.position,s.turn,0,0,f.id);
        assert(s.players[0].pendingPlayerReports.back().transmissionFleet==f.id);
    }
}

void colony_snapshot_reaches_the_last_contact_after_a_silent_mine_loss()
{
    auto s=make_demo_game(); s.turn=10;
    s.stars[1].position={420,0};
    auto& colony=s.planets[1]; colony.owner=1; colony.population=1000; colony.radar=PlanetaryRadarLevel::None;
    auto& f=s.fleets.front(); f.position={420,0}; f.electronics={EmissionMode::Passive,0};
    f.telemetry.colonists=100; f.colonists=200;
    publish_fleet_telemetry(s,s.turn);
    assert(f.telemetryInTransit.front().deliveryTurn==13);
    // The packet is already on the colony's connection when the silent ship
    // leaves and is destroyed. Its unreported loss must not cancel that packet.
    s.turn=11; f.position={600,0}; f.warp=6;
    s.minefields={{1,2,{630,0},100,0}};
    Position end{650,0};
    assert(apply_minefield_crossing(s,f,f.position,end) && f.damagePercent>=100);
    assert(s.pendingFleetLossContacts.size()==1 && s.pendingFleetLossContacts.front().deliveryTurn==kAwaitingTransmission);
    s.fleets.clear();
    s.turn=12; deliver_due_fleet_telemetry(s);
    assert(missing_fleet_contacts(s,1).front().colonists==100);
    s.turn=13; deliver_due_fleet_telemetry(s);
    const auto known=missing_fleet_contacts(s,1);
    assert(known.size()==1 && known.front().telemetry.observedTurn==10 && known.front().colonists==200);
    assert(make_player_view(s,1).state.fleets.front().colonists==200);
    assert(s.pendingFleetLossContacts.front().lastContact.telemetryInTransit.empty());
}

void merged_fleet_keeps_unsent_observations()
{
    auto s=make_demo_game(); s.wormholeRules.spawnChancePerTurn=0;
    s.fleets.front().position={25,0}; // Away from local ship/surface exchange.
    auto second=s.fleets.front(); second.id=2; second.electronics={EmissionMode::Passive,0};
    s.fleets.push_back(second); s.nextFleetId=3;
    queue_player_report(s,1,PlayerReportKind::FleetArrived,second.position,s.turn,1,0,2);
    assert(s.players[0].pendingPlayerReports.back().transmissionFleet==2);
    const auto result=TurnProcessor{}.process_with_events(s,{{1,{MergeFleetsOrder{1,2}}}});
    assert(result.state.fleets.size()==1 && result.state.fleets.front().id==1);
    assert(std::any_of(result.events.begin(),result.events.end(),[](const auto& e){return e.kind==GameEventKind::FleetArrived && e.observedTurn==1;}));
}

GameState area_jammer_fixture()
{
    auto s = make_demo_game();
    s.turn = 10;
    s.stars.resize(1);
    s.planets.resize(1);
    s.wormholeRules.spawnChancePerTurn = 0;
    s.players.push_back({2, "Opposition"});
    s.shipDesigns.push_back({200, 2, "Jammer", ShipHullType::Destroyer,
        {ShipComponentType::QuickJump5, ShipComponentType::AreaJammer}});
    auto& observer = s.fleets.front();
    observer.position = {130, 0};
    observer.telemetry.position = observer.position;
    observer.telemetry.observedTurn = s.turn - 1;
    Fleet jammer;
    jammer.id = s.nextFleetId++;
    jammer.owner = 2;
    jammer.design = 200;
    jammer.position = {210, 0};
    s.fleets.push_back(jammer);
    return s;
}

void area_jammers_disconnect_receivers_and_relays()
{
    auto s = area_jammer_fixture();
    s.fleets.erase(s.fleets.begin());
    auto& jammer = s.fleets.front();
    const Position root{0, 0}, coveredReceiver{130, 0}, outside{360, 0};
    const auto slow = communication_route(s, 1, coveredReceiver);
    assert(slow.channel == SignalChannel::Slow && slow.receiver == root && slow.transmitter == coveredReceiver);
    assert(slow.propagationTurns == 1 && slow.receiverDelay == 0);
    assert(communication_delay_turns(s, 1, coveredReceiver) == 1);
    assert(fast_communication_jammed_at(s, 1, {120, 0}) && !fast_communication_jammed_at(s, 1, {119.99, 0}));
    assert(!fast_communication_jammed_at(s, jammer.owner, jammer.position));

    jammer.electronics.mode = EmissionMode::RadioSilence;
    jammer.electronics.resumeTurn = s.turn + 10;
    jammer.electronics.burstInterval = 2;
    jammer.electronics.firstBurstTurn = s.turn;
    assert(communication_delay_turns(s, 1, coveredReceiver) == 0);
    jammer.electronics.activeBurst = true;
    assert(communication_delay_turns(s, 1, coveredReceiver, s.turn) == 1);
    assert(communication_delay_turns(s, 1, coveredReceiver, s.turn + 1) == 0);
    jammer.electronics = {};

    s.shipDesigns.push_back({201, 1, "Relay", ShipHullType::Utility,
        {ShipComponentType::QuickJump5, ShipComponentType::RelayArray}});
    Fleet relay;
    relay.id = s.nextFleetId++;
    relay.owner = 1;
    relay.design = 201;
    relay.position = {210, 0};
    s.fleets.push_back(relay);
    assert(!fast_communication_jammed_at(s, 1, outside));
    assert(communication_delay_turns(s, 1, outside) == 3);
    s.fleets.front().electronics.mode = EmissionMode::Passive;
    assert(communication_delay_turns(s, 1, outside) == 0);
    s.fleets.front().electronics = {};
    relay.id = s.nextFleetId++;
    relay.position = {270, 130};
    s.fleets.push_back(relay);
    {
        const CommunicationQueryScope scope(s);
        assert(communication_delay_turns(s, 1, outside) == 0);
        assert(communication_route(s, 1, outside).receiver == relay.position);
        assert(communication_delay_turns(s, 1, coveredReceiver) == 1);
    }

    s.fleets.front().position = {50, 0};
    assert(communication_delay_turns(s, 1, root) == 0);
    assert(communication_route(s, 1, {110, 0}).channel == SignalChannel::Slow);
}

void area_jammer_station_limits_detection_and_emits()
{
    auto s = area_jammer_fixture();
    s.fleets.pop_back();
    s.stars.push_back({2, "Forward station", {210, 0}});
    s.planets.push_back({2, 2, "Forward station", 100, 2, 10'000});
    s.players[1].technology.levels.fill(20);
    const StationLoadout fit{OrbitalStationHullType::Starbase, {ShipComponentType::AreaJammer}};
    assert(station_loadout_available(s, 2, fit));
    s.orbitalStations.push_back({2, 2, 2, "Electronic warfare station", fit.hull, {}, fit.components});
    assert(fast_communication_jammed_at(s, 1, scout(s).position));
    assert(std::abs(strategic_sensor_range(s, scout(s)) - fleet_sensor_range(s, scout(s)) * 0.60) < 1e-6);
    const auto result = TurnProcessor{}.process(s, {});
    assert(std::any_of(result.emissions.begin(), result.emissions.end(), [](const auto& pulse) {
        return pulse.owner == 2 && pulse.colony == 2 && pulse.channel == SignalChannel::Fast;
    }));
    s.orbitalStations.back().damagePercent = 100;
    assert(!fast_communication_jammed_at(s, 1, scout(s).position));
    assert(std::abs(strategic_sensor_range(s, scout(s)) - fleet_sensor_range(s, scout(s))) < 1e-6);
}

void slow_hop_to_jammed_capital_keeps_the_fleets_relay_chain()
{
    auto state = area_jammer_fixture();
    const Position capital{0, 0}, nearRelay{140, 0}, farRelay{400, 0}, observerPosition{480, 0};
    state.fleets.back().position = {-50, 0};
    auto& observer = scout(state);
    observer.position = observerPosition;
    observer.telemetry.position = observerPosition;
    const auto observerId = observer.id;
    state.shipDesigns.push_back({201, 1, "Relay", ShipHullType::Utility,
        {ShipComponentType::QuickJump5, ShipComponentType::RelayArray}});
    for (const auto position : {nearRelay, farRelay}) {
        Fleet relay;
        relay.id = state.nextFleetId++;
        relay.owner = 1;
        relay.design = 201;
        relay.position = position;
        state.fleets.push_back(relay);
    }

    const auto route = communication_route(state, 1, observerPosition);
    assert(route.channel == SignalChannel::Slow && route.transmitter == nearRelay && route.receiver == capital);
    assert(route.propagationTurns == 1 && communication_delay_turns(state, 1, observerPosition) == 1);
    assert(communication_delay_turns(state, 1, capital) == 0);

    const TurnProcessor processor;
    const MoveFleetOrder move{observerId, {484, 0}, 2};
    auto issued = processor.process(state, {{1, {move}}});
    assert(scout(issued).position == observerPosition && scout(issued).destination == move.destination);
    assert(std::any_of(issued.emissions.begin(), issued.emissions.end(), [&](const auto& pulse) {
        return pulse.owner == 1 && pulse.emittedTurn == issued.turn && pulse.channel == SignalChannel::Slow
            && pulse.position == nearRelay;
    }));
    auto next = processor.process(issued, {});
    assert(scout(next).position == move.destination);

    auto colonyRelay = state;
    colonyRelay.fleets.erase(colonyRelay.fleets.begin() + 2);
    colonyRelay.stars.push_back({2, "Relay colony", nearRelay});
    colonyRelay.planets.push_back({2, 2, "Relay colony", 100, 1, 10000});
    colonyRelay.planets.back().radar = PlanetaryRadarLevel::Full;
    const auto colonyRoute = communication_route(colonyRelay, 1, observerPosition);
    assert(colonyRoute.channel == SignalChannel::Slow && colonyRoute.transmitter == nearRelay
        && colonyRoute.receiver == capital && colonyRoute.propagationTurns == 1);
    issued = processor.process(colonyRelay, {{1, {move}}});
    assert(scout(issued).position == observerPosition && scout(issued).destination == move.destination);
    assert(std::any_of(issued.emissions.begin(), issued.emissions.end(), [&](const auto& pulse) {
        return pulse.owner == 1 && pulse.emittedTurn == issued.turn && pulse.channel == SignalChannel::Slow
            && pulse.position == nearRelay && pulse.colony == 2;
    }));
    next = processor.process(issued, {});
    assert(scout(next).position == move.destination);

    auto colonyJammer = colonyRelay.fleets[1];
    colonyJammer.id = colonyRelay.nextFleetId++;
    colonyJammer.position = nearRelay;
    colonyRelay.fleets.push_back(colonyJammer);
    assert(communication_delay_turns(colonyRelay, 1, observerPosition) == 3);

    state.fleets.pop_back();
    const auto direct = communication_route(state, 1, observerPosition);
    assert(direct.propagationTurns == 4 && direct.receiverDelay == 1);
    assert(communication_delay_turns(state, 1, observerPosition) == 5);
}

void area_jammer_reports_and_packets_follow_the_slow_route()
{
    auto s = area_jammer_fixture();
    const auto observer = scout(s).id;
    const auto position = scout(s).position;
    const auto find_status = [&](const GameState& state) -> const SensorStatus* {
        const auto& statuses = state.players.front().sensorStatus;
        const auto i = std::find_if(statuses.begin(), statuses.end(), [&](const auto& status) { return status.fleet == observer; });
        return i == statuses.end() ? nullptr : &*i;
    };
    Fleet target = s.fleets.back();
    target.position.x = position.x + 0.8 * fleet_sensor_range(s, scout(s));
    assert(!detector_detects_fleet(s, scout(s), target));
    auto clear = s;
    clear.fleets.back().electronics.mode = EmissionMode::Passive;
    assert(detector_detects_fleet(clear, scout(clear), target));

    const auto planned = make_player_view(s, 1).state;
    assert(!fast_communication_jammed_at(planned, 1, position));
    assert(std::none_of(planned.shipDesigns.begin(), planned.shipDesigns.end(), [](const auto& design) { return design.id == 200; }));
    const TurnProcessor processor;
    const MoveFleetOrder move{observer, {134, 0}, 2};
    const auto issued = processor.process(s, {{1, {move}}});
    assert(issued.fleets.front().position == position && issued.fleets.front().destination == move.destination);
    assert(std::any_of(issued.emissions.begin(), issued.emissions.end(), [&](const auto& pulse) {
        return pulse.owner == 1 && pulse.channel == SignalChannel::Slow && pulse.emittedTurn == s.turn
            && pulse.position == s.stars.front().position;
    }));
    auto restored = issued;
    restored.fleets.back().electronics.mode = EmissionMode::Passive;
    assert(processor.process(restored, {}).fleets.front().position == move.destination);

    const auto observed = processor.process(s, {});
    assert(!find_status(make_player_view(observed, 1).state));
    const auto result = processor.process_with_events(observed, {});
    const auto* status = find_status(result.state);
    assert(status && status->fastLinkJammed && status->interferencePercent == 40 && status->deliveryTurn > status->observedTurn);
    assert(std::any_of(result.events.begin(), result.events.end(), [](const auto& event) {
        return event.kind == GameEventKind::SensorInterferenceChanged && event.sensorStatus && event.sensorStatus->fastLinkJammed;
    }));
    const auto received = make_player_view(result.state, 1).state;
    assert(fast_communication_jammed_at(received, 1, position));
    assert(!fast_communication_jammed_at(received, 1, {position.x + 1, position.y}));
    assert(communication_route(received, 1, position).channel == SignalChannel::Slow);
    const auto mapPosition = projected_fleet_position(received, received.fleets.front());
    assert(!same_position(mapPosition, position));
    assert(communication_route(received, 1, mapPosition).channel == SignalChannel::Slow);
    auto moved = received;
    moved.fleets.front().position = {101, 0};
    moved.fleets.front().telemetry.position = moved.fleets.front().position;
    moved.fleets.front().telemetry.observedTurn = moved.turn;
    assert(!fast_communication_jammed_at(moved, 1, moved.fleets.front().position));

    auto recovered = result.state;
    recovered.fleets.back().electronics.mode = EmissionMode::Passive;
    const auto after = processor.process_with_events(recovered, {});
    assert(find_status(after.state) && !find_status(after.state)->fastLinkJammed);
    assert(std::any_of(after.events.begin(), after.events.end(), [](const auto& event) {
        return event.kind == GameEventKind::SensorInterferenceChanged && event.sensorStatus
            && !event.sensorStatus->fastLinkJammed && event.quantity == 0;
    }));
}

void command_emissions_match_deliveries_with_or_without_sender_history()
{
    for (const bool remember : {false, true}) {
        auto state = area_jammer_fixture();
        auto& receiver = scout(state);
        receiver.position = {600, 0};
        receiver.telemetry.position = receiver.position;
        receiver.electronics.mode = EmissionMode::Passive;
        state.fleets.back().position = {-50, 0};
        const auto route = communication_route(state, 1, receiver.position);
        assert(route.propagationTurns == 4 && route.receiverDelay == 1);
        const auto due = state.turn + route.propagationTurns + route.receiverDelay;
        const auto verifyPulse = [&] {
            assert(state.emissions.size() == 1);
            const auto& pulse = state.emissions.front();
            assert(pulse.owner == 1 && pulse.channel == route.channel && pulse.position == route.receiver);
            state.emissions.clear();
        };
        assert(submit_fleet_route_command(state, 1, receiver.id, {620, 0}, 4, {}, {}, false, 0, false, remember));
        assert(receiver.pendingCommands.back().deliveryTurn == due);
        verifyPulse();
        assert(submit_fleet_task_command(state, 1, receiver.id, FleetTask::None, 0, remember));
        assert(receiver.pendingCommands.back().deliveryTurn == due);
        verifyPulse();
        assert(submit_battle_plan_command(state, 1, receiver.id, receiver.battlePlan));
        assert(receiver.battlePlansInTransit.back().deliveryTurn == due);
        verifyPulse();
        assert(state.sentFleetPrograms.empty() == !remember);
    }
}

void interference_slows_decoding_at_the_physical_endpoint()
{
    auto state = area_jammer_fixture();
    auto& observer = scout(state);
    const auto id = observer.id;
    observer.position = {600, 0};
    observer.telemetry.position = observer.position;
    state.fleets.back().position = {-50, 0};
    const auto weak = communication_route(state, 1, observer.position);
    assert(weak.channel == SignalChannel::Slow && weak.receiver == Position(0, 0));
    assert(weak.propagationTurns == 4 && weak.receiverDelay == 1);
    assert(communication_delay_turns(state, 1, observer.position) == 5);
    const auto robust = communication_route(state, 1, {450, 0});
    assert(robust.propagationTurns == 3 && robust.receiverDelay == 0);
    const Position destination{610, 0};
    assert(submit_fleet_route_command(state, 1, id, destination, 4, {}, {}));
    const auto deliveryTurn = state.turn + 5;
    assert(scout(state).pendingCommands.front().deliveryTurn == deliveryTurn);
    assert(std::any_of(state.emissions.begin(), state.emissions.end(), [&](const auto& pulse) {
        return pulse.owner == 1 && pulse.channel == SignalChannel::Slow
            && pulse.emittedTurn == state.turn && pulse.position == weak.receiver;
    }));
    auto spying = state;
    spying.shipDesigns.back().components.push_back(ShipComponentType::RhinoScanner);
    observe_emission_pulses(spying, state.turn + 1);
    const auto& intercepted = spying.players[1].pendingStrategicIntel;
    assert(std::any_of(intercepted.begin(), intercepted.end(), [&](const auto& evidence) {
        return evidence.emission && evidence.emission->channel == SignalChannel::Slow
            && evidence.emission->emittedTurn == state.turn && evidence.observedTurn == state.turn + 1;
    }));

    state.fleets.back().position = {300, 0};
    const auto clearEndpoints = communication_route(state, 1, observer.position);
    assert(clearEndpoints.channel == SignalChannel::Slow && clearEndpoints.propagationTurns == 4 && clearEndpoints.receiverDelay == 0);
    while (state.turn + 1 < deliveryTurn) state = TurnProcessor{}.process(state, {});
    assert(!scout(state).destination);
    state = TurnProcessor{}.process(state, {});
    assert(scout(state).destination && same_position(*scout(state).destination, destination));
}

} // namespace

int main()
{
    colony_radar_bootstraps_detection_and_links();
    local_commands_remain_immediate();
    delay_only_queries_match_physical_routes_at_capital_fields();
    homeworld_scanner_defines_the_initial_network_field();
    ordinary_scanners_automatically_form_a_relay_chain();
    penetrating_only_scanner_does_not_extend_the_network();
    relay_array_extends_comms_without_detecting_contacts();
    slow_signal_reaches_a_physical_receiver_not_a_field_boundary();
    nearest_colony_scanner_field_is_used();
    remote_command_arrives_after_signal_delay();
    remote_clear_route_stops_when_command_arrives();
    stale_telemetry_predicts_without_revealing_route_change();
    passive_and_silent_receivers_accept_orders_without_acknowledging();
    silent_slow_reception_preserves_propagation_and_holds_outgoing_reports();
    friendly_orbit_shares_full_status_over_the_colony_link();
    orbital_snapshot_survives_silent_departure_without_following_hidden_changes();
    local_status_exchange_requires_an_owned_populated_colony();
    colony_snapshot_reaches_the_last_contact_after_a_silent_mine_loss();
    merged_fleet_keeps_unsent_observations();
    area_jammers_disconnect_receivers_and_relays();
    area_jammer_station_limits_detection_and_emits();
    slow_hop_to_jammed_capital_keeps_the_fleets_relay_chain();
    area_jammer_reports_and_packets_follow_the_slow_route();
    command_emissions_match_deliveries_with_or_without_sender_history();
    interference_slows_decoding_at_the_physical_endpoint();
    std::cout << "communications tests passed\n";
    return 0;
}
