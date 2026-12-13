#include "suns/orbital_habitats.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/communications.hpp"
#include "suns/interstellar_medium.hpp"
#include "fleet_sensor_sweep.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <tuple>

namespace suns {
namespace {
struct Receiver {
    Position position;
    FleetId fleet{};
    PlanetId colony{};
    double range{}, tachyon{}, interference{};
    bool passive{};
    double nominal{};
    bool fastLinkJammed{};
    bool wakeOnContact{};
    struct Dispatch {
        FleetId carrier{};
        CommunicationRoute route;
    };
    std::optional<Dispatch> dispatch{};
};

template<class Report>
void schedule_report(const GameState& s, PlayerId owner, const Receiver& receiver, std::uint64_t turn, Report& report)
{
    if (receiver.dispatch) {
        const auto& [carrier, route] = *receiver.dispatch;
        report.transmissionFleet = carrier;
        report.deliveryTurn = carrier ? kAwaitingTransmission : turn + route.propagationTurns + route.receiverDelay;
    } else {
        // A one-off scan or a read-only preview needs only the delivery time.
        report.transmissionFleet = held_report_source(s, owner, receiver.position, turn, receiver.fleet);
        report.deliveryTurn = report.transmissionFleet ? kAwaitingTransmission
            : turn + communication_delay_turns(s, owner, receiver.position, turn);
    }
}

bool newer(const ReconContact& a,const ReconContact& b)
{
    return a.observedTurn>b.observedTurn || (a.observedTurn==b.observedTurn
        && (a.lost>b.lost || (a.lost==b.lost && (a.quality>b.quality || (a.quality==b.quality && a.uncertainty<b.uncertainty)))));
}
std::vector<Receiver> receivers(const GameState& s,PlayerId owner,std::uint64_t turn, bool measureRadio = false)
{
    const CommunicationQueryScope communicationScope(s);
    std::set<std::pair<FleetId, PlanetId>> previouslyJammed;
    if (const auto* player = measureRadio ? find_player(s, owner) : nullptr)
        for (const auto& status : player->observedSensorStatus)
            if (status.fastLinkJammed) previouslyJammed.emplace(status.fleet, status.colony);
    std::vector<Receiver> result;
    for(const auto& p:s.planets) if(p.owner==owner && total_colony_population(p))
        if(const auto* star=find_star(s,p.star)) {
            const double nominal = planetary_radar_range(p.radar);
            if (!nominal && !measureRadio) continue;
            const bool fastJammed = measureRadio && fast_communication_jammed_at(s, owner, star->position, turn);
            if (!nominal && !fastJammed && !previouslyJammed.contains({0, p.id})) continue;
            const double jam=sensor_interference(s,owner,star->position,turn);
            result.push_back({star->position, 0, p.id, nominal * (1-jam) * medium_active_sensor_factor(s, star->position),
                0, jam, false, nominal, fastJammed});
        }
    for(const auto& f:s.fleets) if(f.owner==owner) {
        const bool hasScanner = fleet_has_scanner(s, f);
        if (!hasScanner && !measureRadio) continue;
        const bool fastJammed = measureRadio && fast_communication_jammed_at(s, owner, f.position, turn);
        if (!hasScanner && !fastJammed && !previouslyJammed.contains({f.id, 0})) continue;
        const bool passive=!fleet_active_sensors(f,turn);
        const double jam=sensor_interference(s,owner,f.position,turn);
        const double nominal = fleet_sensor_range(s, f);
        result.push_back({f.position, f.id, 0, nominal * (1-jam) * (passive ? 1 : medium_active_sensor_factor(s, f.position)),
            fleet_tachyon_fraction(s, f), jam, passive, nominal, fastJammed, f.electronics.wakeOnContactOrCombat});
    }
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){return std::tuple{bool(a.fleet),a.colony,a.fleet}<std::tuple{bool(b.fleet),b.colony,b.fleet};});
    return result;
}
bool live_receiver_allowed(const GameState& s,PlayerId owner,const Receiver& r)
{
    if(!r.fleet) return true;
    if(std::any_of(s.wormholeTransits.begin(),s.wormholeTransits.end(),[&](const auto& t){return t.lastContact.id==r.fleet
        && t.lastContact.owner==owner && t.status!=WormholeTransitStatus::EmergenceConfirmed && t.status!=WormholeTransitStatus::PresumedLost;})) return false;
    const auto* player=find_player(s,owner);
    return player && std::none_of(player->pendingPlayerReports.begin(),player->pendingPlayerReports.end(),[&](const auto& report){return report.battle && report.deliveryTurn>s.turn
        && std::any_of(report.battle->units.begin(),report.battle->units.end(),[&](const auto& u){return u.owner==owner && u.fleet==r.fleet;});});
}
SensorStatus sensor_status(const GameState& s,PlayerId owner,const Receiver& r,std::uint64_t turn)
{
    SensorStatus status; status.fleet=r.fleet; status.colony=r.colony; status.position=r.position;
    status.observedTurn=turn;
    schedule_report(s, owner, r, turn, status);
    status.interferencePercent=std::uint8_t(std::lround(r.interference*100));
    status.fastLinkJammed = r.fastLinkJammed;
    status.nominalRange=r.nominal; status.activeRange=r.passive?0:r.range;
    const auto passiveBase=r.nominal*(1-r.interference);
    status.passiveRange=passiveBase*0.25; status.emissionRange=passiveBase*2;
    return status;
}
std::optional<ReconContact> observe(const GameState& s,PlayerId owner,const Fleet& target,const Receiver& receiver,
    std::uint64_t turn,bool tracked,ContactQuality held=ContactQuality::Probable)
{
    // A player export's anonymous fleet placeholders are evidence, never truth to rescan.
    if(receiver.range<=0 || target.id==receiver.fleet || target.owner==0 || (!target.design && target.ships.empty())) return {};
    const double range=fleet_detection_range(s,target,receiver.range*(receiver.passive?1:medium_active_path_factor(s,receiver.position,target.position)),receiver.tachyon,receiver.passive,turn);
    const double distance=distance_between(receiver.position,target.position);
    if(range<=0 || distance>range*(tracked?1.10:1.0)+1e-6) return {};
    const auto* player=find_player(s,owner); if(!player) return {};
    const auto electronics=player->technology.levels[std::size_t(ResearchField::Electronics)];
    ContactQuality quality=ContactQuality::Probable;
    const double ratio=distance/range;
    if(!receiver.passive && ratio<=0.70) quality=ContactQuality::Confirmed;
    if(!receiver.passive && ratio<=0.25 && electronics>=3 && receiver.interference<=0.25) quality=ContactQuality::Identified;
    if(receiver.passive && ratio<=0.25 && electronics>=6 && receiver.tachyon>=0.5) quality=ContactQuality::Confirmed;
    // Hysteresis also covers classification boundaries, without random flicker.
    if(tracked && held>=ContactQuality::Confirmed && !receiver.passive && ratio<=0.77 && quality==ContactQuality::Probable) quality=ContactQuality::Confirmed;
    if(tracked && held==ContactQuality::Identified && !receiver.passive && ratio<=0.275 && electronics>=3 && receiver.interference<=0.25) quality=ContactQuality::Identified;
    ReconContact c; c.fleet=target.id; c.owner=quality==ContactQuality::Probable?0:target.owner;
    c.quality=quality; c.sensor=receiver.passive?ContactSensor::Passive:ContactSensor::Active;
    c.observedTurn=c.lastSeenTurn=turn; c.sourceFleet=receiver.fleet; c.sourceColony=receiver.colony;
    c.jammed=receiver.interference>0;
    c.position=target.position;
    const double grid=quality==ContactQuality::Probable?10:quality==ContactQuality::Confirmed && ratio>0.25?2:0;
    if(grid) { c.position={std::floor(target.position.x/grid)*grid+grid/2,std::floor(target.position.y/grid)*grid+grid/2}; c.uncertainty=grid*0.75; }
    if(quality!=ContactQuality::Probable) for(const auto& star:s.stars) if(same_position(star.position,target.position)) {
        c.star=star.id; c.position=star.position; break;
    }
    const double mass=fleet_gross_mass(s,target), error=quality==ContactQuality::Probable?0.5:0.25;
    c.massMinimum=std::max(0.0,std::floor(mass*(1-error)/10)*10);
    c.massMaximum=std::ceil(mass*(1+error)/10)*10;
    if(quality==ContactQuality::Identified) {
        c.shipCount=fleet_ship_count(target);
        for(const auto& stack:fleet_ship_stacks(target)) if(const auto* design=find_ship_design(s,stack.design)) c.hulls.push_back(design->hull);
        std::sort(c.hulls.begin(),c.hulls.end()); c.hulls.erase(std::unique(c.hulls.begin(),c.hulls.end()),c.hulls.end());
    }
    schedule_report(s, owner, receiver, turn, c);
    return c;
}
void stage(Player& player,ReconContact c,std::optional<PlayerReportKind> event)
{
    // Keep different observation years if an older snapshot will arrive earlier.
    const auto same=[&](const auto& old){return old.fleet==c.fleet && old.observedTurn==c.observedTurn;};
    auto old=std::find_if(player.pendingEnemyContacts.begin(),player.pendingEnemyContacts.end(),same);
    if(old==player.pendingEnemyContacts.end()) player.pendingEnemyContacts.push_back(c);
    else if(c.deliveryTurn<old->deliveryTurn || (c.deliveryTurn==old->deliveryTurn && newer(c,*old))) *old=c;
    if(!event) return;
    if(std::any_of(player.pendingPlayerReports.begin(),player.pendingPlayerReports.end(),[&](const auto& r){return r.kind==*event && r.fleet==c.fleet && r.observedTurn==c.observedTurn;})) return;
    PendingPlayerReport report; report.kind=*event; report.observedTurn=c.observedTurn; report.deliveryTurn=c.deliveryTurn;
    report.fleet=c.fleet; report.star=c.star; report.contactPosition=c.position; report.contactOwner=c.owner; report.contact=c;
    report.transmissionFleet=c.transmissionFleet;
    player.pendingPlayerReports.push_back(std::move(report));
}
}
const char* contact_quality_name(ContactQuality q)
{ return q==ContactQuality::Identified?"Identified":q==ContactQuality::Confirmed?"Confirmed":"Probable"; }
bool recon_contact_valid(const ReconContact& c)
{
    if(!c.fleet || c.quality>ContactQuality::Identified || c.sensor>ContactSensor::Passive
        || !c.observedTurn || !c.lastSeenTurn || c.lastSeenTurn>c.observedTurn || c.deliveryTurn<c.observedTurn
        || (!c.sourceFleet && !c.sourceColony) || (c.sourceFleet && c.sourceColony)
        || !std::isfinite(c.position.x) || !std::isfinite(c.position.y)
        || !std::isfinite(c.uncertainty) || c.uncertainty<0 || c.uncertainty>10000
        || !std::isfinite(c.massMinimum) || !std::isfinite(c.massMaximum) || c.massMinimum<0 || c.massMaximum<c.massMinimum
        || c.massMaximum>1e15 || (c.quality==ContactQuality::Probable && (c.owner || c.star))
        || (c.quality!=ContactQuality::Probable && !c.owner)
        || (c.quality!=ContactQuality::Identified && (c.shipCount || !c.hulls.empty()))
        || (c.quality==ContactQuality::Identified && (!c.shipCount || c.hulls.empty() || c.uncertainty))) return false;
    return c.hulls.size()<=std::size_t(ShipHullType::SurveyProbe)+1 && std::is_sorted(c.hulls.begin(),c.hulls.end())
        && std::adjacent_find(c.hulls.begin(),c.hulls.end())==c.hulls.end()
        && std::all_of(c.hulls.begin(),c.hulls.end(),[](auto h){return h>=ShipHullType::Scout && h<=ShipHullType::SurveyProbe;});
}
Fleet recon_contact_fleet(const ReconContact& c,std::uint64_t currentTurn)
{
    Fleet f; f.id=c.fleet; f.owner=c.owner; f.design=0; f.fuel=0; f.warp=0;
    f.name=std::string(contact_quality_name(c.quality))+" contact "+std::to_string(c.fleet);
    if(c.lastSeenTurn<currentTurn) f.name+=" [age "+std::to_string(currentTurn-c.lastSeenTurn)+"]";
    f.position=c.position; f.telemetry.observedTurn=c.lastSeenTurn; f.telemetry.position=c.position; f.telemetry.warp=0;
    return f;
}

