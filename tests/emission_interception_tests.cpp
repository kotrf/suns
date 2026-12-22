#include "suns/communications.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/campaign.hpp"
#include "suns/turn_processor.hpp"
#include <cassert>
#include <algorithm>
using namespace suns;
using C=ShipComponentType;
GameState fixture()
{
    GameState s; s.turn=10; s.wormholeRules.spawnChancePerTurn=0;
    s.players={{1,"Observer"},{2,"Sender"}};
    s.stars={{1,"HQ1",{0,0}},{2,"HQ2",{1000,0}}};
    for(auto id:{1U,2U}) {
        Planet p; p.id=id; p.star=id; p.owner=id; p.population=10000; p.homeworld=true;
        p.radar=PlanetaryRadarLevel::Full; s.planets.push_back(p);
    }
    s.shipDesigns={{1,1,"Listener",ShipHullType::Destroyer,{C::FuelMizer,C::MoleScanner}},
        {2,2,"Sender",ShipHullType::Destroyer,{C::FuelMizer,C::RhinoScanner}}};
    for(auto id:{1U,2U}) {
        Fleet f; f.id=id; f.owner=id; f.design=id; f.ships={{id,1}};
        f.position={id==1?400.0:600.0,0}; f.fuel=1000;
        s.fleets.push_back(f);
    }
    // Deliberate data-only window: no contemporaneous active-scan signature.
    s.fleets[1].electronics={EmissionMode::RadioSilence,100,false,10,10,false,false};
    s.nextFleetId=3; s.nextShipDesignId=3;
    return s;
}
void two_physical_delays_and_immutable_source()
{
    auto s=fixture();
    assert(communication_delay_turns(s,2,s.fleets[1].position)==3);
    assert(s.emissions.empty()); // UI/knowledge queries never transmit.
    publish_fleet_telemetry(s,10);
    assert(s.emissions.size()==3);
    assert(s.emissions.back().channel==SignalChannel::Slow && s.emissions.back().fleet==2);
    s.fleets.pop_back(); // A sent pulse survives destruction, with no live source lookup.
    observe_emission_pulses(s,10); observe_emission_pulses(s,11);
    assert(s.players[0].pendingStrategicIntel.empty());
    observe_emission_pulses(s,12);
    assert(s.players[0].pendingStrategicIntel.size()==1);
    const auto evidence=s.players[0].pendingStrategicIntel[0];
    assert(evidence.emission->emittedTurn==10 && evidence.observedTurn==12 && evidence.deliveryTurn==15);
    assert(evidence.emission->channel==SignalChannel::Slow && evidence.owner==0);
    assert(same_position(evidence.position,{610,10}));
    s.turn=14; deliver_strategic_intel(s); assert(s.players[0].strategicIntel.empty());
    auto report=deliver_due_player_reports(s); assert(report.empty());
    s.turn=15; deliver_strategic_intel(s); report=deliver_due_player_reports(s);
    assert(s.players[0].strategicIntel.size()==1 && report.size()==1);
    assert(report[0].emission->emittedTurn==10 && report[0].observedTurn==12 && report[0].turn==15);
    assert(!report[0].fleet && !report[0].contactOwner && !report[0].contact);
    const auto exported=make_player_view(s,1).state;
    assert(exported.emissions.empty() && exported.nextEmissionId==1);
    assert(exported.players.front().strategicIntel.front().emission->emittedTurn==10);
    observe_emission_pulses(s,13); observe_emission_pulses(s,14);
    assert(s.players[0].pendingStrategicIntel.empty()); // No repeated reception inside a filled disk.
    s.turn=16; deliver_strategic_intel(s);
    assert(make_player_view(s,1).state.players[0].strategicIntel.empty());
}
void passive_reception_waits_for_real_dispatch()
{
    auto s=fixture(); s.fleets[0].electronics.mode=EmissionMode::Passive;
    publish_fleet_telemetry(s,10); assert(s.emissions.size()==1);
    observe_emission_pulses(s,12);
    assert(s.players[0].pendingStrategicIntel.front().deliveryTurn==kAwaitingTransmission);
    assert(s.emissions.size()==1); // Listening never emits.
    s.turn=15; s.fleets[0].position={450,0}; s.fleets[0].electronics={};
    dispatch_fleet_report_outbox(s);
    const auto& evidence=s.players[0].pendingStrategicIntel.front();
    assert(evidence.deliveryTurn==18 && evidence.observedTurn==12 && evidence.emission->emittedTurn==10);
    assert(!evidence.transmissionFleet && same_position(evidence.position,{610,10}));
    assert(s.emissions.back().emittedTurn==15 && same_position(s.emissions.back().position,{450,0}));
}
void colony_forwards_silent_fleet_without_relocating_emission()
{
    auto s=fixture(); s.stars.push_back({3,"Outpost",{600,0}});
    Planet p; p.id=3; p.star=3; p.owner=2; p.population=1000; s.planets.push_back(p);
    s.fleets[1].electronics.mode=EmissionMode::Passive;
    publish_fleet_telemetry(s,10);
    assert(s.emissions.back().colony==3 && !s.emissions.back().fleet);
    assert(s.fleets[1].electronics.mode==EmissionMode::Passive);
    s.fleets[1].position={900,0}; observe_emission_pulses(s,12);
    assert(same_position(s.players[0].pendingStrategicIntel.front().position,{610,10}));
    assert(!s.players[0].pendingStrategicIntel.front().owner);
}
void actual_fast_transmission_and_command_source()
{
    auto s=fixture(); s.fleets[1].position={900,0}; s.fleets[0].position={700,0};
    assert(communication_route(s,2,{900,0}).channel==SignalChannel::Fast);
    publish_fleet_telemetry(s,10); observe_emission_pulses(s,10);
    assert(s.players[0].pendingStrategicIntel.front().emission->channel==SignalChannel::Fast);
    assert(s.players[0].pendingStrategicIntel.front().observedTurn==10);
    auto before=s.emissions.size(); observe_emission_pulses(s,10); assert(s.emissions.size()==before);
    auto quiet=fixture(); quiet.fleets[1].electronics.mode=EmissionMode::Passive;
    assert(submit_fleet_route_command(quiet,2,2,{650,0},4,{},{}));
    assert(quiet.emissions.size()==1 && same_position(quiet.emissions.front().position,{1000,0}));
    assert(quiet.fleets[1].electronics.mode==EmissionMode::Passive);
    assert(quiet.fleets[1].telemetryInTransit.empty());
    auto noScanner=fixture(); noScanner.shipDesigns[0].components={C::FuelMizer};
    publish_fleet_telemetry(noScanner,10); observe_emission_pulses(noScanner,12);
    assert(noScanner.players[0].pendingStrategicIntel.empty());
}

