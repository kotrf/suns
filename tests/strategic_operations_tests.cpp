#include "suns/strategic_operations.hpp"
#include "suns/campaign.hpp"
#include "suns/communications.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/turn_processor.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

using namespace suns;
using C = ShipComponentType;

GameState arena(std::vector<C> fit = {C::RhinoScanner}, ShipHullType hull = ShipHullType::Destroyer)
{
    GameState s; s.players = {{1,"One"},{2,"Two"},{3,"Observer"}};
    s.wormholeRules.spawnChancePerTurn = 0;
    fit.insert(fit.begin(),C::FuelMizer);
    s.shipDesigns = {{10,1,"Test",hull,fit}}; s.nextShipDesignId = 11;
    Fleet f; f.id = 1; f.owner = 1; f.design = 10; f.name = "Test"; f.fuel = 1000;
    f.ships = {{10,1}}; f.telemetry.observedTurn = 1; f.telemetry.ships = f.ships;
    s.fleets = {f}; s.nextFleetId = 2;
    return s;
}
const GameEvent* event(const TurnResult& r, GameEventKind kind, PlayerId owner = 1)
{
    auto e = std::find_if(r.events.begin(),r.events.end(),[&](const auto& e) { return e.kind == kind && e.recipient == owner; });
    return e == r.events.end() ? nullptr : &*e;
}

void bombardment_orders_and_targets()
{
    auto s = arena({C::LadyFingerBomb});
    s.stars = {{1,"Target",{0,0}}};
    Planet p; p.id = 1; p.star = 1; p.owner = 2; p.population = 100000; p.industry = 20; p.mines = 20;
    p.radar = PlanetaryRadarLevel::Full; p.homeworld = true;
    s.planets = {p};
    assert(!event(TurnProcessor{}.process_with_events(s,{}),GameEventKind::Bombardment));
    auto r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::Bombardment}}}});
    assert(event(r,GameEventKind::Bombardment) && event(r,GameEventKind::Bombardment,2));
    assert(!event(r,GameEventKind::Bombardment,3));
    assert(event(r,GameEventKind::Bombardment)->deliveredColonists == 600);
    assert(event(r,GameEventKind::Bombardment)->quantity == 2);
    assert(r.state.planets[0].radar == PlanetaryRadarLevel::Local); // Installation hit damages the built radar.
    s.planets[0].owner = 1;
    r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::Bombardment}}}});
    assert(!event(r,GameEventKind::Bombardment));
    s.planets[0].owner = 2; s.fleets[0].position = {1,0};
    r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::Bombardment}}}});
    assert(!event(r,GameEventKind::Bombardment));
    s.fleets[0].position = {0,0}; s.planets[0].population = 100;
    r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::Bombardment}}}});
    assert(r.state.planets[0].owner == 0 && r.state.planets[0].population == 0);
    assert(event(r,GameEventKind::ColonyLost,2));
    s = arena({C::SmartBomb}); s.stars = {{1,"Target",{0,0}}}; s.planets = {p};
    s.fleets[0].task = FleetTask::Bombardment;
    resolve_bombardments(s,2);
    assert(s.planets[0].population < p.population && s.planets[0].industry == p.industry && s.planets[0].mines == p.mines);
}