std::vector<ReconContact> known_enemy_contacts(const GameState& s,PlayerId owner)
{
    const auto* player=find_player(s,owner); if(!player) return {};
    auto result=player->enemyContacts;
    // Connected measurements are available immediately, including the first planning boundary.
    const auto sensors=receivers(s,owner,s.turn);
    for(const auto& target:s.fleets) for(const auto& receiver:sensors) {
        if(target.owner==owner) continue;
        if(!live_receiver_allowed(s,owner,receiver)) continue;
        const auto prior=std::find_if(player->observedEnemyFleets.begin(),player->observedEnemyFleets.end(),[&](const auto& x){return x.fleet==target.id && x.reportingFleet==receiver.fleet && x.reportingColony==receiver.colony;});
        auto c=observe(s,owner,target,receiver,s.turn,prior!=player->observedEnemyFleets.end(),prior!=player->observedEnemyFleets.end()?prior->observation.quality:ContactQuality::Probable);
        if(!c || c->deliveryTurn!=s.turn) continue;
        auto old=std::find_if(result.begin(),result.end(),[&](const auto& x){return x.fleet==c->fleet;});
        if(old==result.end()) result.push_back(*c); else if(newer(*c,*old)) *old=*c;
    }
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.fleet<b.fleet;});
    return result;
}
bool sensor_status_valid(const SensorStatus& x)
{
    return bool(x.fleet)!=bool(x.colony) && x.observedTurn && x.deliveryTurn>=x.observedTurn && x.interferencePercent<=75
        && std::isfinite(x.position.x) && std::isfinite(x.position.y)
        && std::isfinite(x.nominalRange) && x.nominalRange>=0 && x.nominalRange<=10000
        && std::isfinite(x.activeRange) && x.activeRange>=0 && x.activeRange<=x.nominalRange
        && std::isfinite(x.passiveRange) && x.passiveRange>=0 && x.passiveRange<=x.nominalRange*0.25
        && std::isfinite(x.emissionRange) && x.emissionRange>=0 && x.emissionRange<=x.nominalRange*2;
}
std::vector<SensorStatus> known_sensor_status(const GameState& s,PlayerId owner)
{
    const auto* player=find_player(s,owner); if(!player) return {};
    if (s.mediumObserver) return player->sensorStatus;
    auto result=player->sensorStatus;
    for(const auto& receiver:receivers(s,owner,s.turn,true)) {
        if(!live_receiver_allowed(s,owner,receiver)) continue;
        const auto status=sensor_status(s,owner,receiver,s.turn);
        if(status.deliveryTurn!=s.turn) continue;
        auto old=std::find_if(result.begin(),result.end(),[&](const auto& x){return x.fleet==status.fleet && x.colony==status.colony;});
        if(old==result.end()) result.push_back(status); else if(status.observedTurn>=old->observedTurn) *old=status;
    }
    return result;
}