void expendable_probe_broadcasts_at_the_final_waypoint()
{
    auto state = fixture();
    state.stars[1].position = {680, 0};
    state.shipDesigns[1] = {2, 2, "Decoy Probe", ShipHullType::SurveyProbe, {C::FuelMizer, C::DecoyTransmitter}};
    assert(ship_design_validation_error(state.shipDesigns[1]).empty());
    state.fleets[1].electronics = {};
    const Position waypoint{560, 0};
    const FleetArrivalAction action{FleetArrivalActionKind::BroadcastDecoy};
    auto wrongHull = fixture();
    assert(!submit_fleet_route_command(wrongHull, 2, 2, waypoint, 5, action, {}));
    auto stacked = state;
    stacked.fleets[1].ships.front().count = 2;
    assert(!submit_fleet_route_command(stacked, 2, 2, waypoint, 5, action, {}));
    assert(!fleet_route_tasks_valid({waypoint, 5, action, {{{550, 0}, 5, {}}}}));
    const auto decoy = [](const EmissionPulse& pulse) { return pulse.decoyOnly; };
    const TurnProcessor processor;
    state = processor.process(state, {{2, {MoveFleetOrder{2, waypoint, 5, action}}}});
    assert(state.fleets.size() == 2 && std::none_of(state.emissions.begin(), state.emissions.end(), decoy));
    auto tachyon = state;
    tachyon.shipDesigns[0].components.insert(tachyon.shipDesigns[0].components.end(), 4, C::TachyonDetector);
    auto waiting = state;
    waiting.fleets[1].electronics.mode = EmissionMode::Passive;
    waiting = processor.process(waiting, {});
    assert(waiting.fleets.size() == 2 && same_position(waiting.fleets[1].position, waypoint));
    assert(std::none_of(waiting.emissions.begin(), waiting.emissions.end(), decoy));

    auto launch = processor.process_with_events(state, {});
    assert(launch.state.fleets.size() == 1);
    const auto pulse = std::find_if(launch.state.emissions.begin(), launch.state.emissions.end(), decoy);
    assert(pulse != launch.state.emissions.end() && pulse->fleet == 2 && same_position(pulse->position, waypoint));
    assert(std::count_if(launch.state.emissions.begin(), launch.state.emissions.end(), decoy) == 1);
    assert(std::any_of(launch.events.begin(), launch.events.end(), [](const auto& event) {
        return event.recipient == 2 && event.kind == GameEventKind::DecoyBroadcastStatus && event.quantity == 2;
    }));
    const auto echo = [year = launch.state.turn](const StrategicIntel& evidence) {
        return evidence.emission && evidence.emission->emittedTurn == year
            && same_position(evidence.position, {610, 30});
    };
    const auto& pending = launch.state.players[0].pendingStrategicIntel;
    const auto evidence = std::find_if(pending.begin(), pending.end(), echo);
    assert(evidence != pending.end() && !evidence->id && !evidence->owner && evidence->deliveryTurn > launch.state.turn);
    const auto due = evidence->deliveryTurn;
    auto view = make_player_view(launch.state, 1);
    assert(view.state.emissions.empty() && view.state.players[0].pendingStrategicIntel.empty());
    tachyon = processor.process(tachyon, {});
    assert(std::none_of(tachyon.players[0].pendingStrategicIntel.begin(), tachyon.players[0].pendingStrategicIntel.end(), echo));
    while (launch.state.turn < due) launch.state = processor.process(launch.state, {});
    view = make_player_view(launch.state, 1);
    assert(view.state.emissions.empty());
    assert(std::count_if(view.state.players[0].strategicIntel.begin(), view.state.players[0].strategicIntel.end(), echo) == 1);
    state = processor.process(launch.state, {});
    assert(std::none_of(state.players[0].strategicIntel.begin(), state.players[0].strategicIntel.end(), echo));
}