void mines_crossings_laying_sweeping()
{
    auto s = arena({},ShipHullType::Cruiser);
    s.minefields = {{1,2,{30,0},100,0}}; s.nextMinefieldId = 2;
    auto& f = s.fleets[0]; f.warp = 6;
    Position end{100,0};
    assert(apply_minefield_crossing(s,f,{0,0},end));
    assert(std::abs(end.x-20)<1e-6 && f.damagePercent > 0 && s.minefields[0].mines == 50);
    s = arena(); s.fleets[0].warp = 4; s.minefields = {{1,2,{30,0},100,0}};
    end = {100,0}; assert(!apply_minefield_crossing(s,s.fleets[0],{0,0},end));
    s.fleets[0].warp = 10; s.minefields[0].owner = 1;
    assert(!apply_minefield_crossing(s,s.fleets[0],{0,0},end));
    s.minefields[0].owner = 2; s.minefields[0].kind = 2;
    assert(apply_minefield_crossing(s,s.fleets[0],{0,0},end) && s.fleets[0].damagePercent == 0);
    s = arena({C::MineDispenser50});
    auto r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::LayMines}}}});
    assert(r.state.minefields.size() == 1 && r.state.minefields[0].mines == 50);
    r = TurnProcessor{}.process_with_events(r.state,{});
    assert(r.state.minefields.size() == 1 && r.state.minefields[0].mines == 97.5);
    s = arena({C::Laser}); s.minefields = {{1,2,{0,0},50,0}}; s.nextMinefieldId = 2;
    r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::SweepMines}}}});
    assert(r.state.minefields[0].mines < 47.5);
    s = arena({},ShipHullType::Cruiser); s.minefields = {{1,2,{30,0},100,0}}; s.nextMinefieldId = 2;
    r = TurnProcessor{}.process_with_events(s,{{1,{MoveFleetOrder{1,{100,0},6}}}});
    assert(event(r,GameEventKind::MineStrike));
    assert(!r.state.fleets[0].destination && r.state.fleets[0].position.x < 30);
    // All fleets use the same boundary even after an earlier strike shrinks
    // the field. Physical vector order cannot decide who hits it.
    auto second = s.fleets[0]; second.id = 2;
    s.fleets.push_back(second); s.nextFleetId = 3;
    const std::vector<PlayerOrders> orders{{1,{MoveFleetOrder{1,{100,0},6},MoveFleetOrder{2,{100,0},6}}}};
    const auto forward = TurnProcessor{}.process_with_events(s,orders);
    std::reverse(s.fleets.begin(),s.fleets.end());
    const auto reverse = TurnProcessor{}.process_with_events(s,orders);
    for (FleetId id : {1,2}) {
        const auto find = [id](const auto& result) -> const Fleet& {
            return *std::find_if(result.state.fleets.begin(),result.state.fleets.end(),
                [id](const auto& f) { return f.id == id; });
        };
        assert(event(forward,GameEventKind::MineStrike));
        assert(!find(forward).destination && !find(reverse).destination);
        assert(same_position(find(forward).position,find(reverse).position));
        assert(find(forward).damagePercent == find(reverse).damagePercent);
    }
    assert(forward.state.minefields.empty() && reverse.state.minefields.empty());
    s = arena(); s.minefields = {{1,2,{30,0},100,0}}; s.nextMinefieldId = 2;
    r = TurnProcessor{}.process_with_events(s,{{1,{MoveFleetOrder{1,{100,0},6}}}});
    assert(event(r,GameEventKind::MineStrike) && r.state.fleets.empty()); // Destroyer armor is exhausted.
    s.fleets[0].electronics = {EmissionMode::RadioSilence,5};
    s.fleets[0].destination = Position{100,0}; s.fleets[0].warp = 6; // Route already aboard.
    r = TurnProcessor{}.process_with_events(s,{});
    assert(r.state.fleets.empty() && !event(r,GameEventKind::MineStrike));
    assert(r.state.pendingFleetLossContacts.size() == 1 && r.state.pendingFleetLossContacts[0].deliveryTurn == kAwaitingTransmission);
    assert(make_player_view(r.state,1).state.fleets.size() == 1);
    // Unseen fields do not leak through a player export.
    const auto view = make_player_view(s,1);
    assert(view.state.minefields.empty() && view.state.players[0].strategicIntel.empty());
}

