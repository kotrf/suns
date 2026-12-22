#include "suns/orbital_habitats.hpp"
#include "suns/unknown_objects.hpp"
#include "suns/communications.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/interstellar_medium.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <tuple>

namespace suns {
const char* unknown_object_name(UnknownObjectKind kind)
{
    switch(kind) {
    case UnknownObjectKind::AncientProbe:return "Ancient probe";
    case UnknownObjectKind::CompactRemnant:return "Compact remnant";
    case UnknownObjectKind::DriftingDerelict:return "Drifting derelict";
    case UnknownObjectKind::RoguePlanetoid:return "Rogue planetoid";
    case UnknownObjectKind::IonVortex:return "Ion vortex";
    case UnknownObjectKind::RogueComet:return "Rogue comet";
    case UnknownObjectKind::SubspaceEcho: return "Subspace echo";
    }
    return "Unknown object";
}
const char* object_knowledge_name(ObjectKnowledgeLevel level)
{ return level==ObjectKnowledgeLevel::Studied ? "Studied" : level==ObjectKnowledgeLevel::Classified ? "Classified" : "Unknown"; }
ResearchField unknown_object_research_field(UnknownObjectKind kind)
{ return kind==UnknownObjectKind::RoguePlanetoid ? ResearchField::Biology
    :kind==UnknownObjectKind::DriftingDerelict ? ResearchField::Construction
    :kind==UnknownObjectKind::RogueComet ? ResearchField::Propulsion
    :kind==UnknownObjectKind::AncientProbe || kind==UnknownObjectKind::SubspaceEcho ? ResearchField::Electronics : ResearchField::Energy; }
std::uint32_t unknown_object_research_points(UnknownObjectKind kind)
{
    if (kind == UnknownObjectKind::SubspaceEcho) return 48;
    return kind == UnknownObjectKind::AncientProbe ? 24 : kind == UnknownObjectKind::RogueComet ? 40 : 32;
}
double object_study_radius(const GameState& s,const Fleet& fleet)
{ return fleet_has_scanner(s,fleet) ? std::min(20.0,std::max(1.0,fleet_sensor_range(s,fleet))) : 0; }
bool object_observation_valid(const ObjectObservation& x)
{
    const bool moving=x.kind && unknown_object_is_moving(*x.kind);
    const bool transient = x.kind && unknown_object_is_transient(*x.kind);
    if (transient != bool(x.expiresTurn)
        || (transient && (x.expiresTurn <= x.observedTurn || x.expiresTurn - x.observedTurn > kSubspaceEchoLifetime)))
        return false;
    if(x.velocity && (!moving
        || !std::isfinite(x.velocity->x) || !std::isfinite(x.velocity->y)
        || std::hypot(x.velocity->x,x.velocity->y)<=0 || std::hypot(x.velocity->x,x.velocity->y)>2))return false;
    return x.id && x.id<=0x7fffffffU && x.level<=ObjectKnowledgeLevel::Studied
        && std::isfinite(x.position.x) && std::isfinite(x.position.y)
        && std::isfinite(x.uncertainty) && x.uncertainty>=0 && x.uncertainty<=15
        && x.observedTurn && (!x.receivedTurn || x.receivedTurn>=x.observedTurn)
        && (x.level==ObjectKnowledgeLevel::Detected ? !x.kind && !x.velocity && x.uncertainty==15
            : x.kind && *x.kind<=UnknownObjectKind::SubspaceEcho
                && (moving
                    ? (x.uncertainty==0 && x.velocity) || (x.uncertainty==15 && !x.velocity)
                    : x.uncertainty==0 && !x.velocity));
}
bool unknown_object_valid(const UnknownObject& x)
{
    if(!x.id || x.id>0x7fffffffU || x.kind>UnknownObjectKind::SubspaceEcho
        || unknown_object_is_transient(x.kind) != bool(x.expiresTurn)
        || (x.expiresTurn && x.sampleRecovered)
        || !std::isfinite(x.position.x) || !std::isfinite(x.position.y)
        || !std::isfinite(x.velocity.x) || !std::isfinite(x.velocity.y))return false;
    const auto speed=std::hypot(x.velocity.x,x.velocity.y);
    return unknown_object_is_moving(x.kind) ? speed>0 && speed<=2 : speed==0;
}
Position object_approach_position(const ObjectObservation& x,std::uint64_t turn,Position from,std::uint8_t warp)
{
    if(!x.velocity || !x.kind || !unknown_object_is_moving(*x.kind))return x.position;
    const auto age=double(turn>x.observedTurn?turn-x.observedTurn:0);
    auto result=x.position;
    for(unsigned iteration=0;iteration<3;++iteration) {
        const auto travel=std::ceil(distance_between(from,result)/std::max(1.0,warp_distance(warp)));
        result={x.position.x+x.velocity->x*(age+travel),x.position.y+x.velocity->y*(age+travel)};
    }
    return result;
}
bool object_course_contains(const ObjectObservation& x,Position point)
{
    if(!x.kind || !unknown_object_is_moving(*x.kind) || !x.velocity)return false;
    const auto v=*x.velocity;const auto length=v.x*v.x+v.y*v.y;
    if(!length)return false;
    const auto t=((point.x-x.position.x)*v.x+(point.y-x.position.y)*v.y)/length;
    return t>=0 && same_position(point,{x.position.x+v.x*t,x.position.y+v.y*t});
}
const ObjectObservation* known_unknown_object(const GameState& s,PlayerId owner,UnknownObjectId id)
{
    const auto* player=find_player(s,owner); if(!player) return nullptr;
    const auto found=std::find_if(player->objectKnowledge.begin(),player->objectKnowledge.end(),[&](const auto& x){return x.id==id;});
    return found==player->objectKnowledge.end() ? nullptr : &*found;
}
void generate_unknown_objects(GameState& s,bool includeMoving)
{
    if(!s.unknownObjects.empty() || s.nextUnknownObjectId!=1 || s.stars.size()<16) return;
    std::mt19937_64 rng(s.galaxySeed ^ 0x554e4b4e4f574eULL);
    const auto count=std::min<std::size_t>(4,1+s.stars.size()/80);
    const auto coordinate=[&](double extent){return (double(rng()%1'000'001)/1'000'000-0.5)*extent;};
    for(std::size_t n=0;n<count;++n) for(int attempt=0;attempt<2000;++attempt) {
        Position p{coordinate(s.wormholeRules.width),coordinate(s.wormholeRules.height)};
        if(std::any_of(s.stars.begin(),s.stars.end(),[&](const auto& star){return distance_between(star.position,p)<30;})
            || std::any_of(s.unknownObjects.begin(),s.unknownObjects.end(),[&](const auto& x){return distance_between(x.position,p)<60;})) continue;
        s.unknownObjects.push_back({s.nextUnknownObjectId++,p,UnknownObjectKind(rng()%2)}); break;
    }
    // Independent streams preserve the old static/hulk positions and IDs.
    // Legacy migration requests only static landmarks; new bodies are not seeded.
    if(!includeMoving)return;
    const auto append=[&](UnknownObjectKind kind,std::uint64_t salt,Position speed) {
        std::mt19937_64 rng(s.galaxySeed ^ salt);
        const auto axis=[&](double extent){return (double(rng()%1'000'001)/1'000'000-0.5)*extent;};
        for(unsigned attempt=0;attempt<2000;++attempt) {
            const Position p{axis(s.wormholeRules.width),axis(s.wormholeRules.height)};
            if(std::any_of(s.stars.begin(),s.stars.end(),[&](const auto& star){return distance_between(star.position,p)<30;})
                || std::any_of(s.unknownObjects.begin(),s.unknownObjects.end(),[&](const auto& x){return distance_between(x.position,p)<60;}))continue;
            const Position velocity{rng()%2?speed.x:-speed.x,rng()%2?speed.y:-speed.y};
            s.unknownObjects.push_back({s.nextUnknownObjectId++,p,kind,false,velocity});break;
        }
    };
    if(s.stars.size()>=64 && s.galaxySeed%5==0)
        append(UnknownObjectKind::DriftingDerelict,0x4452494654494e47ULL,{1.5,0.5});
    if(s.stars.size()>=96 && s.galaxySeed%7==0)
        append(UnknownObjectKind::RoguePlanetoid,0x524f475545494345ULL,{0.5,0.25});
    if(s.stars.size()>=64 && s.galaxySeed%7==2)
        append(UnknownObjectKind::IonVortex,0x494f4e564f525445ULL,{});
    if(s.stars.size()>=96 && s.galaxySeed%9==3)
        append(UnknownObjectKind::RogueComet,0x524f475545434f4dULL,{1.25,0.75});
}
void advance_unknown_objects(GameState& s)
{
    if (s.mediumObserver) return;
    const auto year = s.turn + 1;
    std::erase_if(s.unknownObjects, [year](const auto& object) {
        return object.expiresTurn && object.expiresTurn <= year;
    });
    for (auto& object : s.unknownObjects) if (unknown_object_is_moving(object.kind)) {
        object.position.x += object.velocity.x;
        object.position.y += object.velocity.y;
    }

    // A separate deterministic stream varies occurrence and location without
    // consuming the generators for permanent landmarks or wormholes.
    constexpr std::uint64_t interval = 48;
    const std::uint64_t firstYear = 12 + s.galaxySeed % 16;
    if (s.stars.size() < 64 || year < firstYear || (year - firstYear) % interval != 0
        || year > std::numeric_limits<std::uint64_t>::max() - kSubspaceEchoLifetime
        || s.nextUnknownObjectId >= 0x7fffffffU
        || std::any_of(s.unknownObjects.begin(), s.unknownObjects.end(),
            [](const auto& object) { return unknown_object_is_transient(object.kind); })) return;

    std::mt19937_64 rng(s.galaxySeed ^ (year * 0x9e3779b97f4a7c15ULL) ^ 0x5355425350414345ULL);
    for (int attempt = 0; attempt < 128; ++attempt) {
        const auto& anchor = s.stars[rng() % s.stars.size()];
        const double angle = double(rng() % 360) * 0.017453292519943295;
        const double distance = double(25 + rng() % 41);
        const Position position{anchor.position.x + distance * std::cos(angle),
                                anchor.position.y + distance * std::sin(angle)};
        if (std::abs(position.x) > s.wormholeRules.width / 2
            || std::abs(position.y) > s.wormholeRules.height / 2
            || std::any_of(s.stars.begin(), s.stars.end(), [&](const auto& star) {
                return distance_between(position, star.position) < 15;
            })
            || std::any_of(s.unknownObjects.begin(), s.unknownObjects.end(), [&](const auto& object) {
                return distance_between(position, object.position) < 35;
            })) continue;
        s.unknownObjects.push_back({.id = s.nextUnknownObjectId++, .position = position,
            .kind = UnknownObjectKind::SubspaceEcho, .expiresTurn = year + kSubspaceEchoLifetime});
        break;
    }
}
namespace {
struct Receiver { Position position; double range{}; FleetId fleet{}; PlanetId colony{}; };
ObjectObservation observation(const UnknownObject& object,ObjectKnowledgeLevel level,std::uint64_t turn)
{
    ObjectObservation result; result.id=object.id; result.level=level; result.observedTurn=turn;
    result.position=object.position;
    if(level==ObjectKnowledgeLevel::Detected) {
        result.position={std::floor(object.position.x/20)*20+10,std::floor(object.position.y/20)*20+10};
        result.uncertainty=15;
    } else {
        result.kind=object.kind;
        result.expiresTurn = object.expiresTurn;
        if(unknown_object_is_moving(object.kind))result.velocity=object.velocity;
    }
    return result;
}
}
void observe_unknown_objects(GameState& s, std::uint64_t turn, FleetId onlyFleet)
{
    for(auto& player:s.players) {
        std::vector<Receiver> receivers;
        for(const auto& f:s.fleets) if((!onlyFleet || f.id == onlyFleet)
            && f.owner==player.id && fleet_has_scanner(s,f) && fleet_active_sensors(f,turn))
            receivers.push_back({f.position,std::max(1.0,strategic_sensor_range(s,f,turn)),f.id,0});
        if (!onlyFleet) for(const auto& p:s.planets) if(p.owner==player.id && total_colony_population(p) && p.radar!=PlanetaryRadarLevel::None)
            if(const auto* star=find_star(s,p.star)) receivers.push_back({star->position,
                planetary_radar_range(p.radar)*(1-sensor_interference(s,player.id,star->position,turn))*medium_active_sensor_factor(s,star->position),0,p.id});
        for(const auto& object:s.unknownObjects) {
            if (object.expiresTurn && object.expiresTurn <= turn) continue;
            const Receiver* best=nullptr; ObjectKnowledgeLevel level=ObjectKnowledgeLevel::Detected;
            std::uint64_t delivery=kAwaitingTransmission;
            for(const auto& r:receivers) {
                const auto distance=distance_between(r.position,object.position);
                if(distance>r.range*medium_active_path_factor(s,r.position,object.position)+1e-6) continue;
                const auto candidate=distance<=std::min(40.0,r.range*0.5)+1e-6
                    ? ObjectKnowledgeLevel::Classified : ObjectKnowledgeLevel::Detected;
                const auto due=fleet_report_delivery_turn(s,player.id,r.position,turn,r.fleet);
                if(!best || candidate>level || (candidate==level && std::tie(due,r.fleet,r.colony)<std::tie(delivery,best->fleet,best->colony))) {
                    best=&r; level=candidate; delivery=due;
                }
            }
            if(!best) continue;
            // An already dispatched study/classification from this observation
            // year is at least as good as this routine sensor measurement.
            if(std::any_of(player.pendingPlayerReports.begin(),player.pendingPlayerReports.end(),[&](const auto& r){
                return r.objectObservation && r.objectObservation->id==object.id && r.observedTurn==turn
                    && r.objectObservation->level>=level && r.deliveryTurn<=delivery;
            })) continue;
            queue_player_report(s,player.id,PlayerReportKind::UnknownObjectObserved,best->position,turn,0,0,best->fleet);
            player.pendingPlayerReports.back().objectObservation=observation(object,level,turn);
        }
    }
}
void research_unknown_objects(GameState& s,Fleet& fleet,std::uint64_t turn)
{
    if(fleet.task!=FleetTask::FieldResearch || fleet.destination || !fleet_has_scanner(s,fleet) || !fleet_active_sensors(fleet,turn)) return;
    const auto range=std::min(object_study_radius(s,fleet),std::max(1.0,strategic_sensor_range(s,fleet,turn)));
    for(const auto& object:s.unknownObjects) if((!object.expiresTurn || turn < object.expiresTurn)
        && distance_between(fleet.position,object.position)<=range+1e-6) {
        if(!collect_field_science_once(s,fleet,(5ULL<<32)|object.id,object.position,0,
            unknown_object_research_field(object.kind),unknown_object_research_points(object.kind),turn)) continue;
        const auto player=std::find_if(s.players.begin(),s.players.end(),[&](const auto& p){return p.id==fleet.owner;});
        player->pendingPlayerReports.back().objectObservation=observation(object,ObjectKnowledgeLevel::Studied,turn);
    }
}
} // namespace suns