void only_strong_signals_reveal_anonymous_activity()
{
    auto state = fixture();
    state.players[0].technology.levels[std::size_t(ResearchField::Electronics)] = 8;
    state.fleets[0].position = {510, 0};
    auto weak = state;
    weak.fleets[0].position = {440, 0};
    auto earlyTechnology = state;
    earlyTechnology.players[0].technology.levels[std::size_t(ResearchField::Electronics)] = 7;
    const auto detect = [](GameState& s, std::uint64_t observedTurn) {
        record_scan_transmission(s, s.fleets[1], s.turn);
        publish_fleet_telemetry(s, s.turn);
        observe_emission_pulses(s, observedTurn);
    };
    const auto activity = [](const GameState& s, SignalChannel channel) {
        const auto& evidence = s.players[0].pendingStrategicIntel;
        const auto observation = std::find_if(evidence.begin(), evidence.end(), [channel](const auto& e) {
            return e.emission && e.emission->channel == channel && same_position(e.position, {610, 10});
        });
        assert(observation != evidence.end() && !observation->owner && !observation->id);
        return observation->emission->activity;
    };
    detect(state, 11);
    assert(activity(state, SignalChannel::Slow) == SignalActivity::RadioTraffic);
    assert(activity(state, SignalChannel::Fast) == SignalActivity::ActiveElectronics);
    detect(weak, 12);
    assert(activity(weak, SignalChannel::Slow) == SignalActivity::Unclassified);
    detect(earlyTechnology, 11);
    assert(activity(earlyTechnology, SignalChannel::Slow) == SignalActivity::Unclassified);

    auto mixed = fixture();
    mixed.stars[1].position = {700, 0};
    mixed.fleets[0].position = {510, 0};
    mixed.fleets[1].electronics = {};
    mixed.players[0].technology.levels[std::size_t(ResearchField::Electronics)] = 8;
    publish_fleet_telemetry(mixed, mixed.turn);
    observe_emission_pulses(mixed, mixed.turn + 1);
    assert(activity(mixed, SignalChannel::Fast) == SignalActivity::Mixed);
}