void stealth_jamming_and_signals()
{
    auto s = arena({C::RhinoScanner});
    s.shipDesigns.push_back({20,2,"Hidden",ShipHullType::Destroyer,{C::FuelMizer,C::UltraStealthCloak}});
    Fleet enemy; enemy.id = 2; enemy.owner = 2; enemy.design = 20; enemy.position = {40,0}; enemy.ships = {{20,1}};
    s.fleets.push_back(enemy); s.nextFleetId = 3;
    assert(!detector_detects_fleet(s,s.fleets[0],s.fleets[1]));
    const auto hidden = make_player_view(s,1);
    assert(hidden.state.fleets.size() == 1);
    publish_fleet_telemetry(s,2); observe_strategic_objects(s,2); observe_emission_pulses(s,2); s.turn = 2; deliver_strategic_intel(s);
    assert(s.players[0].strategicIntel.size() == 1);
    const auto& signal = s.players[0].strategicIntel[0];
    assert(signal.type == StrategicObjectKind::Emission && signal.owner == 0 && signal.radius == 15);
    assert(signal.position.x != enemy.position.x);
    s.turn = 3;
    deliver_strategic_intel(s);
    assert(make_player_view(s,1).state.players[0].strategicIntel.empty());
    s.shipDesigns[1].components = {C::FuelMizer,C::RhinoScanner,C::Jammer50};
    assert(strategic_sensor_range(s,s.fleets[0]) == 25);
    assert(communication_delay_turns(s,1,{0,0}) == 1);
    s.fleets[1].electronics.mode = EmissionMode::RadioSilence;
    assert(strategic_sensor_range(s,s.fleets[0]) == 50);
    s.fleets[0].electronics.mode = EmissionMode::Passive;
    assert(strategic_sensor_range(s,s.fleets[0]) == 0);
    s.fleets[0].electronics = {}; s.fleets[1].electronics = {EmissionMode::Standard,0,true};
    s.players[0].strategicIntel.clear(); s.players[0].pendingStrategicIntel.clear();
    publish_fleet_telemetry(s,4); observe_strategic_objects(s,4); observe_emission_pulses(s,4); s.turn = 4; deliver_strategic_intel(s);
    assert(s.players[0].strategicIntel.empty()); // Jammer delays the receiver's report.
    s.turn = 5; deliver_strategic_intel(s);
    assert(std::any_of(s.players[0].strategicIntel.begin(),s.players[0].strategicIntel.end(),[](const auto& i) {
        return i.type == StrategicObjectKind::Emission && i.position.x == 90;
    }));
    assert(!submit_electronics_command(s,1,1,{EmissionMode::Standard,0,true})); // no jammer aboard
}