bool fleet_fitting_observation_valid(const FleetFittingObservation& observation)
{
    if (!observation.fleet || !observation.owner || !observation.observedTurn || observation.designs.empty())
        return false;
    return std::all_of(observation.designs.begin(), observation.designs.end(), [&](const auto& fit) {
        if (fit.hull > ShipHullType::SurveyProbe || fit.placements.empty()) return false;
        ShipDesign design{.owner = observation.owner, .name = "Observed fitting", .hull = fit.hull, .placements = fit.placements};
        for (const auto& entry : fit.placements) design.components.push_back(entry.component);
        return ship_design_valid(design);
    });
}

void scan_fleet_fittings(GameState& state, const Fleet& observer, std::uint64_t turn)
{
    if (state.mediumObserver || observer.waypointScanTurn != turn || !fleet_active_sensors(observer, turn))
        return;
    const auto stacks = fleet_ship_stacks(observer);
    const bool fitted = std::any_of(stacks.begin(), stacks.end(), [&](const auto& stack) {
        const auto* design = find_ship_design(state, stack.design);
        return design && std::find(design->components.begin(), design->components.end(),
            ShipComponentType::ShipFittingScanner) != design->components.end();
    });
    if (!fitted) return;
    auto player = std::find_if(state.players.begin(), state.players.end(),
        [&](const auto& candidate) { return candidate.id == observer.owner; });
    if (player == state.players.end()) return;

    const auto jam = sensor_interference(state, observer.owner, observer.position, turn);
    const auto local = (1 - jam) * medium_active_sensor_factor(state, observer.position);
    const auto tachyon = fleet_tachyon_fraction(state, observer);
    const auto carrier = held_report_source(state, observer.owner, observer.position, turn, observer.id);
    std::optional<std::uint64_t> due;
    for (const auto& target : state.fleets) {
        if (!target.owner || target.owner == observer.owner) continue;
        const auto distance = distance_between(observer.position, target.position);
        if (distance > kShipFittingScanRangeLy) continue;
        const auto reach = kShipFittingScanRangeLy * local
            * medium_active_path_factor(state, observer.position, target.position);
        FleetFittingObservation fitting{target.id, target.owner, turn, {}};
        for (const auto& stack : fleet_ship_stacks(target)) {
            const auto* design = find_ship_design(state, stack.design);
            if (!design || distance > reach * (1 - ship_design_cloak_fraction(*design) * (1 - tachyon)) + 1e-6)
                continue;
            auto placements = design->placements.empty()
                ? autoplace_ship_components(design->hull, design->components) : design->placements;
            std::sort(placements.begin(), placements.end(), [](const auto& a, const auto& b) { return a.slot < b.slot; });
            fitting.designs.push_back({design->hull, std::move(placements)});
        }
        if (fitting.designs.empty()) continue;

        // All readings from this pulse leave the same location on one route.
        if (!due) due = dispatch_report_delivery_turn(state, observer.owner, observer.position, turn, observer.id);
        // A readable fitting is a confirmed hull even when ordinary
        // classification is degraded. Cargo and exact ship count stay private.
        ReconContact reading{.fleet = target.id, .owner = target.owner, .position = target.position,
            .quality = ContactQuality::Confirmed, .observedTurn = turn, .lastSeenTurn = turn,
            .deliveryTurn = *due, .sourceFleet = observer.id, .jammed = jam > 0, .transmissionFleet = carrier};
        const auto star = std::find_if(state.stars.begin(), state.stars.end(),
            [&](const auto& candidate) { return same_position(candidate.position, target.position); });
        if (star != state.stars.end()) reading.star = star->id;
        const double mass = fleet_gross_mass(state, target);
        reading.massMinimum = std::floor(mass * 0.75 / 10) * 10;
        reading.massMaximum = std::ceil(mass * 1.25 / 10) * 10;
        stage(*player, reading, std::nullopt);

        PendingPlayerReport report;
        report.kind = PlayerReportKind::FleetFittingScanned;
        report.observedTurn = turn;
        report.deliveryTurn = *due;
        report.star = reading.star;
        report.fleet = target.id;
        report.position = observer.position;
        report.contactPosition = reading.position;
        report.contactOwner = target.owner;
        report.quantity = static_cast<std::uint32_t>(fitting.designs.size());
        report.transmissionFleet = carrier;
        report.fitting = std::move(fitting);
        player->pendingPlayerReports.push_back(std::move(report));
    }
}