void late_classification_survives_the_first_alert()
{
    for (const bool silent : {false, true}) {
        auto state = fixture();
        const Position area{210, 10};
        state.players[0].technology.levels[std::size_t(ResearchField::Electronics)] = 8;
        state.fleets[0].position = {285, 0};
        state.fleets[1].position = {200, 0};
        record_scan_transmission(state, state.fleets[1], 10);
        state.fleets.pop_back(); // Isolate receipt ordering from simultaneous hull detection.
        if (silent) {
            state.fleets[0].electronics.mode = EmissionMode::Passive;
            auto secondReceiver = state.fleets[0];
            secondReceiver.id = state.nextFleetId++;
            state.fleets.push_back(secondReceiver);
        }
        observe_emission_pulses(state, 10);
        auto& player = state.players.front();
        assert(player.pendingStrategicIntel.size() == (silent ? 3 : 2));
        assert(player.pendingPlayerReports.size() == player.pendingStrategicIntel.size());
        deliver_strategic_intel(state);
        const auto alert = deliver_due_player_reports(state);
        assert(alert.size() == 1 && alert[0].emission->activity == SignalActivity::Unclassified);
        assert(player.strategicIntel.size() == 1 && player.strategicIntel[0].emission->activity == SignalActivity::Unclassified);
        const auto reported = make_player_view(state, 1);
        assert(reported.state.players.front().pendingStrategicIntel.empty());
        assert(reported.state.players.front().pendingPlayerReports.empty());
        state.turn = 11;
        deliver_strategic_intel(state);
        assert(deliver_due_player_reports(state).empty());
        assert(make_player_view(state, 1).state.players.front().strategicIntel.empty());
        if (silent) {
            // The second listener reaches a friendly colony first. The original
            // listener still has its copy aboard and stays in Passive.
            state.turn = 13;
            state.fleets.back().position = {0, 0};
            dispatch_fleet_report_outbox(state);
        } else {
            state.turn = 12;
        }
        deliver_strategic_intel(state);
        const auto refinement = deliver_due_player_reports(state);
        assert(refinement.size() == 1 && refinement[0].emission->activity == SignalActivity::ActiveElectronics);
        assert(refinement[0].observedTurn == 10 && refinement[0].emission->emittedTurn == 10);
        assert(refinement[0].turn == state.turn && same_position(refinement[0].position, area));
        assert(player.strategicIntel.size() == 1 && player.strategicIntel[0].emission->activity == SignalActivity::ActiveElectronics);
        assert(!player.strategicIntel[0].owner && !player.strategicIntel[0].id);
        assert(player.pendingStrategicIntel.empty() && player.pendingPlayerReports.empty());
    }
}

void a_hull_contact_does_not_hide_a_classified_signal()
{
    auto state = fixture();
    state.players[0].technology.levels[std::size_t(ResearchField::Electronics)] = 8;
    state.fleets[1].position = {485, 0};
    assert(detector_detects_fleet(state, state.fleets[0], state.fleets[1]));
    record_scan_transmission(state, state.fleets[1], 10);
    auto earlyTechnology = state;
    earlyTechnology.players[0].technology.levels[std::size_t(ResearchField::Electronics)] = 7;
    observe_emission_pulses(earlyTechnology, 10);
    assert(earlyTechnology.players[0].pendingStrategicIntel.empty());
    observe_emission_pulses(state, 10);
    const auto& pending = state.players[0].pendingStrategicIntel;
    assert(pending.size() == 1 && pending.front().emission->activity == SignalActivity::ActiveElectronics);
    assert(pending.front().deliveryTurn == 13 && same_position(pending.front().position, {490, 10}));
    state.turn = 13;
    deliver_strategic_intel(state);
    const auto reports = deliver_due_player_reports(state);
    assert(reports.size() == 1 && !reports[0].fleet && !reports[0].contactOwner);
    assert(reports[0].emission->activity == SignalActivity::ActiveElectronics);
    assert(state.players[0].strategicIntel.front().emission->activity == SignalActivity::ActiveElectronics);
}