void countermeasure_array_protects_reception_and_flight_sweeps()
{
    auto state = arena();
    state.stars = {{1, "Headquarters", {-180, 0}}, {2, "Survey site", {0, 37}}};
    state.planets = {{.id = 1, .star = 1, .owner = 1, .population = 10'000, .homeworld = true},
                     {.id = 2, .star = 2}};
    state.shipDesigns.push_back({20, 2, "Jammer", ShipHullType::Destroyer, {C::FuelMizer, C::AreaJammer}});
    state.fleets.push_back({.id = 2, .owner = 2, .design = 20, .position = {35, 0}});
    state.nextShipDesignId = 21;
    state.nextFleetId = 3;
    const auto turn = state.turn + 1;
    const auto& receiver = state.fleets.front();
    assert(strategic_sensor_range(state, receiver, turn) == 30);
    assert(!detector_detects_fleet(state, receiver, state.fleets.back(), turn));
    const auto radio = communication_route(state, 1, receiver.position, turn);
    assert(radio.channel == SignalChannel::Slow);
    observe_fleet_sensor_sweep(state, receiver, {-5, 0}, {5, 0}, turn);
    const auto surveyed = [&] {
        return std::any_of(state.players.front().pendingSurveyReports.begin(),
            state.players.front().pendingSurveyReports.end(), [](const auto& report) { return report.star == 2; });
    };
    assert(!surveyed());
    state.shipDesigns.front().components.push_back(C::CountermeasureArray);
    assert(strategic_sensor_range(state, receiver, turn) == 40);
    assert(detector_detects_fleet(state, receiver, state.fleets.back(), turn));
    observe_fleet_sensor_sweep(state, receiver, {-5, 0}, {5, 0}, turn);
    assert(surveyed());

    auto withoutArray = state.shipDesigns.front();
    withoutArray.id = 11;
    withoutArray.components.pop_back();
    state.shipDesigns.push_back(withoutArray);
    auto& protectingFleet = state.fleets.front();
    protectingFleet.ships = {{10, 1}, {11, 8}};
    assert(sensor_interference(state, protectingFleet, turn) == 0.20);
    state.shipDesigns.front().components.push_back(C::CountermeasureArray);
    assert(sensor_interference(state, protectingFleet, turn) == 0.20);
    const auto protectedRadio = communication_route(state, 1, receiver.position, turn);
    assert(protectedRadio.channel == radio.channel && protectedRadio.receiverDelay == radio.receiverDelay
        && protectedRadio.propagationTurns == radio.propagationTurns);
    observe_reconnaissance(state, turn);
    const auto& statuses = state.players.front().pendingSensorStatus;
    const auto found = std::find_if(statuses.begin(), statuses.end(), [](const auto& status) { return status.fleet == 1; });
    assert(found != statuses.end() && found->interferencePercent == 20 && found->fastLinkJammed);
    protectingFleet.damagePercent = 100;
    assert(sensor_interference(state, protectingFleet, turn) == 0.40);
}

void silence_keeps_command_reception_and_resumes_transmissions()
{
    auto s = arena();
    auto neighbor = s.fleets[0]; neighbor.id = 2; neighbor.electronics = {EmissionMode::RadioSilence,8};
    s.fleets.push_back(neighbor); s.nextFleetId = 3;
    assert(report_transmission_turn(s,1,{0,0},2) == 2);
    std::reverse(s.fleets.begin(),s.fleets.end());
    assert(report_transmission_turn(s,1,{0,0},2) == 2);
    assert(report_transmission_turn(s,1,{0,0},2,2) == 8);
    s = arena();
    assert(!submit_electronics_command(s,2,1,{EmissionMode::RadioSilence,4}));
    assert(!submit_electronics_command(s,1,1,{EmissionMode::RadioSilence,1}));
    assert(submit_electronics_command(s,1,1,{EmissionMode::RadioSilence,4}));
    assert(!fleet_has_instant_link(s,s.fleets[0]));
    assert(submit_fleet_route_command(s,1,1,{100,0},4,{},{}));
    assert(s.fleets[0].pendingCommands.empty() && s.fleets[0].destination);
    s = TurnProcessor{}.process(s,{}); assert(s.fleets[0].position.x>0 && !fleet_transmits(s.fleets[0],s.turn));
    s = TurnProcessor{}.process(s,{}); assert(!fleet_transmits(s.fleets[0],s.turn));
    s = TurnProcessor{}.process(s,{}); assert(s.fleets[0].electronics.mode == EmissionMode::Standard);
}

void silence_hides_transmissions_but_not_active_radar_reflections()
{
    for(auto mode:{EmissionMode::Standard,EmissionMode::Passive,EmissionMode::RadioSilence}) {
        auto s=arena();
        s.shipDesigns.push_back({20,2,"Target",ShipHullType::Destroyer,{C::FuelMizer}});
        Fleet target; target.id=2; target.owner=2; target.design=20; target.ships={{20,1}};
        target.position={80,0}; target.electronics={mode,mode==EmissionMode::RadioSilence?20u:0u};
        s.fleets.push_back(target);
        assert(!detector_detects_fleet(s,s.fleets[0],s.fleets[1],2)); // R50 reflected-hull limit.
        publish_fleet_telemetry(s,2); observe_strategic_objects(s,2); observe_emission_pulses(s,2); s.turn=2; deliver_strategic_intel(s);
        const bool signal=std::any_of(s.players[0].strategicIntel.begin(),s.players[0].strategicIntel.end(),[](const auto& i){return i.type==StrategicObjectKind::Emission;});
        assert(signal==(mode==EmissionMode::Standard)); // Emission reception reaches R100.
        s.fleets[1].position={20,0};
        assert(detector_detects_fleet(s,s.fleets[0],s.fleets[1],2)); // Silence is not hull cloaking.
    }
}

void emission_interception_uses_the_built_planetary_receiver()
{
    for(auto radar:{PlanetaryRadarLevel::None,PlanetaryRadarLevel::Local,PlanetaryRadarLevel::Full}) {
        auto s=arena(); s.fleets.front().owner=2; s.fleets.front().position={80,0};
        s.stars={{1,"Receiver",{0,0}}};
        Planet colony; colony.id=1; colony.star=1; colony.owner=1; colony.population=1000;
        colony.radar=radar; colony.homeworld=true; s.planets={colony};
        assert(colony_detects_fleet(s,colony,s.fleets.front(),2)==(radar==PlanetaryRadarLevel::Full));
        publish_fleet_telemetry(s,2); observe_strategic_objects(s,2); observe_emission_pulses(s,2); s.turn=2; deliver_strategic_intel(s);
        // Full radar sees the hull, so no redundant anonymous emission marker.
        // Local R30 cannot intercept a signal at 80 ly; None has no receiver.
        assert(s.players[0].strategicIntel.empty());
        s.fleets.front().position={40,0};
        publish_fleet_telemetry(s,3); observe_strategic_objects(s,3); observe_emission_pulses(s,3); s.turn=3; deliver_strategic_intel(s);
        assert(s.players[0].strategicIntel.empty()==(radar!=PlanetaryRadarLevel::Local));
        if(radar==PlanetaryRadarLevel::Local)
            assert(s.players[0].strategicIntel.front().type==StrategicObjectKind::Emission);
        s.fleets.front().position={0,0};
        assert(colony_detects_fleet(s,colony,s.fleets.front(),3)==(radar!=PlanetaryRadarLevel::None));
    }
}

void field_science_is_finite_delayed_and_real()
{
    auto s = arena(); s.stars = {{1,"Target",{0,0}}};
    auto r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::FieldResearch}}}});
    assert(event(r,GameEventKind::ScientificData));
    assert(r.state.players[0].technology.progress[0] == 12 && r.state.players[0].fieldScience.size() == 1);
    auto repeated = TurnProcessor{}.process_with_events(r.state,{});
    assert(!event(repeated,GameEventKind::ScientificData));
    s.players[0].technology.researchActive = false;
    Planet home; home.id = 1; home.star = 2; home.owner = 1; home.population = 1000;
    // This regression exercises signal travel time from a real remote capital
    // receiver. In the new radar model population alone is not a transceiver.
    home.radar = PlanetaryRadarLevel::Full; home.homeworld = true;
    s.planets = {home}; s.stars.push_back({2,"Home",{600,0}});
    r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::FieldResearch}}}});
    // Command itself must travel out first.
    assert(r.state.players[0].technology.progress[0] == 0);
    while (r.state.turn < 6) r = TurnProcessor{}.process_with_events(r.state,{});
    assert(r.state.players[0].technology.progress[0] == 0 && !r.state.players[0].fieldScience.empty());
    assert(make_player_view(r.state,1).state.players[0].fieldScience.empty());
    while (r.state.turn < 10) r = TurnProcessor{}.process_with_events(r.state,{});
    assert(r.state.players[0].technology.progress[0] == 12);
    s = arena({C::RhinoScanner},ShipHullType::MediumTransport);
    s.wrecks = {{1,{0,0},20,{0,0,0,0,0,5}}}; s.nextWreckId = 2;
    r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::Salvage}}}});
    assert(r.state.wrecks.empty() && event(r,GameEventKind::ScientificData));
    assert(r.state.players[0].technology.levels[5] > 0);
    repeated = TurnProcessor{}.process_with_events(r.state,{});
    assert(!event(repeated,GameEventKind::ScientificData));
    s.wrecks[0].technology = {};
    r = TurnProcessor{}.process_with_events(s,{{1,{SetFleetTaskOrder{1,FleetTask::Salvage}}}});
    assert(r.state.wrecks.empty() && !event(r,GameEventKind::ScientificData));
}

