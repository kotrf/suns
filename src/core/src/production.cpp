#include "suns/ship_refit.hpp"
#include "suns/production.hpp"
#include "order_boundary_preview.hpp"
#include "suns/production_template_edits.hpp"
#include "suns/native_orbital_support.hpp"
#include "suns/orbital_bases.hpp"
#include "suns/exotic_materials.hpp"
#include "suns/planetary_engineering.hpp"
#include "suns/megaprojects.hpp"
#include "suns/orbital_habitats.hpp"
#include "suns/terraforming.hpp"
#include "suns/stations.hpp"
#include "suns/campaign.hpp"
#include "suns/planetary_recovery.hpp"

#include <algorithm>
#include <cctype>
#include <numeric>
#include <limits>
#include <type_traits>

namespace suns {

std::uint32_t industry_upgrade_available(const Planet& planet, ProductionKind kind)
{
    if (!industry_upgrade_kind(kind)) return 0;
    const auto total = kind == ProductionKind::UpgradeFactory ? planet.industry : planet.mines;
    const auto advanced = kind == ProductionKind::UpgradeFactory ? planet.advancedFactories : planet.advancedMines;
    auto available = total - std::min(total, advanced);
    for (const auto& item : planet.productionQueue) if (item.kind == kind)
        available -= std::min(available, item.quantity);
    return available;
}

std::uint64_t reconstruction_remaining(const Planet& planet,ProductionKind kind)
{
    const auto& damage=planet.warDamage;
    const auto destroyed=kind==ProductionKind::ReconstructFactory?damage.factoriesDestroyed:damage.minesDestroyed;
    const auto rebuilt=kind==ProductionKind::ReconstructFactory?damage.factoriesReconstructed:damage.minesReconstructed;
    return reconstruction_kind(kind) && destroyed>=rebuilt ? destroyed-rebuilt : 0;
}
std::uint64_t reconstruction_available(const Planet& planet,ProductionKind kind)
{
    auto remaining=reconstruction_remaining(planet,kind);
    const auto installed=kind==ProductionKind::ReconstructFactory?planet.industry:planet.mines;
    auto room=std::uint64_t(std::numeric_limits<std::uint32_t>::max()-installed);
    for(const auto& item:planet.productionQueue) if(item.kind==kind) {
        remaining-=std::min(remaining,std::uint64_t(item.quantity));
        room-=std::min(room,std::uint64_t(item.quantity));
    }
    return std::min(remaining,room);
}

bool production_batch_valid(const QueueProductionBatchOrder& order)
{
    if (order.quantity == 0 || order.quantity > kMaximumProductionBatch) return false;
    if (industry_upgrade_kind(order.kind)) return order.automation == ProductionAutomation::None;
    if (engineering_kind(order.kind) || order.kind == ProductionKind::ResonanceLaboratory) return order.quantity==1 && order.automation==ProductionAutomation::None;
    if (recovery_kind(order.kind)) return order.automation==ProductionAutomation::None;
    if (order.kind != ProductionKind::Factory && order.kind != ProductionKind::Mine
        && order.kind != ProductionKind::AdvancedFactory && order.kind != ProductionKind::AdvancedMine
        && order.kind != ProductionKind::Terraforming && order.kind != ProductionKind::ColonyDefense
        && order.kind != ProductionKind::LocalRadar && order.kind != ProductionKind::PlanetaryRadar) return false;
    if (static_cast<unsigned>(order.automation) > static_cast<unsigned>(ProductionAutomation::MaxTerraform)) return false;
    // A planet can install at most one receiver tier at once. Annual radar
    // rules may appear in default templates; they retire when built.
    if ((order.kind == ProductionKind::LocalRadar || order.kind == ProductionKind::PlanetaryRadar)
        && order.quantity != 1) return false;
    if (order.kind == ProductionKind::Terraforming) return order.automation != ProductionAutomation::Annual;
    return order.automation == ProductionAutomation::None || order.automation == ProductionAutomation::Annual;
}

bool production_kind_applicable(PrimaryRaceTrait trait, ProductionKind kind)
{
    if (trait != PrimaryRaceTrait::HabitatCivilization) return true;
    return kind != ProductionKind::Factory && kind != ProductionKind::Mine
        && kind != ProductionKind::AdvancedFactory && kind != ProductionKind::AdvancedMine
        && kind != ProductionKind::Terraforming
        && !industry_upgrade_kind(kind) && !reconstruction_kind(kind);
}
bool production_template_applicable(PrimaryRaceTrait trait, const ProductionTemplate& value)
{
    return std::all_of(value.items.begin(), value.items.end(), [=](const auto& item) {
        return production_kind_applicable(trait, item.kind);
    });
}
bool apply_production_batch(const GameState& state, Planet& planet, const QueueProductionBatchOrder& order)
{
    if (planet.id != order.colony || !production_batch_valid(order)) return false;
    if (const auto* player = find_player(state, planet.owner);
        player && !production_kind_applicable(player->race.primaryTrait, order.kind)) return false;
    if (industry_upgrade_kind(order.kind) && order.quantity > industry_upgrade_available(planet, order.kind)) return false;
    if (order.kind == ProductionKind::ResonanceLaboratory) return apply_resonance_order(state, planet, {planet.id});
    if (engineering_kind(order.kind)) return apply_planetary_engineering_order(state,planet,
        {planet.id,engineering_project_kind(order.kind),EngineeringAction::StartOrResume,10});
    if (reconstruction_kind(order.kind) && order.quantity>reconstruction_available(planet,order.kind)) return false;
    if (order.kind==ProductionKind::CleanupContamination && order.quantity>cleanup_units_available(planet)) return false;
    if (order.kind == ProductionKind::Terraforming
        && !next_terraforming_environment(state, planet.owner, planet)) return false;
    if (order.kind == ProductionKind::ColonyDefense && !colony_defenses_available(state,planet.owner)) return false;
    if (order.kind == ProductionKind::LocalRadar && planet.radar != PlanetaryRadarLevel::None) return false;
    if (order.kind == ProductionKind::PlanetaryRadar && planet.radar == PlanetaryRadarLevel::Full) return false;
    planet.productionQueue.push_back({order.kind, production_cost(order.kind), 0,
        order.automation, order.quantity});
    return true;
}

bool production_template_valid(const ProductionTemplate& value)
{
    if (value.name.empty() || value.name.size() > 80 || value.items.empty() || value.items.size() > 64
        || std::none_of(value.name.begin(), value.name.end(), [](unsigned char c) { return !std::isspace(c); })) return false;
    return std::all_of(value.items.begin(), value.items.end(), [](const ProductionItem& item) {
        return item.kind != ProductionKind::ResonanceLaboratory && !engineering_kind(item.kind) && !recovery_kind(item.kind) && !item.autoGenerated && item.shipDesign == 0 && !item.station
            && item.queueId == 0 && item.remainingCost == production_cost(item.kind)
            && production_batch_valid({0, item.kind, item.quantity, item.automation});
    });
}

std::vector<ProductionTemplate> colony_development_presets()
{
    const auto step = [](ProductionKind kind, std::uint32_t count = 1,
        ProductionAutomation mode = ProductionAutomation::None) {
        return ProductionItem{kind, production_cost(kind), 0, mode, count};
    };
    const auto radar = step(ProductionKind::LocalRadar);
    const auto factories = step(ProductionKind::Factory, 3);
    const auto mines = step(ProductionKind::Mine, 3);
    const auto annualFactories = step(ProductionKind::Factory, 3, ProductionAutomation::Annual);
    const auto annualMines = step(ProductionKind::Mine, 3, ProductionAutomation::Annual);
    return {{"Fast Link", {radar, factories, mines}},
        {"Industry First", {factories, radar, mines, annualFactories, annualMines}},
        {"Mining First", {mines, radar, factories, annualFactories, annualMines}}};
}

bool set_production_template(Player& player, const SetProductionTemplateOrder& order)
{
    if (order.renameSource && !order.remove) return false;
    auto found = std::find_if(player.productionTemplates.begin(), player.productionTemplates.end(),
        [&](const auto& value) { return value.name == order.value.name; });
    if (order.remove) {
        if (found == player.productionTemplates.end()) return false;
        player.productionTemplates.erase(found);
        return true;
    }
    if (!production_template_valid(order.value)
        || !production_template_applicable(player.race.primaryTrait, order.value)
        || (found == player.productionTemplates.end() && player.productionTemplates.size() >= 16)) return false;
    if (order.value.defaultForNewColonies)
        for (auto& value : player.productionTemplates) value.defaultForNewColonies = false;
    if (found == player.productionTemplates.end()) player.productionTemplates.push_back(order.value);
    else *found = order.value;
    return true;
}

std::size_t apply_production_template_edit(Player& player, const std::vector<Order>& orders, std::size_t index)
{
    if (index >= orders.size()) return 1;
    const auto* edit = std::get_if<SetProductionTemplateOrder>(&orders[index]);
    if (!edit) return 1;
    if (edit->remove && edit->renameSource) {
        if (index + 1 >= orders.size()) return 1;
        const auto* replacement = std::get_if<SetProductionTemplateOrder>(&orders[index + 1]);
        if (replacement && !replacement->remove) {
            Player candidate;
            candidate.id = player.id; candidate.race = player.race;
            candidate.productionTemplates = player.productionTemplates;
            if (set_production_template(candidate, *edit)) {
                if (set_production_template(candidate, *replacement))
                    player.productionTemplates = std::move(candidate.productionTemplates);
                return 2;
            }
        } else return 1;
    }
    (void)set_production_template(player, *edit);
    return 1;
}

bool apply_production_template(Planet& planet, const Player& player, const std::string& name,
    detail::ProductionQueueIdentity* identity, std::size_t order)
{
    if (planet.owner != player.id) return false;
    const auto found = std::find_if(player.productionTemplates.begin(), player.productionTemplates.end(),
        [&](const auto& value) { return value.name == name; });
    if (found == player.productionTemplates.end() || !production_template_valid(*found)
        || !production_template_applicable(player.race.primaryTrait, *found)) return false;
    std::erase_if(planet.productionQueue, [](const auto& item) { return item.automation != ProductionAutomation::None; });
    for(auto item:found->items){item.queueId=0;planet.productionQueue.push_back(std::move(item));}
    if(identity)identity->template_applied(planet.id,order,found->items.size(),planet.productionQueue);
    return true;
}

void apply_default_production_template(const GameState& state, Planet& planet)
{
    const auto* player = find_player(state, planet.owner);
    if (!player) return;
    const auto found = std::find_if(player->productionTemplates.begin(), player->productionTemplates.end(),
        [](const auto& value) { return value.defaultForNewColonies; });
    if (found != player->productionTemplates.end()) (void)apply_production_template(planet, *player, found->name);
}

std::uint32_t colony_research_allocation(const GameState& state, const Planet& planet, std::uint32_t output)
{
    const auto* player = find_player(state, planet.owner);
    if (!player || !player->technology.researchActive
        || std::all_of(player->technology.levels.begin(), player->technology.levels.end(), [](auto level) { return level >= kMaximumResearchLevel; })) return 0;
    const auto requested = static_cast<std::uint32_t>(
        std::uint64_t(output) * player->technology.researchAllocationPercent / 100U);
    const bool bootstrappingReceiver = planet.radar == PlanetaryRadarLevel::None
        && std::any_of(planet.productionQueue.begin(), planet.productionQueue.end(),
            [](const ProductionItem& item) { return item.kind == ProductionKind::LocalRadar; });
    // A remote settlement must always be able to bootstrap its local receiver,
    // including when the empire's research allocation is set to 100%.
    return bootstrappingReceiver && output > 0 ? std::min(requested, output - 1) : requested;
}

std::optional<OrbitalStationId> complete_orbital_station_production(
    GameState& state, const Planet& planet, const std::optional<StationConstruction>& construction)
{
    if (construction) {
        if (!complete_station_construction(state, planet, *construction)) return std::nullopt;
        return find_orbital_station_at_planet(state, planet.id)->id;
    }
    if (find_orbital_station_at_planet(state, planet.id) || orbital_base_at(state, planet.id))
        return std::nullopt;
    const auto id = state.nextOrbitalStationId++;
    state.orbitalStations.push_back({
        id, planet.owner, planet.id, planet.name + " Orbital Dock", OrbitalStationHullType::OrbitalDock,
        {OrbitalStationModule::Shipyard, OrbitalStationModule::RefuelingDepot},
    });
    return id;
}

ColonyProductionResolution resolve_colony_production(const GameState& state, Planet& planet, bool hasShipyard, std::optional<bool> engineeringSupport)
{
    ColonyProductionResolution result;
    result.hasShipyard = hasShipyard;
    result.engineeringSupport=engineeringSupport ? *engineeringSupport : engineering_station_available(state,planet);
    planet.engineering.operational=planet.engineering.kind!=PlanetaryEngineeringKind::None
        && planet.engineering.work==engineering_work(planet.engineering.kind) && planet.engineering.strength>0
        && planet.owner && (total_colony_population(planet) || surface_sheltered(planet)) && result.engineeringSupport && engineering_operation_available(state,planet)
        && (!surface_sheltered(planet) || !planet.engineering.transformation.paused);
    if (planet.owner == 0) return result;
    const auto* player = find_player(state, planet.owner);
    const bool native = native_orbital_race(state, planet.owner);
    const auto upkeep=native ? service_native_orbit(state, planet)
        : service_orbital_habitat(state,planet,result.engineeringSupport);
    const auto gross=colony_output(state, planet);
    const auto output=gross-std::min(gross,upkeep);
    const bool researchActive = player && player->technology.researchActive;
    const auto allocated = colony_research_allocation(state, planet, output);
    result.researchPoints = allocated;
    auto available = output - allocated;
    auto& queue = planet.productionQueue;
    std::vector<std::size_t> origins(queue.size());
    std::iota(origins.begin(), origins.end(), 0);
    std::vector<std::uint32_t> annualUsed(queue.size());
    planet.productionWaitingForMinerals = false;
    planet.productionWaitingForShipyard = false;
    const auto* station = find_orbital_station_at_planet(state, planet.id);
    auto shipyardHull = station ? std::optional{station->hull} : std::nullopt;
    bool stationExists = hasShipyard || station || orbital_base_at(state,planet.id);
    const auto erase = [&](std::size_t index) {
        queue.erase(queue.begin() + index);
        origins.erase(origins.begin() + index);
    };
    const auto complete = [&](const ProductionItem& item, std::size_t origin, bool finishedBatch) {
        subtract_minerals(planet.minerals, production_item_mineral_cost(state, item));
        if (item.kind == ProductionKind::Factory) ++planet.industry;
        else if (item.kind == ProductionKind::Mine) ++planet.mines;
        else if (item.kind == ProductionKind::AdvancedFactory) { ++planet.industry; ++planet.advancedFactories; }
        else if (item.kind == ProductionKind::AdvancedMine) { ++planet.mines; ++planet.advancedMines; }
        else if (item.kind == ProductionKind::UpgradeFactory) ++planet.advancedFactories;
        else if (item.kind == ProductionKind::UpgradeMine) ++planet.advancedMines;
        else if (reconstruction_kind(item.kind)) {
            if(item.kind==ProductionKind::ReconstructFactory) { ++planet.industry; ++planet.warDamage.factoriesReconstructed; }
            else { ++planet.mines; ++planet.warDamage.minesReconstructed; }
            planet.warDamage.lastReconstructionTurn=state.turn+1;
        }
        else if(item.kind==ProductionKind::CleanupContamination) {
            auto& damage=planet.warDamage;
            damage.contamination-=std::min<unsigned>(damage.contamination,kContaminationCleanup);
            damage.lastCleanupTurn=state.turn+1;
            planet.observedHabitability.reset();
        }
        else if (item.kind == ProductionKind::ColonyDefense) ++planet.defenses;
        else if (item.kind == ProductionKind::LocalRadar) planet.radar = std::max(planet.radar, PlanetaryRadarLevel::Local);
        else if (item.kind == ProductionKind::PlanetaryRadar) planet.radar = PlanetaryRadarLevel::Full;
        else if (item.kind == ProductionKind::Terraforming) (void)terraform_planet(state, planet);
        else if (item.kind == ProductionKind::OrbitalStation) {
            stationExists = true;
            result.hasShipyard = !item.station || item.station->loadout.shipyard;
            shipyardHull = item.station ? item.station->loadout.hull : OrbitalStationHullType::OrbitalDock;
            result.engineeringSupport=item.station && station_hull_at_least(item.station->loadout.hull,OrbitalStationHullType::Starbase)
                && item.station->loadout.shipyard;
        }
        const auto habitability = item.kind == ProductionKind::Terraforming
            ? std::optional{current_planet_habitability(state, planet, state.turn + 1)}
            : std::nullopt;
        result.completions.push_back({item, origin, finishedBatch,
            item.kind == ProductionKind::UpgradeFactory ? planet.advancedFactories
            : item.kind == ProductionKind::UpgradeMine ? planet.advancedMines
            : item.kind == ProductionKind::Factory || item.kind==ProductionKind::ReconstructFactory || item.kind==ProductionKind::AdvancedFactory ? planet.industry
            : item.kind == ProductionKind::Mine || item.kind==ProductionKind::ReconstructMine || item.kind==ProductionKind::AdvancedMine ? planet.mines
            : item.kind == ProductionKind::ColonyDefense ? planet.defenses : 0U, habitability});
    };
    std::uint32_t engineeringUsed=0;
    std::uint32_t resonanceUsed=0;
    std::size_t index = 0;
    while (index < queue.size()) {
        const auto origin = origins[index];
        const auto industrialKind = queue[index].kind;
        const auto* design = industrialKind == ProductionKind::ColonyShip
            ? find_ship_design(state, queue[index].shipDesign ? queue[index].shipDesign : kColonyShipDesignId)
            : nullptr;
        if (design && design->retired) { erase(index); continue; }
        if (player && !production_kind_applicable(player->race.primaryTrait, industrialKind)) {
            erase(index); continue;
        }
        // Paid work stays queued, but completion also needs an operating colony.
        // Zero available work alone must not block a normally supplied station.
        if (native && planet.nativeOrbit.service != HabitatService::Normal) break;
        // Residents can grow while a downgrade waits behind earlier work.
        // Keep its paid work until evacuation makes the target housing fit.
        if (queue[index].station && station_refit_over_capacity(state,planet,*queue[index].station)) break;
        const bool factoryBuild = industrialKind == ProductionKind::Factory || industrialKind == ProductionKind::AdvancedFactory;
        const bool mineBuild = industrialKind == ProductionKind::Mine || industrialKind == ProductionKind::AdvancedMine;
        if (industry_upgrade_kind(industrialKind) || factoryBuild || mineBuild) {
            const auto total = factoryBuild || industrialKind == ProductionKind::UpgradeFactory ? planet.industry : planet.mines;
            const auto advanced = industrialKind == ProductionKind::UpgradeFactory ? planet.advancedFactories : planet.advancedMines;
            const auto eligible = industry_upgrade_kind(industrialKind) ? total - std::min(total, advanced)
                : std::numeric_limits<std::uint32_t>::max() - total;
            if (!eligible) {
                if (queue[index].automation != ProductionAutomation::None) { ++index; continue; }
                erase(index); continue;
            }
            if (queue[index].automation == ProductionAutomation::None)
                queue[index].quantity = std::min(queue[index].quantity, eligible);
        }
        if (queue[index].kind == ProductionKind::ResonanceLaboratory) {
            auto& lab = planet.resonanceLab;
            if (!lab.started || lab.work >= kResonanceWork) { erase(index); continue; }
            const auto work = advance_resonance_laboratory(state, planet, available, result.engineeringSupport,
                kResonanceWorkPerYear - resonanceUsed);
            resonanceUsed += work; available -= work; queue[index].remainingCost = kResonanceWork - lab.work;
            if (lab.work == kResonanceWork) { result.completions.push_back({queue[index], origin, true, 1}); erase(index); continue; }
            if (resonanceUsed < kResonanceWorkPerYear && available > 0) break;
            ++index; continue;
        }
        if(engineering_kind(queue[index].kind)) {
            auto& e=planet.engineering;
            if(engineering_project_kind(queue[index].kind)!=e.kind || e.work>=engineering_work(e.kind)) { erase(index); continue; }
            const auto work=advance_planetary_engineering(state,planet,available,result.engineeringSupport,
                kEngineeringWorkPerYear-engineeringUsed);
            engineeringUsed+=work; available-=work; queue[index].remainingCost=engineering_work(e.kind)-e.work;
            if(e.work<engineering_work(e.kind) && available>0 && engineeringUsed<kEngineeringWorkPerYear && result.engineeringSupport
                && planetary_engineering_available(state,planet.owner,e.kind)) planet.productionWaitingForMinerals=true;
            if(e.work==engineering_work(e.kind)) { result.completions.push_back({queue[index],origin,true,1}); erase(index); continue; }
            // Bounded annual assembly leaves surplus production for later items.
            // Missing infrastructure/materials hold manual queue priority.
            if(engineeringUsed<kEngineeringWorkPerYear && available>0) break;
            ++index; continue;
        }
        if(reconstruction_kind(queue[index].kind)) {
            const auto installed=queue[index].kind==ProductionKind::ReconstructFactory?planet.industry:planet.mines;
            const auto eligible=std::min(reconstruction_remaining(planet,queue[index].kind),
                std::uint64_t(std::numeric_limits<std::uint32_t>::max()-installed));
            if(!eligible) { erase(index); continue; } // Never charge for imaginary or already repaired ruins.
            queue[index].quantity=std::uint32_t(std::min(std::uint64_t(queue[index].quantity),eligible));
        }
        if(queue[index].kind==ProductionKind::CleanupContamination) {
            const auto remaining=cleanup_units_remaining(planet);
            if(!remaining) { erase(index); continue; }
            queue[index].quantity=std::min(queue[index].quantity,remaining);
        }
        if (queue[index].kind == ProductionKind::Research || queue[index].quantity == 0
            || (queue[index].kind == ProductionKind::OrbitalStation
                && (queue[index].station ? !station_construction_valid(state,planet,*queue[index].station) : stationExists))
            || (queue[index].kind == ProductionKind::LocalRadar && planet.radar != PlanetaryRadarLevel::None)
            || (queue[index].kind == ProductionKind::PlanetaryRadar && planet.radar == PlanetaryRadarLevel::Full)
            || (queue[index].kind == ProductionKind::ColonyDefense
                && ((planet.defenses >= kMaximumColonyDefenses && queue[index].automation == ProductionAutomation::None)
                    || !colony_defenses_available(state,planet.owner)))) { erase(index); continue; }
        if(queue[index].kind==ProductionKind::ShipRefit && (!result.hasShipyard || !queue[index].refit || !ship_refit_available(state,planet,*queue[index].refit,result.hasShipyard))) {planet.productionWaitingForShipyard=true;break;}
        const auto kind = queue[index].kind;
        const bool automatic = queue[index].automation != ProductionAutomation::None;
        if (automatic) {
            const auto rule = queue[index];
            while (annualUsed[origin] < rule.quantity) {
                if ((factoryBuild && planet.industry == std::numeric_limits<std::uint32_t>::max())
                    || (mineBuild && planet.mines == std::numeric_limits<std::uint32_t>::max())) break;
                if (kind == ProductionKind::ColonyDefense && planet.defenses >= kMaximumColonyDefenses) break;
                if (kind == ProductionKind::Terraforming
                    && ((rule.automation == ProductionAutomation::MinTerraform
                            && player_planet_habitability(state, planet.owner, planet, state.turn) >= 0)
                        || !next_terraforming_environment(state, planet.owner, planet))) break;
                ProductionItem work{kind, production_cost(kind), 0, ProductionAutomation::None, 1, true};
                // Auto rules cannot monopolize production while lacking minerals.
                if (!mineral_cargo_sufficient(planet.minerals, production_item_mineral_cost(state, work))) break;
                if (available == 0) break;
                const auto spent = std::min(available, work.remainingCost);
                work.remainingCost -= spent;
                available -= spent;
                if (work.remainingCost != 0) {
                    queue.insert(queue.begin() + index, work);
                    origins.insert(origins.begin() + index, origin);
                    ++index; // The unfinished normal build precedes its persistent rule.
                    break;
                }
                ++annualUsed[origin];
                complete(work, origin, false);
            }
            ++index;
            continue;
        }
        if (kind == ProductionKind::Terraforming && !next_terraforming_environment(state, planet.owner, planet)) {
            erase(index); // No eligible work remains: surplus manual terraforming is discarded without charge.
            continue;
        }
        if (kind == ProductionKind::ColonyShip && (!result.hasShipyard
                || (design && shipyardHull && !ship_fits_shipyard(*shipyardHull, *design)))) {
            planet.productionWaitingForShipyard = true;
            break;
        }
        const bool orbitalAssistance = recovery_kind(kind)
            && orbital_recovery_available(state, planet.owner, result.hasShipyard);
        auto& remainingWork = queue[index].remainingCost;
        const auto spent = std::min(available, recovery_production_cost(remainingWork, orbitalAssistance));
        available -= spent;
        remainingWork -= spent;
        if (orbitalAssistance) remainingWork -= std::min(remainingWork, spent);
        if (remainingWork != 0) break;
        if (!mineral_cargo_sufficient(planet.minerals, production_item_mineral_cost(state, queue[index]))) {
            planet.productionWaitingForMinerals = true;
            break;
        }
        const auto completed = queue[index];
        const bool finished = completed.quantity == 1;
        if (completed.autoGenerated && index + 1 < queue.size()
            && queue[index + 1].automation != ProductionAutomation::None && queue[index + 1].kind == kind)
            ++annualUsed[origins[index + 1]];
        complete(completed, origin, finished);
        if (finished) erase(index);
        else { --queue[index].quantity; queue[index].remainingCost = production_item_cost(state, queue[index]); }
    }
    if (researchActive) result.researchPoints += available;
    planet.engineering.operational=planet.engineering.kind!=PlanetaryEngineeringKind::None
        && planet.engineering.work==engineering_work(planet.engineering.kind) && planet.engineering.strength>0
        && planet.owner && (total_colony_population(planet) || surface_sheltered(planet)) && result.engineeringSupport && engineering_operation_available(state,planet)
        && (!surface_sheltered(planet) || !planet.engineering.transformation.paused);
    result.queueOrigins = std::move(origins);
    return result;
}

namespace {
GameState project_production(const GameState& state, const PlayerOrders& pending,
    std::vector<detail::QueueEditTarget>* targets)
{
    std::optional<detail::ProductionQueueIdentity> identity;
    if(targets)identity.emplace(state);
    std::size_t previousOrder=0;
    // Start from received state, not an already cargo-projected state. Admission
    // uses each order's boundary; later cargo affects final housing/stock but
    // cannot retroactively erase an accepted project or shift queue indices.
    // Creation/deletion run at their own order boundary too; applying them
    // first would shift indices used by earlier queue edits.
    return detail::project_order_boundary_state(state, pending,
        [&](GameState& result, std::size_t& orderIndex) {
        if(identity){identity->synchronize(result,previousOrder);(*targets)[orderIndex]=identity->target(pending.orders[orderIndex]);previousOrder=orderIndex;}
        std::visit([&](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, SetResearchAllocationOrder> || std::is_same_v<T, SetResearchPlanOrder>) {
            // Forecast settings must follow the research orders accepted by End Turn.
            const auto player=std::find_if(result.players.begin(),result.players.end(),
                [&](const auto& p){return p.id==pending.player;});
            if(player==result.players.end())return;
            if constexpr (std::is_same_v<T, SetResearchAllocationOrder>) {
                if(value.percent<=100)player->technology.researchAllocationPercent=value.percent;
            } else {
                const auto validField=[](ResearchField field){return std::size_t(field)<kResearchFieldCount;};
                if((value.active && !validField(value.focus)) || (!value.active && !value.queuedFocuses.empty())
                    || !std::all_of(value.queuedFocuses.begin(),value.queuedFocuses.end(),validField))return;
                player->technology.researchActive=value.active;
                if(value.active)player->technology.focus=value.focus;
                player->technology.queuedFocuses=value.queuedFocuses;
            }
        } else if constexpr (std::is_same_v<T, SetResonanceLaboratoryOrder>) {
            const auto p=std::find_if(result.planets.begin(),result.planets.end(),[&](const auto& p){return p.id==value.colony && p.owner==pending.player;});
            if(p!=result.planets.end()) (void)apply_resonance_order(result,*p,value);
        } else if constexpr (std::is_same_v<T, SetPlanetaryEngineeringOrder>) {
            const auto p=std::find_if(result.planets.begin(),result.planets.end(),[&](const auto& p){return p.id==value.colony && p.owner==pending.player;});
            if(p!=result.planets.end()) (void)apply_planetary_engineering_order(result,*p,value);
        } else if constexpr (std::is_same_v<T, QueueStationOrder>) {
            (void)queue_station_construction(result,pending.player,value);
        } else if constexpr (std::is_same_v<T, SetProductionTemplateOrder>) {
            const auto player = std::find_if(result.players.begin(), result.players.end(),
                [&](const auto& entry) { return entry.id == pending.player; });
            if (player != result.players.end())
                orderIndex += apply_production_template_edit(*player, pending.orders, orderIndex) - 1;
        } else if constexpr (std::is_same_v<T, QueueProductionBatchOrder> || std::is_same_v<T, ApplyProductionTemplateOrder>
            || std::is_same_v<T, QueueProductionOrder> || std::is_same_v<T, QueueShipDesignOrder>
            || std::is_same_v<T, ReorderProductionQueueOrder> || std::is_same_v<T, CancelProductionOrder>) {
            const auto found = std::find_if(result.planets.begin(), result.planets.end(),
                [&](const auto& entry) { return entry.id == value.colony && entry.owner == pending.player; });
            if (found == result.planets.end()) return;
            auto& colony = *found;
            std::erase_if(colony.productionQueue, [](const auto& item) { return item.kind == ProductionKind::Research; });
            auto& queue = colony.productionQueue;
            if constexpr (std::is_same_v<T, QueueProductionBatchOrder>) (void)apply_production_batch(result, colony, value);
            else if constexpr (std::is_same_v<T, ApplyProductionTemplateOrder>) {
                if (const auto* player = find_player(result, pending.player)) (void)apply_production_template(colony, *player, value.name,identity?&*identity:nullptr,orderIndex);
            } else if constexpr (std::is_same_v<T, CancelProductionOrder>) {
                if (value.index < queue.size()) {
                    queue.erase(queue.begin() + value.index);
                    if(identity)identity->erased(value.colony,value.index,queue);
                }
            } else if constexpr (std::is_same_v<T, ReorderProductionQueueOrder>) {
                if (value.fromIndex < queue.size() && value.toIndex < queue.size()) {
                    auto item = queue[value.fromIndex];
                    queue.erase(queue.begin() + value.fromIndex);
                    queue.insert(queue.begin() + value.toIndex, item);
                    if(identity)identity->moved(value.colony,value.fromIndex,value.toIndex,queue);
                }
            } else if constexpr (std::is_same_v<T, QueueShipDesignOrder>) {
                if (const auto* design = resolve_ship_design_order(result, pending.player, value);
                    design && design->owner == pending.player && ship_design_valid(*design)
                    && shipyard_can_build(result, colony, *design))
                    queue.push_back({ProductionKind::ColonyShip, ship_design_cost(*design), design->id});
            } else if constexpr (std::is_same_v<T, QueueProductionOrder>) {
                if (production_batch_valid({colony.id, value.kind}) || engineering_kind(value.kind) || recovery_kind(value.kind) || value.kind == ProductionKind::Factory || value.kind == ProductionKind::Mine || value.kind == ProductionKind::Terraforming || value.kind == ProductionKind::ColonyDefense)
                    (void)apply_production_batch(result, colony, {colony.id, value.kind});
                else if (value.kind == ProductionKind::OrbitalStation && !find_orbital_station_at_planet(result, colony.id) && !orbital_base_at(result,colony.id)
                    && std::none_of(queue.begin(), queue.end(), [](const auto& item) { return item.kind == ProductionKind::OrbitalStation; }))
                    queue.push_back({value.kind, kOrbitalDockCost});
                else if (value.kind == ProductionKind::ColonyShip) {
                    const auto design = std::find_if(result.shipDesigns.begin(), result.shipDesigns.end(),
                        [&](const auto& candidate) {
                            return !candidate.retired && candidate.owner == pending.player
                                && ship_design_can_colonize(candidate) && shipyard_can_build(result, colony, candidate);
                        });
                    if (design != result.shipDesigns.end()) queue.push_back({value.kind, ship_design_cost(*design), design->id});
                }
            }
        }
    }, pending.orders[orderIndex]); });
}
}