void late_interception_uses_received_evidence_after_the_marker_expires()
{
    for (const bool classifiedFirst : {true, false}) {
        auto state = fixture();
        state.fleets.pop_back();
        state.players[0].technology.levels[std::size_t(ResearchField::Electronics)] = 8;
        state.stars[0].position = {classifiedFirst ? 100.0 : 160.0, 0};
        state.fleets[0].position = {classifiedFirst ? 310.0 : 460.0, 0};
        state.shipDesigns[0].components.back() = classifiedFirst ? C::GazelleScanner : C::PeerlessScanner;
        EmissionPulse pulse;
        pulse.id = state.nextEmissionId++;
        pulse.owner = 2;
        pulse.emittedTurn = 10;
        pulse.channel = SignalChannel::Slow;
        pulse.maximumRange = 1000;
        pulse.activity = SignalActivity::RadioTraffic;
        state.emissions.push_back(pulse);
        const auto intercept = [&](std::uint64_t year) {
            state.turn = year;
            observe_emission_pulses(state, year);
            deliver_strategic_intel(state);
            return deliver_due_player_reports(state);
        };
        const auto firstYear = classifiedFirst ? 11U : 12U;
        const auto first = intercept(firstYear);
        assert(first.size() == 1 && first[0].turn == firstYear && same_position(first[0].position, {10, 10}));
        assert(first[0].emission->activity == (classifiedFirst ? SignalActivity::RadioTraffic : SignalActivity::Unclassified));
        assert(intercept(firstYear + 1).empty());
        assert(make_player_view(state, 1).state.players.front().strategicIntel.empty());

        const auto late = intercept(firstYear + 2);
        const auto signal = std::find_if(state.emissions.begin(), state.emissions.end(), [&](const auto& item) {
            return item.id == pulse.id;
        });
        assert(signal != state.emissions.end() && signal->receipts.size() == 2);
        const auto view = make_player_view(state, 1);
        const auto& markers = view.state.players.front().strategicIntel;
        if (classifiedFirst) {
            assert(late.empty() && markers.empty());
        } else {
            assert(late.size() == 1 && late[0].emission->activity == SignalActivity::RadioTraffic);
            assert(markers.size() == 1 && markers[0].emission->activity == SignalActivity::RadioTraffic);
            assert(markers[0].emission->emittedTurn == 10);
        }
        assert(intercept(18).empty());
        assert(state.players.front().strategicIntel.empty());
    }
}

GameState direction_finding_fixture(SignalChannel channel, bool decoy = false)
{
    auto state = fixture();
    state.players.front().technology.levels[std::size_t(ResearchField::Electronics)] = 12;
    state.planets.front().radar = PlanetaryRadarLevel::None;
    state.fleets.front().position = {522, 31};
    state.fleets.back().position = {612, 31};
    auto second = state.fleets.front();
    second.id = state.nextFleetId++;
    second.position = {612, 121};
    state.fleets.push_back(second);
    state.emissions.push_back({.id = state.nextEmissionId++, .owner = 2, .position = {612, 31},
        .emittedTurn = state.turn, .channel = channel, .maximumRange = 650,
        .deceptionStrength = decoy ? kDecoyPulseStrength : 0, .fleet = 2,
        .decoyOnly = decoy, .activity = SignalActivity::RadioTraffic});
    return state;
}

void independent_bearings_wait_for_both_reports()
{
    for (const auto channel : {SignalChannel::Fast, SignalChannel::Slow}) {
        auto state = direction_finding_fixture(channel);
        const auto emitted = state.turn;
        const auto observed = emitted + (channel == SignalChannel::Slow);
        const auto first = fleet_report_delivery_turn(state, 1, state.fleets.front().position, observed, 1);
        const auto second = fleet_report_delivery_turn(state, 1, state.fleets.back().position, observed, 3);
        assert(first < second);
        if (channel == SignalChannel::Slow) {
            observe_emission_pulses(state, emitted);
            assert(state.players.front().pendingStrategicIntel.empty());
        }
        state.fleets[1].position = {900, 100};
        observe_emission_pulses(state, observed);
        const auto& pending = state.players.front().pendingStrategicIntel;
        assert(pending.size() == 2);
        const auto fine = std::find_if(pending.begin(), pending.end(), [](const auto& reading) {
            return reading.radius == kLocalizedEmissionRadiusLy;
        });
        assert(fine != pending.end() && fine->deliveryTurn == second);

        state.turn = first;
        deliver_strategic_intel(state);
        auto events = deliver_due_player_reports(state);
        assert(events.size() == 1 && events.front().quantity == 15);
        assert(events.front().position == Position(610, 30));
        assert(make_player_view(state, 1).state.players.front().strategicIntel.front().radius == 15);
        const auto emitters = state.emissions.size();
        state.turn = second;
        deliver_strategic_intel(state);
        events = deliver_due_player_reports(state);
        const auto received = make_player_view(state, 1).state;
        assert(events.size() == 1 && events.front().quantity == kLocalizedEmissionRadiusLy);
        const auto& report = events.front();
        assert(report.position == Position(615, 35) && report.position != state.fleets[1].position);
        assert(!report.fleet && !report.contactOwner && !report.contact && report.turn == second);
        assert(report.emission->channel == channel && report.emission->emittedTurn == emitted);
        assert(received.players.front().strategicIntel.size() == 1);
        assert(received.players.front().strategicIntel.front().radius == kLocalizedEmissionRadiusLy);
        assert(received.emissions.empty() && state.emissions.size() == emitters);
    }
}