void waypoint_work_starts_autonomously_and_persists()
{
    auto s = arena({C::MineDispenser50});
    s.stars = {{1,"Home",{0,0}}, {2,"Far",{600,0}}};
    Planet home; home.id=1; home.star=1; home.owner=1; home.population=1000;
    home.homeworld=true; home.radar=PlanetaryRadarLevel::Full; s.planets={home};
    s.fleets[0].electronics={EmissionMode::RadioSilence,100};
    MoveFleetOrder route{1,{256,0},8,{},{{{600,0},8,{FleetArrivalActionKind::LayMinefields}}}};
    s=TurnProcessor{}.process(s,{{1,{route}}});
    assert(s.fleets[0].task==FleetTask::None && s.minefields.empty());
    while(s.fleets[0].destination) {
        assert(s.fleets[0].task==FleetTask::None);
        s=TurnProcessor{}.process(s,{});
        assert(s.turn<30);
    }
    assert(same_position(s.fleets[0].position,{600,0}));
    assert(s.fleets[0].task==FleetTask::LayMines && s.minefields.size()==1 && s.minefields[0].mines==50);
    assert(s.fleets[0].electronics.mode==EmissionMode::RadioSilence);
    assert(!fleet_has_instant_link(s,s.fleets[0]));
    s=TurnProcessor{}.process(s,{});
    assert(s.minefields[0].mines==97.5);
    // A replacement must first reach the receiver. Work continues meanwhile.
    const auto requested=s.turn;
    assert(submit_fleet_route_command(s,1,1,{620,0},4,{},{}));
    assert(!s.fleets[0].pendingCommands.empty() && s.fleets[0].task==FleetTask::LayMines);
    const auto delivery=s.fleets[0].pendingCommands.back().deliveryTurn;
    assert(delivery>requested);
    while(s.turn<delivery) {
        s=TurnProcessor{}.process(s,{});
        assert(s.fleets[0].electronics.mode==EmissionMode::RadioSilence);
    }
    assert(s.fleets[0].task==FleetTask::None && s.fleets[0].destination);
    s=TurnProcessor{}.process(s,{});
    assert(same_position(s.fleets[0].position,{616,0}));
    // Stop clears a current task without waking its transmitter.
    s.fleets[0].position={0,0}; s.fleets[0].destination.reset(); s.fleets[0].task=FleetTask::LayMines;
    assert(submit_fleet_route_command(s,1,1,{999,0},4,{}, {},false,0,true));
    assert(s.fleets[0].task==FleetTask::None && !s.fleets[0].destination);
    assert(s.fleets[0].electronics.mode==EmissionMode::RadioSilence);
}