void capture_waypoint_contacts(const GameState& state, const Fleet& fleet, std::uint64_t turn,
    std::vector<WaypointContact>& contacts)
{
    const auto* player = find_player(state, fleet.owner);
    if (!player) return;
    const auto sensors = receivers(state, fleet.owner, turn);
    const auto receiver = std::find_if(sensors.begin(), sensors.end(), [&](const auto& r) { return r.fleet == fleet.id; });
    if (receiver == sensors.end()) return;
    for (const auto& target : state.fleets) {
        const auto prior = std::find_if(player->observedEnemyFleets.begin(), player->observedEnemyFleets.end(),
            [&](const auto& c) { return c.fleet == target.id && c.reportingFleet == fleet.id; });
        const auto tracked = prior != player->observedEnemyFleets.end();
        const auto quality = tracked ? prior->observation.quality : ContactQuality::Probable;
        if (const auto contact = observe(state, fleet.owner, target, *receiver, turn, tracked, quality))
            contacts.push_back({fleet.owner, *contact, receiver->wakeOnContact});
    }
}

void observe_reconnaissance(GameState& s, std::uint64_t turn, std::span<const WaypointContact> waypointContacts)
{
    std::set<FleetId> contactWakes;
    for(auto& player:s.players) {
        std::vector<Player::EnemyContact> visible;
        auto sensors=receivers(s,player.id,turn,true);
        // A receiver sends its status and every contact from the same place
        // under the same radio programme. Resolve this once, before staging
        // reports or waking any transmitter in response to a detection.
        {
            const CommunicationQueryScope scope(s);
            for (auto& receiver : sensors) {
                auto& dispatch = receiver.dispatch.emplace();
                dispatch.carrier = held_report_source(s, player.id, receiver.position, turn, receiver.fleet);
                if (!dispatch.carrier) dispatch.route = communication_route(s, player.id, receiver.position, turn);
            }
        }
        std::vector<SensorStatus> statuses;
        for(const auto& receiver:sensors) {
            const auto status=sensor_status(s,player.id,receiver,turn); statuses.push_back(status);
            if (status.deliveryTurn != kAwaitingTransmission)
                detail::record_dispatched_report(s, player.id, receiver.position, turn, receiver.dispatch->route);
            auto duplicate=std::find_if(player.pendingSensorStatus.begin(),player.pendingSensorStatus.end(),[&](const auto& x){return x.fleet==status.fleet && x.colony==status.colony && x.observedTurn==turn;});
            if(duplicate==player.pendingSensorStatus.end()) player.pendingSensorStatus.push_back(status);
            const auto old=std::find_if(player.observedSensorStatus.begin(),player.observedSensorStatus.end(),[&](const auto& x){return x.fleet==status.fleet && x.colony==status.colony;});
            const auto previousInterference = old == player.observedSensorStatus.end() ? 0 : old->interferencePercent;
            const bool previousFastJammed = old != player.observedSensorStatus.end() && old->fastLinkJammed;
            if (previousInterference != status.interferencePercent || previousFastJammed != status.fastLinkJammed) {
                PendingPlayerReport report; report.kind=PlayerReportKind::SensorInterferenceChanged;
                report.observedTurn=turn; report.deliveryTurn=status.deliveryTurn; report.fleet=status.fleet;
                report.planet=status.colony; report.position=status.position; report.quantity=status.interferencePercent;
                report.sensorStatus=status; player.pendingPlayerReports.push_back(report);
                player.pendingPlayerReports.back().transmissionFleet=status.transmissionFleet;
            }
        }
        player.observedSensorStatus=std::move(statuses);
        for(const auto& target:s.fleets) {
            auto previous=std::find_if(player.observedEnemyFleets.begin(),player.observedEnemyFleets.end(),[&](const auto& c){return c.fleet==target.id;});
            std::optional<ReconContact> best;
            const auto rank = [](const auto& contact) {
                return std::tuple{contact.deliveryTurn, -int(contact.quality), contact.uncertainty,
                    bool(contact.sourceFleet), contact.sourceColony, contact.sourceFleet};
            };
            const auto consider = [&](const auto& contact, bool wake) {
                if (wake && target.owner != player.id) contactWakes.insert(contact.sourceFleet);
                if (!best || rank(contact) < rank(*best)) best = contact;
            };
            for(const auto& receiver:sensors) {
                const bool tracked=previous!=player.observedEnemyFleets.end() && previous->reportingFleet==receiver.fleet && previous->reportingColony==receiver.colony;
                if(auto c=observe(s,player.id,target,receiver,turn,tracked,tracked?previous->observation.quality:ContactQuality::Probable))
                    consider(*c, receiver.wakeOnContact);
            }
            for (const auto& reading : waypointContacts)
                if (reading.observer == player.id && reading.contact.fleet == target.id)
                    consider(reading.contact, reading.wakeOnContact);
            if(!best) continue;
            if(target.owner==player.id) {
                auto& pending=player.pendingFriendlyFleetContacts;
                auto duplicate=std::find_if(pending.begin(),pending.end(),[&](const auto& c){return c.fleet==target.id && c.observedTurn==turn;});
                if(duplicate==pending.end()) pending.push_back(*best);
                else if(best->deliveryTurn<duplicate->deliveryTurn
                    || (best->deliveryTurn==duplicate->deliveryTurn && newer(*best,*duplicate))) *duplicate=*best;
                continue;
            }
            const auto event=previous==player.observedEnemyFleets.end()?std::optional{PlayerReportKind::EnemyFleetDetected}
                : previous->observation.quality!=best->quality || previous->observation.jammed!=best->jammed
                    ?std::optional{PlayerReportKind::EnemyFleetReclassified}:std::nullopt;
            stage(player,*best,event);
            visible.push_back({target.id,target.owner,best->position,best->sourceFleet,best->sourceColony,*best});
        }
        for(const auto& old:player.observedEnemyFleets) {
            if(std::any_of(visible.begin(),visible.end(),[&](const auto& c){return c.fleet==old.fleet;})) continue;
            const auto source=std::find_if(sensors.begin(),sensors.end(),[&](const auto& r){return r.fleet==old.reportingFleet && r.colony==old.reportingColony;});
            if(source==sensors.end() || !old.observation.fleet) continue; // No surviving observer; age remains unknown.
            auto lost=old.observation; lost.lost=true; lost.observedTurn=turn;
            schedule_report(s, player.id, *source, turn, lost);
            stage(player,lost,PlayerReportKind::EnemyFleetLost);
        }
        std::sort(visible.begin(),visible.end(),[](const auto& a,const auto& b){return a.fleet<b.fleet;});
        player.observedEnemyFleets=std::move(visible);
    }
    // All observations use the same pre-wake sensor posture, even if a later
    // transmission carries them over a newly available radio path.
    for (auto& fleet : s.fleets)
        if (contactWakes.contains(fleet.id)) wake_radio_after_encounter(s, fleet, turn, false);
}
void deliver_reconnaissance(GameState& s)
{
    for(auto& player:s.players) {
        std::sort(player.pendingSensorStatus.begin(),player.pendingSensorStatus.end(),[](const auto& a,const auto& b){return std::tuple{a.deliveryTurn,a.observedTurn,a.fleet,a.colony}<std::tuple{b.deliveryTurn,b.observedTurn,b.fleet,b.colony};});
        for(const auto& status:player.pendingSensorStatus) if(status.deliveryTurn<=s.turn) {
            auto old=std::find_if(player.sensorStatus.begin(),player.sensorStatus.end(),[&](const auto& x){return x.fleet==status.fleet && x.colony==status.colony;});
            if(old==player.sensorStatus.end()) player.sensorStatus.push_back(status); else if(status.observedTurn>old->observedTurn) *old=status;
        }
        std::erase_if(player.pendingSensorStatus,[&](const auto& x){return x.deliveryTurn<=s.turn;});
        std::sort(player.pendingEnemyContacts.begin(),player.pendingEnemyContacts.end(),[](const auto& a,const auto& b){return std::tuple{a.deliveryTurn,a.observedTurn,a.fleet,int(a.quality),a.lost}<std::tuple{b.deliveryTurn,b.observedTurn,b.fleet,int(b.quality),b.lost};});
        for(const auto& c:player.pendingEnemyContacts) if(c.deliveryTurn<=s.turn) {
            auto old=std::find_if(player.enemyContacts.begin(),player.enemyContacts.end(),[&](const auto& x){return x.fleet==c.fleet;});
            if(old==player.enemyContacts.end()) player.enemyContacts.push_back(c); else if(newer(c,*old)) *old=c;
        }
        std::erase_if(player.pendingEnemyContacts,[&](const auto& c){return c.deliveryTurn<=s.turn;});
        std::sort(player.enemyContacts.begin(),player.enemyContacts.end(),[](const auto& a,const auto& b){return a.fleet<b.fleet;});
        auto& pending=player.pendingFriendlyFleetContacts;
        std::sort(pending.begin(),pending.end(),[](const auto& a,const auto& b){return std::tuple{a.deliveryTurn,a.observedTurn,a.fleet}<std::tuple{b.deliveryTurn,b.observedTurn,b.fleet};});
        for(const auto& c:pending) if(c.deliveryTurn<=s.turn) {
            auto& contacts=player.friendlyFleetContacts;
            auto old=std::find_if(contacts.begin(),contacts.end(),[&](const auto& x){return x.fleet==c.fleet;});
            if(old==contacts.end()) contacts.push_back(c); else if(newer(c,*old)) *old=c;
        }
        std::erase_if(pending,[&](const auto& c){return c.deliveryTurn<=s.turn;});
        std::sort(player.friendlyFleetContacts.begin(),player.friendlyFleetContacts.end(),[](const auto& a,const auto& b){return a.fleet<b.fleet;});
    }
}
}