void same_epoch_bearings_respect_geometry_silence_and_decoys()
{
    const auto hasFine = [](const GameState& state) {
        const auto& packets = state.players.front().pendingStrategicIntel;
        return std::any_of(packets.begin(), packets.end(), [](const auto& packet) {
            return packet.radius == kLocalizedEmissionRadiusLy;
        });
    };
    auto coLocated = direction_finding_fixture(SignalChannel::Fast);
    coLocated.fleets.back().position = coLocated.fleets.front().position;
    observe_emission_pulses(coLocated, coLocated.turn);
    assert(!hasFine(coLocated));

    auto aligned = direction_finding_fixture(SignalChannel::Fast);
    aligned.fleets.back().position = {700, 31};
    observe_emission_pulses(aligned, aligned.turn);
    assert(!hasFine(aligned));

    auto silent = direction_finding_fixture(SignalChannel::Fast);
    silent.fleets.back().electronics.mode = EmissionMode::Passive;
    observe_emission_pulses(silent, silent.turn);
    assert(!hasFine(silent));
    const auto& reports = silent.players.front().pendingStrategicIntel;
    assert(std::any_of(reports.begin(), reports.end(), [](const auto& report) {
        return report.deliveryTurn == kAwaitingTransmission;
    }));

    auto early = direction_finding_fixture(SignalChannel::Fast);
    early.players.front().technology.levels[std::size_t(ResearchField::Electronics)] = 11;
    observe_emission_pulses(early, early.turn);
    assert(!hasFine(early));

    auto falseSignal = direction_finding_fixture(SignalChannel::Fast, true);
    observe_emission_pulses(falseSignal, falseSignal.turn);
    assert(hasFine(falseSignal));
    const auto& packets = falseSignal.players.front().pendingStrategicIntel;
    for (const auto& reading : packets) {
        assert(!reading.id && !reading.owner);
        assert(distance_between(reading.position, {652, 51}) <= reading.radius);
        assert(distance_between(reading.position, {612, 31}) > reading.radius);
    }

    auto sameDue = direction_finding_fixture(SignalChannel::Fast);
    sameDue.stars.front().position = {590, 45};
    observe_emission_pulses(sameDue, sameDue.turn);
    assert(hasFine(sameDue));
    ++sameDue.turn;
    deliver_strategic_intel(sameDue);
    auto delivered = deliver_due_player_reports(sameDue);
    std::erase_if(delivered, [](const auto& event) { return event.recipient != 1; });
    assert(delivered.size() == 1 && delivered.front().quantity == kLocalizedEmissionRadiusLy);
}

void an_extra_receiver_preserves_a_valid_pair()
{
    auto state = direction_finding_fixture(SignalChannel::Fast);
    state.fleets.front().position = {672, 36};
    state.fleets.back().position = {653, 80};
    state.fleets[1].position = {900, 100};
    for (const bool extraReceiver : {false, true}) {
        auto observed = state;
        if (extraReceiver) {
            auto extra = observed.fleets.front();
            extra.id = observed.nextFleetId++;
            extra.position = {685, 62};
            observed.fleets.push_back(extra);
        }
        observe_emission_pulses(observed, observed.turn);
        const auto& readings = observed.players.front().pendingStrategicIntel;
        assert(readings.size() == 1 && readings.front().radius == kLocalizedEmissionRadiusLy);
        assert(readings.front().deliveryTurn == 15);
    }
}