void all_waypoint_work_uses_ordinary_task_rules()
{
    auto s=arena({C::Laser});
    s.minefields={{1,2,{16,0},100,0},{2,1,{16,0},100,0}}; s.nextMinefieldId=3;
    auto r=TurnProcessor{}.process_with_events(s,{{1,{MoveFleetOrder{1,{16,0},4,{FleetArrivalActionKind::SweepMinefields}}}}});
    assert(r.state.fleets[0].task==FleetTask::SweepMines && r.state.minefields[0].mines<95);
    assert(r.state.minefields[1].mines==95);

    s=arena({C::LadyFingerBomb}); s.stars={{1,"Enemy",{16,0}}};
    Planet enemy; enemy.id=1; enemy.star=1; enemy.owner=2; enemy.population=100000; s.planets={enemy};
    set_survey_level(s,1,1,SurveyLevel::OrbitalSurvey,s.turn);
    r=TurnProcessor{}.process_with_events(s,{{1,{MoveFleetOrder{1,{16,0},4,{FleetArrivalActionKind::BombardColony}}}}});
    assert(r.state.fleets[0].task==FleetTask::Bombardment && r.state.planets[0].population<enemy.population);
    assert(event(r,GameEventKind::Bombardment));
    // Ownership changed after dispatch: the installed program never bombs a friendly world.
    s.fleets[0].destination=Position{16,0}; s.fleets[0].warp=4;
    s.fleets[0].arrivalAction=FleetArrivalAction{FleetArrivalActionKind::BombardColony}; s.planets[0].owner=1;
    r=TurnProcessor{}.process_with_events(s,{}); assert(!event(r,GameEventKind::Bombardment));

    s=arena(); s.stars={{1,"Study",{16,0}}};
    r=TurnProcessor{}.process_with_events(s,{{1,{MoveFleetOrder{1,{16,0},4,{FleetArrivalActionKind::FieldResearch}}}}});
    assert(r.state.fleets[0].task==FleetTask::FieldResearch && event(r,GameEventKind::ScientificData));
    auto again=TurnProcessor{}.process_with_events(r.state,{}); assert(!event(again,GameEventKind::ScientificData));
    s.fleets[0].electronics={EmissionMode::Passive};
    r=TurnProcessor{}.process_with_events(s,{{1,{MoveFleetOrder{1,{16,0},4,{FleetArrivalActionKind::FieldResearch}}}}});
    assert(r.state.fleets[0].task==FleetTask::FieldResearch && !event(r,GameEventKind::ScientificData));
    assert(r.state.fleets[0].electronics.mode==EmissionMode::Passive);

    s=arena({C::RhinoScanner},ShipHullType::MediumTransport);
    s.wrecks={{1,{16,0},20,{0,0,0,0,0,5}}}; s.nextWreckId=2;
    s.players[0].strategicIntel={{1,StrategicObjectKind::Wreck,{16,0},10,0,s.turn,s.turn,20,0}};
    r=TurnProcessor{}.process_with_events(s,{{1,{MoveFleetOrder{1,{16,0},4,{FleetArrivalActionKind::RecoverWreckage}}}}});
    assert(r.state.fleets[0].task==FleetTask::Salvage && r.state.wrecks.empty() && event(r,GameEventKind::ScientificData));
}