GameState planned_production_state(const GameState& state,const PlayerOrders& pending) {
    return project_production(state,pending,nullptr);
}
std::vector<detail::QueueEditTarget> production_queue_edit_targets(const GameState& state,const PlayerOrders& pending) {
    std::vector<detail::QueueEditTarget> targets(pending.orders.size());
    (void)project_production(state,pending,&targets);return targets;
}

std::optional<std::string> production_queue_edit_error(const GameState& received,const PlayerOrders& pending,const Order& proposed) {
    PlanetId colony{};
    if(const auto* cancel=std::get_if<CancelProductionOrder>(&proposed))colony=cancel->colony;
    else if(const auto* move=std::get_if<ReorderProductionQueueOrder>(&proposed))colony=move->colony;
    else return {};
    const auto* planet=find_planet(received,colony);if(!planet)return {};
    if(std::all_of(planet->productionQueue.begin(),planet->productionQueue.end(),[](const auto& item){return item.queueId!=0;})
        || detail::current_production_queue_receipt(received,*planet))return {};
    auto trial=pending;trial.orders.push_back(proposed);
    const auto targets=production_queue_edit_targets(received,trial);
    const auto& target=targets.back();
    const auto unknown=[&](const auto& origin){return origin && origin->initial
        && origin->ordinal<planet->productionQueue.size() && !planet->productionQueue[origin->ordinal].queueId;};
    if(unknown(target.source) || unknown(target.destination))
        return "This older colony report cannot identify the selected order. Wait for a newer colony report before changing this row.";
    return {};
}

} // namespace suns