void later_bearings_refine_a_delivered_coarse_reading()
{
    for (const bool secondTransmits : {false, true}) {
        auto state = direction_finding_fixture(SignalChannel::Slow);
        state.stars.front().position = {672, 31};
        state.planets.front().radar = PlanetaryRadarLevel::Full;
        state.shipDesigns.front().components.back() = C::PeerlessScanner;
        state.fleets.front().position = {810, 31};
        state.fleets.back().position = {612, 230};
        state.fleets.erase(state.fleets.begin() + 1);
        if (!secondTransmits) state.fleets.back().electronics.mode = EmissionMode::Passive;
        const auto reportsOfOriginal = [&] {
            deliver_strategic_intel(state);
            auto reports = deliver_due_player_reports(state);
            std::erase_if(reports, [](const auto& report) {
                return report.recipient != 1 || !report.emission
                    || report.emission->emittedTurn != 10 || report.emission->channel != SignalChannel::Slow;
            });
            return reports;
        };

        state.turn = 11;
        observe_emission_pulses(state, state.turn);
        const auto early = reportsOfOriginal();
        assert(early.size() == 1 && early.front().quantity == 15);

        state.turn = 12;
        observe_emission_pulses(state, state.turn);
        const auto later = reportsOfOriginal();
        const auto sentReadings = std::count_if(state.emissions.begin(), state.emissions.end(), [](const auto& pulse) {
            return pulse.owner == 1 && pulse.emittedTurn == 12;
        });
        if (secondTransmits) {
            assert(later.size() == 1 && later.front().quantity == kLocalizedEmissionRadiusLy);
            assert(later.front().observedTurn == 12 && later.front().turn == 12);
            assert(sentReadings == 2);
        } else {
            assert(later.empty() && sentReadings == 0);
        }
    }
}

void nearby_emissions_keep_their_distinct_refined_areas()
{
    for (const bool reverse : {false, true}) {
        auto state = direction_finding_fixture(SignalChannel::Fast);
        state.fleets.front().position = {550, 31};
        state.fleets.back().position = {612, 100};
        state.fleets[1].position = {900, 100};
        state.emissions.front().position = {601, 21};
        state.emissions.front().activity = SignalActivity::ActiveElectronics;
        auto second = state.emissions.front();
        second.id = state.nextEmissionId++;
        second.position = {619, 39};
        state.emissions.push_back(second);
        if (reverse) std::reverse(state.emissions.begin(), state.emissions.end());

        observe_emission_pulses(state, state.turn);
        const auto delivered = [&](std::uint64_t turn) {
            state.turn = turn;
            deliver_strategic_intel(state);
            auto reports = deliver_due_player_reports(state);
            std::erase_if(reports, [](const auto& report) { return report.recipient != 1; });
            return reports;
        };

        const auto coarse = delivered(14);
        assert(coarse.size() == 1 && coarse.front().quantity == 15);
        assert(coarse.front().position == Position(610, 30));
        const auto refined = delivered(15);
        assert(refined.size() == 2 && refined.front().id != refined.back().id);
        const auto view = make_player_view(state, 1);
        const auto& markers = view.state.players.front().strategicIntel;
        assert(markers.size() == 2);
        for (const auto center : {Position{605, 25}, Position{615, 35}}) {
            assert(std::any_of(refined.begin(), refined.end(), [&](const auto& report) {
                return report.position == center && report.quantity == kLocalizedEmissionRadiusLy;
            }));
            assert(std::any_of(markers.begin(), markers.end(), [&](const auto& marker) {
                return marker.position == center && marker.radius == kLocalizedEmissionRadiusLy;
            }));
        }
    }
}

int main()
{
    independent_bearings_wait_for_both_reports();
    same_epoch_bearings_respect_geometry_silence_and_decoys();
    an_extra_receiver_preserves_a_valid_pair();
    later_bearings_refine_a_delivered_coarse_reading();
    nearby_emissions_keep_their_distinct_refined_areas();
    two_physical_delays_and_immutable_source(); passive_reception_waits_for_real_dispatch();
    colony_forwards_silent_fleet_without_relocating_emission(); actual_fast_transmission_and_command_source();
    expendable_probe_broadcasts_at_the_final_waypoint();
    only_strong_signals_reveal_anonymous_activity();
    late_classification_survives_the_first_alert();
    a_hull_contact_does_not_hide_a_classified_signal();
    late_interception_uses_received_evidence_after_the_marker_expires();
}