void work_program_validation_is_atomic_and_knowledge_based()
{
    for(const auto action:{FleetArrivalActionKind::LayMinefields,FleetArrivalActionKind::SweepMinefields,
            FleetArrivalActionKind::BombardColony,FleetArrivalActionKind::FieldResearch,FleetArrivalActionKind::RecoverWreckage}) {
        auto s=arena({C::MineDispenser50,C::Laser,C::LadyFingerBomb,C::RhinoScanner,C::CargoPod});
        s.stars={{1,"Target",{16,0}}}; Planet p; p.id=1; p.star=1; p.owner=2; p.population=10000; s.planets={p};
        set_survey_level(s,1,1,SurveyLevel::OrbitalSurvey,s.turn);
        s.players[0].strategicIntel={{1,StrategicObjectKind::Wreck,{16,0},10,0,s.turn,s.turn,20,0}};
        FleetRouteProgram invalid{{16,0},4,{action},{{{32,0},4,{}}}};
        assert(!fleet_route_tasks_valid(invalid));
        assert(!submit_fleet_route_command(s,1,1,invalid.destination,4,invalid.arrivalAction,invalid.queuedWaypoints));
        invalid.queuedWaypoints={{{32,0},4,{action}}}; invalid.arrivalAction={}; invalid.repeatOrders=true;
        assert(!fleet_route_tasks_valid(invalid));
        assert(!s.fleets[0].destination && s.fleets[0].task==FleetTask::None);
        auto noEquipment=arena({},ShipHullType::SmallFreighter);
        assert(!submit_fleet_route_command(noEquipment,1,1,{16,0},4,{action},{}));
        assert(!noEquipment.fleets[0].destination);
    }
    auto s=arena({C::LadyFingerBomb}); s.stars={{1,"Unknown",{16,0}}};
    Planet p; p.id=1; p.star=1; p.owner=2; p.population=10000; s.planets={p};
    const auto hidden=fleet_work_order_error(s,s.fleets[0],{16,0},FleetArrivalActionKind::BombardColony);
    assert(!hidden.empty()); s.planets[0].owner=3;
    assert(hidden==fleet_work_order_error(s,s.fleets[0],{16,0},FleetArrivalActionKind::BombardColony));
    assert(!submit_fleet_route_command(s,1,1,{16,0},4,{FleetArrivalActionKind::BombardColony},{}));
    set_survey_level(s,1,1,SurveyLevel::OrbitalSurvey,s.turn);
    assert(fleet_work_order_error(s,s.fleets[0],{16,0},FleetArrivalActionKind::BombardColony).empty());
    assert(submit_fleet_route_command(s,1,1,{16,0},4,{FleetArrivalActionKind::BombardColony},{}));
}

int main()
{
    countermeasure_array_protects_reception_and_flight_sweeps();
    waypoint_work_starts_autonomously_and_persists();
    all_waypoint_work_uses_ordinary_task_rules();
    work_program_validation_is_atomic_and_knowledge_based();
    bombardment_orders_and_targets(); mines_crossings_laying_sweeping(); stealth_jamming_and_signals();
    silence_keeps_command_reception_and_resumes_transmissions(); field_science_is_finite_delayed_and_real();
    silence_hides_transmissions_but_not_active_radar_reflections();
    emission_interception_uses_the_built_planetary_receiver();
}
