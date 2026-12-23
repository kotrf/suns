#include "computer_policy.hpp"
#include "suns/combat.hpp"
#include "suns/native_orbital.hpp"
#include "suns/native_orbital_support.hpp"
#include "suns/mining.hpp"
#include "suns/stations.hpp"
#include "suns/communications.hpp"
#include "suns/production.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/equipment.hpp"
#include "suns/ship_refit.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace suns::computer_detail {
namespace {
constexpr double kBeamUpgradeFactor = 1.25;
constexpr std::uint64_t kMiningGrowthForecastYears = 4;
constexpr double kMiningStockYears = 12;

double mining_rate(const GameState& state,const Fleet& fleet)
{
    double result=0;
    for(const auto& stack:fleet_ship_stacks(fleet)) if(const auto* d=find_ship_design(state,stack.design))
        result+=stack.count*ship_design_remote_mining_rate(*d);
    return result;
}
bool fresh_queue(const GameState& state,const Planet& colony)
{
    // A closing economic observation includes this boundary's support stamp.
    // Older packets cannot acknowledge a production order sent this year.
    return state.turn==1 || colony.nativeOrbit.servicedTurn==state.turn;
}
double support_concentration(const Planet& p)
{
    const auto c=p.observedConcentration.value_or(MineralCargo{25,25,25});
    return std::max(1.0,std::min({c.ironium,c.boranium,c.germanium}));
}
double support_bill(std::uint64_t population)
{
    return double((population + kNativeSupportPopulationPerUnit - 1) / kNativeSupportPopulationPerUnit);
}
double mining_budget(double bill)
{
    return bill + std::min(2.0, bill / 2);
}
std::optional<OrbitalStationHullType> needed_housing(const Planet& p,const OrbitalStation& station)
{
    const auto capacity=native_orbital_capacity(station.hull);
    if(p.nativeOrbit.population<capacity*4/5)return {};
    for(const auto hull:{OrbitalStationHullType::NativeCitadel,OrbitalStationHullType::NativeBastion})
        if(native_orbital_capacity(hull)>capacity)return hull;
    return {};
}
std::optional<ShipComponentType> station_equipment(const GameState& s,PlayerId owner,ShipComponentKind kind)
{
    std::optional<ShipComponentType> best;double score=0;
    for(const auto& tech:equipment_technologies()) {
        if(tech.kind!=kind || !component_available_to_player(s,owner,tech.component))continue;
        const auto spec=component_spec(tech.component);
        const auto value=kind==ShipComponentKind::BeamWeapon ? defensive_beam_score(spec) : spec.shields;
        if(value>score){score=value;best=tech.component;}
    }
    return best;
}
std::optional<StationConstruction> station_improvement(const GameState& s,const Planet& p)
{
    const auto* station=native_orbital_station(s,p);if(!station)return {};
    const auto original=station_loadout(*station);auto fit=original;
    if(const auto housing=needed_housing(p,*station);housing && station_hull_available(s,p.owner,*housing))
        fit.hull=*housing;
    // Preserve all purchased protection/services and fitted equipment. The first
    // stationary defense fit adds at most two ordinary beams and one shield.
    if(!station_has_weapons(*station)) {
        if(const auto beam=station_equipment(s,p.owner,ShipComponentKind::BeamWeapon))for(int i=0;i<2;++i) {
            auto candidate=fit;candidate.components.push_back(*beam);
            if(station_loadout_valid(candidate))fit=std::move(candidate);
        }
        if(!station_shields(*station))if(const auto shield=station_equipment(s,p.owner,ShipComponentKind::Shield)) {
            auto candidate=fit;candidate.components.push_back(*shield);
            if(station_loadout_valid(candidate))fit=std::move(candidate);
        }
    }
    StationConstruction work{fit,station->id};
    if(fit==original || !station_construction_valid(s,p,work))return {};
    return work;
}

bool needs_weapons_research(const GameState& state, const Player& player)
{
    constexpr auto weaponsIndex = std::size_t(ResearchField::Weapons);
    const auto& levels = player.technology.levels;
    if (levels[weaponsIndex] < 3) return true;
    // Use delivered threats to advance to better beams. Keep weapon research
    // within reach of the Energy economy that pays for it.
    const auto limit = levels[std::size_t(ResearchField::Energy)] + 2;
    const auto current = station_equipment(state, player.id, ShipComponentKind::BeamWeapon);
    const auto score = current ? defensive_beam_score(component_spec(*current)) : 0;
    for (const auto& tech : equipment_technologies()) {
        const auto value = defensive_beam_score(tech.effects);
        if (tech.kind != ShipComponentKind::BeamWeapon || tech.levels[weaponsIndex] <= levels[weaponsIndex]
            || tech.levels[weaponsIndex] > limit || value <= 0 || value < kBeamUpgradeFactor * score
            || !equipment_access_applicable(state, player.id, tech)) continue;
        auto required = tech.levels;
        required[weaponsIndex] = 0;
        if (std::equal(required.begin(), required.end(), levels.begin(), std::less_equal<>{})) return true;
    }
    return false;
}

bool improves_beam(const ShipComponentSpec& original, const ShipComponentSpec& candidate)
{
    const auto score = defensive_beam_score(original);
    return original.kind == ShipComponentKind::BeamWeapon && score > 0
        && candidate.weaponRange >= original.weaponRange && (!original.gatling || candidate.gatling)
        && defensive_beam_score(candidate) >= kBeamUpgradeFactor * score;
}

template <typename CanFund>
std::optional<std::vector<ShipComponentType>> affordable_beam_fit(const std::vector<ShipComponentType>& original,
    std::span<const EquipmentTechnology* const> beams, const CanFund& canFund)
{
    auto components = original;
    // Prefer a full fit. Each alternative has its own mineral and time quote.
    for (auto choices = beams; !choices.empty(); choices = choices.subspan(1)) {
        std::transform(original.begin(), original.end(), components.begin(),
            [&](ShipComponentType component) {
                const auto fitted = component_spec(component);
                const auto upgrade = std::find_if(choices.begin(), choices.end(),
                    [&](const auto* beam) { return improves_beam(fitted, beam->effects); });
                return upgrade == choices.end() ? component : (*upgrade)->component;
            });
        if (components == original) break;
        if (canFund(components)) return components;
    }

    // Accumulate individually affordable changes in fitting order. Locally
    // unfundable slots can keep their current gun while others are upgraded.
    components = original;
    for (std::size_t slot = 0; slot < original.size(); ++slot) {
        const auto fitted = component_spec(original[slot]);
        for (const auto* beam : beams) {
            if (!improves_beam(fitted, beam->effects)) continue;
            components[slot] = beam->component;
            if (canFund(components)) break;
            components[slot] = original[slot];
        }
    }
    if (components == original) return std::nullopt;
    return components;
}
}

void plan_native_civilization(const PlayerView& view,ComputerTurnPlan& plan,std::string& reason)
{
    const auto& state=view.state;
    const auto* player=find_player(state,view.player);
    if(!player)return;
    auto& goals=plan.nextState.fleetGoals;
    std::vector<const Planet*> colonies;
    for(const auto& p:state.planets)if(p.owner==view.player && native_orbital_station(state,p))colonies.push_back(&p);
    std::erase_if(goals,[&](const auto& goal){
        const auto f=std::find_if(state.fleets.begin(),state.fleets.end(),[&](const auto& f){return f.id==goal.fleet;});
        if(f==state.fleets.end())return true;
        const auto* at=find_star(state,goal.target);
        if(goal.kind==ComputerFleetGoalKind::Colonize) {
            const auto* p=at?find_planet_at_star(state,at->id):nullptr;
            const auto owner=p?known_planet_owner(state,view.player,p->id):std::nullopt;
            if(owner && *owner==view.player)return true;
        }
        if (goal.kind == ComputerFleetGoalKind::Resupply && at
            && same_position(f->telemetry.position, at->position)) {
            if (f->task == FleetTask::RemoteMining) return true;
            // A battle can interrupt mining in the same turn it was issued.
            // A fresh idle report at the destination permits an immediate retry.
            if (f->telemetry.observedTurn == state.turn && f->pendingCommands.empty()
                && idle(*f) && confirmed_idle(*f, goal.issuedTurn)) return true;
        }
        return state.turn>=goal.reviewTurn && confirmed_idle(*f,goal.issuedTurn);
    });
    const auto reserved=[&](FleetId id){return std::any_of(goals.begin(),goals.end(),[&](const auto& g){return g.fleet==id;});};
    const auto occupied=[&](StarId id,ComputerFleetGoalKind kind){return std::any_of(goals.begin(),goals.end(),[&](const auto& g){return g.target==id && g.kind==kind;});};
    std::vector<const StarSystem*> threatened;
    for (const auto* colony : colonies) {
        const auto* star = find_star(state, colony->star);
        if (star && colony->nativeOrbit.population && colony_threatened(view, star->position)) threatened.push_back(star);
    }
    std::vector<const Fleet*> guards;
    std::size_t miners=0,scouts=0,founders=0;
    for(const auto& f:state.fleets)if(f.owner==view.player && f.outpost==OutpostKind::None) {
        if(mining_rate(state,f)>0)miners+=fleet_ship_count(f);
        else if(fleet_can_found_native_orbit(state,f))founders+=fleet_ship_count(f);
        else if(fleet_has_space_weapons(state,f)) {
            if (!f.colonists) guards.push_back(&f);
        }
        else if(fleet_sensor_range(state,f)>0)scouts+=fleet_ship_count(f);
    }
    auto focus=ResearchField::Energy;
    if(technology_level(state,view.player,ResearchField::Energy)>=4)focus=ResearchField::Construction;
    if(technology_level(state,view.player,ResearchField::Construction)>=6)focus=ResearchField::Propulsion;
    if(technology_level(state,view.player,ResearchField::Propulsion)>=3)focus=ResearchField::Energy;
    // Keep the original startup sequence. Once it is funded, a crowded hull
    // gives Construction a concrete target instead of researching Energy forever.
    if(technology_level(state,view.player,ResearchField::Energy)>=4
        && technology_level(state,view.player,ResearchField::Construction)>=6
        && technology_level(state,view.player,ResearchField::Propulsion)>=3)
    {
        if (!threatened.empty() && needs_weapons_research(state, *player))
            focus=ResearchField::Weapons;
        for(const auto* p:colonies)if(const auto next=needed_housing(*p,*native_orbital_station(state,*p));
            next && !station_hull_available(state,view.player,*next))focus=ResearchField::Construction;
    }
    const std::uint8_t allocation=miners<2?0:20;
    if(player->technology.researchAllocationPercent!=allocation)plan.orders.orders.push_back(SetResearchAllocationOrder{allocation});
    if(!player->technology.researchActive || player->technology.focus!=focus)
        plan.orders.orders.push_back(SetResearchPlanOrder{focus,{},true});
    plan.nextState.researchGoal=ComputerResearchGoal{focus,std::uint8_t(std::min(26,int(technology_level(state,view.player,focus))+1))};

    const auto safe_target=[&](const Fleet& fleet,bool survey)->const StarSystem* {
        const StarSystem* best=nullptr;double distance=std::numeric_limits<double>::infinity();
        for(const auto& star:state.stars) {
            if(survey) {
                if(survey_level(state,view.player,star.id)>=SurveyLevel::OrbitalSurvey
                    || occupied(star.id,ComputerFleetGoalKind::Survey))continue;
            } else {
                const auto* p=find_planet_at_star(state,star.id);if(!p)continue;
                const auto owner=known_planet_owner(state,view.player,p->id);
                const auto dose=native_orbital_radiation_status(state,view.player,star.id,1000,native_orbital_founding_loadout());
                if(!owner || *owner || !dose || dose->annualLoss || occupied(star.id,ComputerFleetGoalKind::Colonize))continue;
            }
            const auto d=distance_between(fleet.position,star.position);
            if(d<distance && route_warp(state,fleet,{star.position})) {best=&star;distance=d;}
        }
        return best;
    };
    const auto mission=[&](const Fleet& fleet,const StarSystem& target,FleetArrivalAction action,ComputerFleetGoalKind kind) {
        if(goals.size()>=kMaximumComputerFleetGoals)return false;
        if(const auto warp=route_warp(state,fleet,{target.position})) {
            plan.orders.orders.push_back(MoveFleetOrder{fleet.id,target.position,*warp,action});
            goals.push_back({fleet.id,kind,target.id,state.turn,review_turn(state,fleet)});
            explain(reason,kind==ComputerFleetGoalKind::Defend
                ? "Dispatch native guard "+std::to_string(fleet.id)+" to orbit "+std::to_string(target.id)
                : "Dispatch native fleet "+std::to_string(fleet.id)+" from received evidence");
            return true;
        }
        return false;
    };
    // Count local mining capacity and commitments to other orbits.
    // The handoff and construction budgets check working ships separately.
    const auto assigned_rate=[&](const Planet& p) {
        const auto* at=find_star(state,p.star);double rate=0;
        if(!at)return rate;
        for(const auto& f:state.fleets)if(f.owner==view.player) {
            const auto g=std::find_if(goals.begin(),goals.end(),[&](const auto& g){return g.fleet==f.id && g.kind==ComputerFleetGoalKind::Resupply;});
            if (g != goals.end()) {
                if (g->target == p.star) rate += mining_rate(state, f);
            } else if ((f.task == FleetTask::RemoteMining || idle(f)) && !f.destination && f.pendingCommands.empty()
                && same_position(f.position, at->position)) {
                rate += mining_rate(state, f);
            }
        }
        return rate;
    };
    const auto needed_rate=[&](const Planet& p) {
        return (support_bill(p.nativeOrbit.population)+0.25)*100/support_concentration(p);
    };
    const auto industrial_rate = [&](const Planet& p) {
        return mining_budget(support_bill(p.nativeOrbit.population)) * 100 / support_concentration(p);
    };
    // Commitments count toward the destination's future supply. They cannot
    // replace the working miners a source colony needs until after arrival.
    const auto can_release_miner = [&](const Fleet& fleet, const Planet& source) {
        double working = 0;
        for (const auto& other : state.fleets) {
            if (other.owner != view.player || other.id == fleet.id || other.task != FleetTask::RemoteMining
                || other.destination || !other.pendingCommands.empty() || other.telemetry.observedTurn != state.turn
                || other.telemetry.task != FleetTask::RemoteMining
                || !same_position(other.telemetry.position, fleet.telemetry.position)
                || std::any_of(goals.begin(), goals.end(), [&](const auto& goal) {
                    return goal.fleet == other.id && goal.target != source.star;
                })) continue;
            working += mining_rate(state, other);
        }
        return working >= industrial_rate(source);
    };
    const auto can_spare_miner = [&] {
        return std::any_of(state.fleets.begin(), state.fleets.end(), [&](const auto& fleet) {
            if (fleet.owner != view.player || fleet.task != FleetTask::RemoteMining || fleet.destination
                || !fleet.pendingCommands.empty() || fleet.telemetry.observedTurn != state.turn
                || fleet.telemetry.task != FleetTask::RemoteMining || reserved(fleet.id)) return false;
            const auto* local = colony_at(state, view.player, fleet.position);
            return local && can_release_miner(fleet, *local);
        });
    };
    const auto start_mining = [&](const Fleet& fleet, StarId target) {
        if (goals.size() >= kMaximumComputerFleetGoals) return;
        plan.orders.orders.push_back(SetRemoteMiningOrder{fleet.id, true});
        goals.push_back({fleet.id, ComputerFleetGoalKind::Resupply, target, state.turn, review_turn(state, fleet)});
    };
    std::unordered_map<PlanetId, std::uint64_t> availableSettlers;
    for(const auto& original:state.fleets) {
        if(original.owner!=view.player || original.outpost!=OutpostKind::None || !original.pendingCommands.empty()
            || reserved(original.id))continue;
        const bool mining=original.task==FleetTask::RemoteMining && original.telemetry.task==FleetTask::RemoteMining
            && original.telemetry.observedTurn==state.turn && !original.destination;
        if(!mining && (!idle(original) || !confirmed_idle(original,0)))continue;
        auto fleet=original;fleet.position=fleet.telemetry.position;budget_initial_depot_service(state,fleet);
        if(mining_rate(state,fleet)>0) {
            const auto* local=colony_at(state,view.player,fleet.position);
            if(mining && (!local || !can_release_miner(original,*local)))continue;
            // The capacity estimate includes this idle miner. Keep it local
            // if the other ships cannot supply the source colony.
            if (!mining && local && native_orbital_station(state, *local)
                && assigned_rate(*local) - mining_rate(state, fleet) < needed_rate(*local)) {
                start_mining(fleet, local->star);
                continue;
            }
            const Planet* target=nullptr;double best=std::numeric_limits<double>::infinity();
            for(const auto* p:colonies) {
                const auto* star=find_star(state,p->star);if(!star)continue;
                if(mining && p==local)continue;
                const auto supplied=assigned_rate(*p);
                if(mining && supplied>=industrial_rate(*p))continue;
                const auto score=supplied*support_concentration(*p)/100.0
                    / std::max(1.0, support_bill(p->nativeOrbit.population))
                    +distance_between(fleet.position,star->position)/10000.0;
                if(score<best && route_warp(state,fleet,{star->position})){target=p;best=score;}
            }
            if(target) {
                const auto* at=find_star(state,target->star);
                if (same_position(fleet.position,at->position)) start_mining(fleet, target->star);
                else mission(fleet,*at,{FleetArrivalActionKind::RemoteMining},ComputerFleetGoalKind::Resupply);
            }
        } else if(fleet_can_found_native_orbit(state,fleet)) {
            const auto* local=colony_at(state,view.player,fleet.position);
            constexpr std::uint64_t fullLoad = 2'500;
            if(local && fleet.colonists < fullLoad && local->nativeOrbit.population > 6'000) {
                auto& settlers = availableSettlers.try_emplace(local->id, local->nativeOrbit.population / 4).first->second;
                const auto space = std::max(0.0, fleet_cargo_capacity(state, fleet) - fleet_cargo_used(state, fleet));
                const auto capacity = static_cast<std::uint64_t>(std::floor(space * kColonistsPerCargoUnit + 1e-6));
                const auto amount = std::min({settlers, capacity, fullLoad - fleet.colonists});
                if (amount && fleet.colonists + amount >= 1'000) {
                    plan.orders.orders.push_back(TransferCargoOrder{{local->id,0,true},{0,fleet.id},amount,{}});
                    fleet.colonists += amount;
                    settlers -= amount;
                }
            }
            if(fleet.colonists)if(const auto* target=safe_target(fleet,false))
                mission(fleet,*target,{FleetArrivalActionKind::Colonize},ComputerFleetGoalKind::Colonize);
        } else if(!fleet_has_space_weapons(state,fleet) && fleet_sensor_range(state,fleet)>0) {
            if(const auto* target=safe_target(fleet,true))mission(fleet,*target,{},ComputerFleetGoalKind::Survey);
        }
    }
    std::unordered_set<StarId> covered;
    std::unordered_set<StarId> stationed;
    std::vector<const Fleet*> idleGuards;
    std::vector<const Fleet*> refitCandidates;
    const auto refitting = fleets_under_refit(state);
    for (const auto* guard : guards) {
        const auto assignment = std::find_if(goals.begin(), goals.end(), [&](const auto& goal) {
            return goal.fleet == guard->id;
        });
        const auto issuedTurn = assignment == goals.end() ? 0 : assignment->issuedTurn;
        const bool stationary = idle(*guard) && confirmed_idle(*guard, issuedTurn) && guard->pendingCommands.empty();
        if (assignment == goals.end()) {
            if (!stationary) continue;
            if (!refitting.contains(guard->id)) {
                idleGuards.push_back(guard);
                refitCandidates.push_back(guard);
            } else if (const auto* local = colony_at(state, view.player, guard->telemetry.position)) {
                // A confirmed guard already committed to the yard covers its
                // own orbit before the mobile reserve is allocated.
                covered.insert(local->star);
                stationed.insert(local->star);
            }
            continue;
        }
        if (assignment->kind != ComputerFleetGoalKind::Defend) continue;
        covered.insert(assignment->target);
        // An incoming assignment reserves its destination. Relieving a local
        // defender also requires a received arrival.
        const auto* target = find_star(state, assignment->target);
        if (stationary && target && same_position(guard->telemetry.position, target->position)) {
            stationed.insert(target->id);
            refitCandidates.push_back(guard);
        }
    }
    std::vector<const Fleet*> available;
    for (const auto* guard : idleGuards) {
        const auto* local = colony_at(state, view.player, guard->telemetry.position);
        if (local && std::any_of(threatened.begin(), threatened.end(), [&](const auto* star) {
                return star->id == local->star;
            }) && stationed.insert(local->star).second) {
            covered.insert(local->star);
        } else if (guard->telemetry.observedTurn == state.turn && guard->damagePercent <= 40) {
            available.push_back(guard);
        }
    }
    for (const auto* original : available) {
        auto guard = *original;
        guard.position = guard.telemetry.position;
        const StarSystem* target = nullptr;
        double nearest = std::numeric_limits<double>::infinity();
        for (const auto* star : threatened) {
            if (covered.contains(star->id)) continue;
            const auto distance = distance_between(guard.position, star->position);
            if (distance < nearest && route_warp(state, guard, {star->position})) {
                nearest = distance;
                target = star;
            }
        }
        if (target && mission(guard, *target, {}, ComputerFleetGoalKind::Defend)) covered.insert(target->id);
    }
    std::unordered_set<FleetId> departing;
    for(const auto& order:plan.orders.orders)if(const auto* move=std::get_if<MoveFleetOrder>(&order))departing.insert(move->fleet);
    const ShipDesign miner{state.nextShipDesignId,view.player,"Orbital Miner Pair",ShipHullType::MidgetMiner,
        {ShipComponentType::QuickJump5,ShipComponentType::RoboMidgetMiner,ShipComponentType::RoboMidgetMiner}};
    const ShipDesign lightMiner{state.nextShipDesignId,view.player,"Light Orbital Miner",ShipHullType::MidgetMiner,
        {ShipComponentType::QuickJump5,ShipComponentType::RoboMidgetMiner}};
    const ShipDesign scout{state.nextShipDesignId,view.player,"Orbital Surveyor",ShipHullType::StarsScout,
        {ShipComponentType::QuickJump5,ShipComponentType::RhinoScanner}};
    const ShipDesign founder{state.nextShipDesignId,view.player,"Orbital Settler",ShipHullType::ColonyShip,
        {ShipComponentType::QuickJump5,ShipComponentType::OrbitalConstructionModule}};
    const auto design_target = [&](const ShipDesign& design) -> std::pair<ShipDesignId, std::string> {
        const auto existing=std::find_if(state.shipDesigns.begin(),state.shipDesigns.end(),[&](const auto& d){
            return !d.retired && d.owner==view.player && d.components==design.components
                && d.hull==design.hull && (design.placements.empty() || d.placements==design.placements);
        });
        if (existing != state.shipDesigns.end()) return {existing->id, {}};
        // Two yards can request the same blueprint, or different fits with the same name.
        for (const auto& order : plan.orders.orders)
            if (const auto* create = std::get_if<CreateShipDesignOrder>(&order);
                create && create->hull == design.hull && create->components == design.components
                && create->placements == design.placements) return {0, create->name};
        const auto name_taken = [&](const std::string& name) {
            return std::any_of(state.shipDesigns.begin(), state.shipDesigns.end(), [&](const auto& d) {
                return !d.retired && d.owner == view.player && d.name == name;
            }) || std::any_of(plan.orders.orders.begin(), plan.orders.orders.end(), [&](const auto& order) {
                const auto* create = std::get_if<CreateShipDesignOrder>(&order);
                return create && create->name == name;
            });
        };
        auto name = design.name;
        for (unsigned suffix = 2; name_taken(name); ++suffix)
            name = design.name.substr(0, 40) + " " + std::to_string(suffix);
        plan.orders.orders.push_back(CreateShipDesignOrder{name,design.hull,design.components,design.placements});
        return {0, std::move(name)};
    };
    const auto queue_ship=[&](const Planet& p,const ShipDesign& design) {
        auto [id, name] = design_target(design);
        plan.orders.orders.push_back(QueueShipDesignOrder{p.id, id, std::move(name)});
        explain(reason,"Build paid "+design.name+" at colony "+std::to_string(p.id));
    };
    const auto build=[&](const Planet& p,const ShipDesign& design,MineralCargo reserve=MineralCargo{}) {
        if(!shipyard_can_build(state,p,design) || !ship_design_valid(design)
            || !ship_design_available_to_player(state,view.player,design))return false;
        const auto quote=native_orbital_support_quote(state,p);auto stock=p.minerals;
        stock.ironium-=quote.mineralUnitsPaid;stock.boranium-=quote.mineralUnitsPaid;stock.germanium-=quote.mineralUnitsPaid;
        if(!quote.output)return false;
        // Keep a paid exploration reserve and cover a conservative current-rate
        // deficit while this fit is built. No future turns or hidden deposits.
        const auto years=std::ceil(double(ship_design_cost(design))/std::max(1.0,double(quote.output)*(100-allocation)/100));
        const auto residents=p.nativeOrbit.population+std::max<std::int64_t>(0,projected_native_population_change(state,p));
        const auto bill=double((residents+kNativeSupportPopulationPerUnit-1)/kNativeSupportPopulationPerUnit);
        const auto concentration=p.observedConcentration.value_or(MineralCargo{25,25,25});
        const auto* at=find_star(state,p.star);double producing=0;
        for(const auto& f:state.fleets)if(f.owner==view.player && f.task==FleetTask::RemoteMining && !f.destination
            && at && same_position(f.position,at->position))producing+=mining_rate(state,f);
        const auto runway=[&](double c){return std::max(0.0,bill-producing*c/100)*std::max(0.0,years-1);};
        auto cost=ship_design_mineral_cost(design);
        cost.ironium+=reserve.ironium+runway(concentration.ironium);
        cost.boranium+=reserve.boranium+runway(concentration.boranium);
        cost.germanium+=reserve.germanium+runway(concentration.germanium);
        if(!mineral_cargo_sufficient(stock,cost))return false;
        queue_ship(p,design);return true;
    };
    std::vector<const EquipmentTechnology*> beams;
    if (!threatened.empty()) for (const auto& tech : equipment_technologies())
        if (tech.kind == ShipComponentKind::BeamWeapon && defensive_beam_score(tech.effects)
            && component_available_to_player(state, view.player, tech.component)) beams.push_back(&tech);
    std::stable_sort(beams.begin(), beams.end(), [](const auto* a, const auto* b) {
        return defensive_beam_score(a->effects) > defensive_beam_score(b->effects);
    });
    const auto growthCenter = std::max_element(colonies.begin(), colonies.end(), [](const auto* a, const auto* b) {
        return a->nativeOrbit.population < b->nativeOrbit.population;
    });
    const bool shortage = std::any_of(colonies.begin(), colonies.end(), [&](const auto* p) {
        return assigned_rate(*p) < needed_rate(*p);
    });
    const bool pendingMiner = std::any_of(colonies.begin(), colonies.end(), [&](const auto* p) {
        return std::any_of(p->productionQueue.begin(), p->productionQueue.end(), [&](const auto& item) {
            const auto* design = find_ship_design(state, item.shipDesign);
            return design && ship_design_remote_mining_rate(*design) > 0;
        });
    });
    const auto minerPrice = ship_design_mineral_cost(miner);
    // A bare upkeep surplus cannot finance more ships. Reinforce growing
    // colonies while their stock still covers a miner and several support bills.
    const bool shortOfMiningCapacity = std::any_of(colonies.begin(), colonies.end(), [&](const auto* p) {
        if (p->nativeOrbit.population <= kNativeSupportPopulationPerUnit) return false;
        const auto capacity = native_orbital_capacity(native_orbital_station(state, *p)->hull);
        const auto growth = std::uint64_t(std::max<std::int64_t>(0, projected_native_population_change(state, *p)));
        const auto populationAhead = p->nativeOrbit.population + kMiningGrowthForecastYears * growth;
        const auto billAhead = support_bill(std::min(capacity, populationAhead));
        const auto c = p->observedConcentration.value_or(MineralCargo{25, 25, 25});
        const auto rate = assigned_rate(*p);
        const auto low = [&](double stock, double concentration, double price) {
            return stock < price + kMiningStockYears * billAhead && rate * concentration / 100 < mining_budget(billAhead);
        };
        return low(p->minerals.ironium, c.ironium, minerPrice.ironium)
            || low(p->minerals.boranium, c.boranium, minerPrice.boranium)
            || low(p->minerals.germanium, c.germanium, minerPrice.germanium);
    });
    for(const auto* p:colonies) {
        // Without a current received queue, wait for evidence rather than
        // duplicating an unacknowledged remote construction command.
        if(!fresh_queue(state,*p) || !p->productionQueue.empty() || !p->nativeOrbit.population
            || !colony_has_orbital_service(state,p->id,view.player,OrbitalStationModule::Shipyard))continue;
        const auto* star=find_star(state,p->star);if(!star)continue;
        const auto* current = native_orbital_station(state,*p);
        const auto fullBill = support_bill(native_orbital_capacity(current->hull));
        const auto housing = needed_housing(*p, *current);
        // After the first expansion, preserve the largest colony's yard and
        // stock for housing when its population approaches the current limit.
        const bool saveForHousing = colonies.size() > 1 && p == *growthCenter && housing
            && station_hull_available(state, view.player, *housing);
        if(!pendingMiner && (miners<2 || shortage || shortOfMiningCapacity)) {
            // A self-sustaining full habitat can fund its scout from mining.
            // Otherwise protect exploration before growth absorbs that income.
            const auto build_miner = [&](const ShipDesign& design) {
                const auto futureRate = assigned_rate(*p) + ship_design_remote_mining_rate(design);
                const auto reserve = scouts || futureRate * support_concentration(*p) / 100 > fullBill
                    ? MineralCargo{} : ship_design_mineral_cost(scout);
                return build(*p, design, reserve);
            };
            if (build_miner(miner) || build_miner(lightMiner)) {
                ++miners;
                continue;
            }
        }
        if(!scouts && build(*p,scout)){++scouts;continue;}
        if(!saveForHousing && !founders && !shortage && !pendingMiner) {
            // Candidate ownership/safety is known independently of a future hull.
            const bool target=std::any_of(state.planets.begin(),state.planets.end(),[&](const auto& t){
                const auto owner=known_planet_owner(state,view.player,t.id);
                const auto dose=native_orbital_radiation_status(state,view.player,t.star,1000,native_orbital_founding_loadout());
                return owner && !*owner && dose && !dose->annualLoss && !occupied(t.star,ComputerFleetGoalKind::Colonize);
            });
            if(target) {
                // A new orbital colony needs a real miner before its support stock runs out.
                if (can_spare_miner()) {
                    if (build(*p, founder)) ++founders;
                } else if (build(*p, miner) || build(*p, lightMiner)) {
                    ++miners;
                }
                continue; // Save for the first settler before discretionary refits.
            }
        }
        const bool localThreat = std::find(threatened.begin(), threatened.end(), star) != threatened.end();
        if((!saveForHousing && !localThreat && (shortage || pendingMiner)) || assigned_rate(*p)<needed_rate(*p)
            || miners<2 || !scouts)continue;
        const auto work=station_improvement(state,*p);
        if (!work && !localThreat) continue;
        const auto quote=native_orbital_support_quote(state,*p);
        if (quote.service != HabitatService::Normal || !quote.output) continue;
        const auto capacity_bill = [](OrbitalStationHullType hull) {
            return support_bill(native_orbital_capacity(hull));
        };
        const auto bill = capacity_bill(current->hull);
        double producing=0;
        // Telemetry can predate last year's dispatch. Retained assignments
        // are HQ intent even when the received fleet still appears to mine here.
        for(const auto& f:state.fleets)if(f.owner==view.player && f.task==FleetTask::RemoteMining
            && !f.destination && f.pendingCommands.empty() && !departing.contains(f.id)
            && std::none_of(goals.begin(),goals.end(),[&](const auto& g){return g.fleet==f.id && g.target!=p->star;})
            && same_position(f.position,star->position))producing+=mining_rate(state,f);
        const auto concentration=p->observedConcentration.value_or(MineralCargo{});
        const auto can_fund = [&](std::uint32_t workUnits, MineralCargo cost, OrbitalStationHullType hull) {
            const auto years = std::ceil(double(workUnits) / std::max(1.0, double(quote.output) * (100 - allocation) / 100));
            const auto completionBill = capacity_bill(hull);
            // The existing hull may fill during construction. Kits refill up
            // to one old-hull bill/year, only until the finite reserve is full.
            const auto remainingYears=std::max(0.0,years-1);
            const auto missingKits=std::max(0.0,kNativeSupportReserveBills*bill-quote.reserveAfter);
            const auto fillingYears=std::min(remainingYears,std::floor(missingKits/bill));
            const auto reserve=[&](double c) {
                const auto deficit=[&](double n){return (bill-producing*c/100)*n+std::min(missingKits,bill*n);};
                // Peak cumulative shortfall occurs at the horizon or either
                // side of the kit-fill boundary. No simulated future turns.
                return quote.mineralUnitsPaid+completionBill+std::max({0.0,deficit(remainingYears),
                    deficit(fillingYears),deficit(std::min(remainingYears,fillingYears+1))});
            };
            cost.ironium+=reserve(concentration.ironium);cost.boranium+=reserve(concentration.boranium);
            cost.germanium+=reserve(concentration.germanium);
            return mineral_cargo_sufficient(p->minerals, cost);
        };
        const auto can_fund_station = [&](const StationConstruction& project) {
            return can_fund(station_build_cost(project.loadout), station_mineral_cost(project.loadout), project.loadout.hull);
        };
        const auto queue_station_refit = [&](const StationConstruction& project) {
            plan.orders.orders.push_back(QueueStationOrder{p->id, project});
            explain(reason, "Refit paid native station at colony " + std::to_string(p->id));
        };
        const auto modernize_station = [&](StationConstruction project) {
            auto upgraded = affordable_beam_fit(project.loadout.components, beams, [&](const auto& components) {
                auto candidate = project;
                candidate.loadout.components = components;
                return station_construction_valid(state, *p, candidate) && can_fund_station(candidate);
            });
            if (!upgraded) return false;
            project.loadout.components = std::move(*upgraded);
            queue_station_refit(project);
            return true;
        };
        if (work) {
            if (localThreat && modernize_station(*work)) continue;
            if (can_fund_station(*work)) {
                queue_station_refit(*work);
                continue;
            }
        }
        if (!localThreat) continue;
        if (!covered.contains(p->star)) {
            const auto guard = guard_design(state, *p);
            if (guard && can_fund(ship_design_cost(*guard), ship_design_mineral_cost(*guard), current->hull)) {
                queue_ship(*p, *guard);
                continue;
            }
        }
        if (modernize_station({station_loadout(*current), current->id})) continue;

        const auto refit_guard = [&](const Fleet& guard) {
            for (const auto& stack : fleet_ship_stacks(guard)) {
                const auto* original = find_ship_design(state, stack.design);
                if (!original) continue;
                auto fitted = *original;
                fitted.id = 0;
                fitted.name = "Guard: " + hull_spec(fitted.hull).name + " refit";
                normalize_ship_design_placement(fitted);
                std::vector<ShipComponentType> installed;
                for (const auto& placement : fitted.placements) installed.push_back(placement.component);
                const auto refit_design = [&](const std::vector<ShipComponentType>& components) {
                    auto design = fitted;
                    design.components = components;
                    for (std::size_t slot = 0; slot < design.placements.size(); ++slot)
                        design.placements[slot].component = components[slot];
                    return design;
                };
                const auto components = affordable_beam_fit(installed, beams, [&](const auto& replacement) {
                    const auto design = refit_design(replacement);
                    const auto refit = ship_refit_quote(*original, design);
                    if (!refit || !ship_design_available_to_player(state, view.player, design)) return false;
                    const auto cost = refit->netMinerals;
                    return can_fund(refit->work, {std::max(0.0, cost.ironium), std::max(0.0, cost.boranium),
                        std::max(0.0, cost.germanium)}, current->hull);
                });
                if (!components) continue;
                auto [id, name] = design_target(refit_design(*components));
                plan.orders.orders.push_back(RefitShipOrder{p->id, guard.id, original->id, id, std::move(name)});
                explain(reason, "Refit paid native guard " + std::to_string(guard.id) + " at colony " + std::to_string(p->id));
                return true;
            }
            return false;
        };
        for (const auto* guard : refitCandidates) {
            // Beam-only changes leave cargo and fuel capacity intact. Require this year's
            // stationary manifest at the yard before commissioning a refit for it.
            if (guard->telemetry.observedTurn != state.turn || guard->orbitalBase.planet
                || !same_position(guard->position, star->position) || !same_position(guard->telemetry.position, star->position)
                || departing.contains(guard->id) || refitting.contains(guard->id)) continue;
            if (refit_guard(*guard)) break;
        }
    }
}
}
