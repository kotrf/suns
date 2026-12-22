#include "suns/orbital_habitats.hpp"
#include "main_window.hpp"
#include "suns/campaign.hpp"
#include "suns/planetary_recovery.hpp"
#include "suns/stations.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/reconnaissance.hpp"

#include "suns/communications.hpp"

#include <QTreeWidget>

#include <algorithm>

namespace suns {

namespace {

const StarSystem* findStarAtPosition(const GameState& state, Position position)
{
    const auto it = std::find_if(state.stars.begin(), state.stars.end(), [&](const StarSystem& star) {
        return same_position(star.position, position);
    });
    return it == state.stars.end() ? nullptr : &*it;
}

QString mineralBill(const MineralCargo& minerals)
{
    return QString("I %1 / B %2 / G %3")
        .arg(minerals.ironium, 0, 'f', 0)
        .arg(minerals.boranium, 0, 'f', 0)
        .arg(minerals.germanium, 0, 'f', 0);
}

QString productionLine(const GameState& state, const Planet& planet, bool hasShipyard)
{
    if (planet.productionQueue.empty()) return "Idle";
    const auto& item = planet.productionQueue.front();

    QString name;
    if (item.kind == ProductionKind::Research) {
        name = "Ongoing Research";
    } else if (item.kind == ProductionKind::AdvancedFactory) {
        name = "Advanced factory";
    } else if (item.kind == ProductionKind::AdvancedMine) {
        name = "Advanced mine";
    } else if (item.kind == ProductionKind::UpgradeFactory) {
        name = "Upgrade factory";
    } else if (item.kind == ProductionKind::UpgradeMine) {
        name = "Upgrade mine";
    } else if (item.kind == ProductionKind::Factory) {
        name = "Basic factory";
    } else if (item.kind == ProductionKind::Mine) {
        name = "Mine";
    } else if (item.kind == ProductionKind::ReconstructFactory) {
        name = "Factory reconstruction";
    } else if (item.kind == ProductionKind::ReconstructMine) {
        name = "Mine reconstruction";
    } else if (item.kind == ProductionKind::CleanupContamination) {
        name = "Contamination cleanup";
    } else if (item.kind == ProductionKind::ColonyDefense) {
        name = "Colony Defense";
    } else if (item.kind == ProductionKind::Terraforming) {
        name = "Terraforming";
    } else if (item.kind == ProductionKind::OrbitalStation) {
        name = item.station ? QString("%1 %2").arg(item.station->refitStation ? "Refit" : "Build").arg(station_hull_spec(item.station->loadout.hull).name) : "Orbital Dock";
    } else {
        const auto designId = item.shipDesign != 0 ? item.shipDesign : kColonyShipDesignId;
        if (const auto* design = find_ship_design(state, designId)) name = QString::fromStdString(design->name);
        else name = "Ship";
    }

    if (item.automation != ProductionAutomation::None)
        return QString("%1: up to %2 / year ↻").arg(name).arg(item.quantity);
    if (item.kind == ProductionKind::Research) {
        QString text = "Ongoing Research — all available production becomes empire RP";
        if (planet.productionQueue.size() > 1) {
            text += QString(" • +%1 queued").arg(static_cast<qulonglong>(planet.productionQueue.size() - 1));
        }
        return text;
    }

    const auto minerals = production_item_mineral_cost(state, item);
    const bool orbitalAssistance = recovery_kind(item.kind)
        && orbital_recovery_available(state, planet.owner, hasShipyard);
    const auto remaining = recovery_production_cost(item.remainingCost, orbitalAssistance);
    QString text;
    if (remaining == 0 && !mineral_cargo_sufficient(planet.minerals, minerals)) {
        text = QString("%1 — <span style='color:#e4b77d'><b>waiting for minerals</b></span> (%2)")
                   .arg(name, mineralBill(minerals));
    } else {
        text = QString("%1 — %2 production remaining • %3")
                   .arg(name)
                   .arg(remaining)
                   .arg(mineralBill(minerals));
    }
    if (planet.productionQueue.size() > 1) {
        text += QString(" • +%1 queued").arg(static_cast<qulonglong>(planet.productionQueue.size() - 1));
    }
    return text;
}

QString arrivalName(const FleetArrivalAction& action)
{
    const auto cargo = [&] {
        switch (action.cargo) {
        case FleetCargoKind::OrbitalColonists: return QString("orbital colonists");
        case FleetCargoKind::Colonists: return QString("colonists");
        case FleetCargoKind::Ironium: return QString("Ironium");
        case FleetCargoKind::Boranium: return QString("Boranium");
        case FleetCargoKind::Germanium: return QString("Germanium");
        case FleetCargoKind::All: return QString("cargo");
        case FleetCargoKind::Xenocrystal: return QString("xenocrystals");
        }
        return QString("cargo");
    };
    switch (action.kind) {
    case FleetArrivalActionKind::None: return "none";
    case FleetArrivalActionKind::LoadMinerals: return QString("load %1; source reserve %2 kt; depart >= %3 kt").arg(cargo()).arg(action.mineralReserve).arg(action.mineralMinimum);
    case FleetArrivalActionKind::LoadAllAvailable: return QString("load all %1").arg(cargo());
    case FleetArrivalActionKind::UnloadTransportStop:
        return QString("deliver %1 up to %2 kt (0 = all); carry surplus onward").arg(cargo()).arg(action.destinationTarget);
    case FleetArrivalActionKind::UnloadTransportLine:
        if(action.transportDestinationFleet)return QString("supply installation #%1; keep surplus aboard").arg(action.transportDestinationFleet);
        if(action.destinationTarget)return QString("top up %1 to %2 kt; keep surplus aboard").arg(cargo()).arg(action.destinationTarget);
        [[fallthrough]];
    case FleetArrivalActionKind::UnloadAll: return QString("unload all %1").arg(cargo());
    case FleetArrivalActionKind::Refuel: return "refuel";
    case FleetArrivalActionKind::Colonize: return "colonize";
    case FleetArrivalActionKind::LayMinefields: return "lay minefields";
    case FleetArrivalActionKind::SweepMinefields: return "sweep hostile mines";
    case FleetArrivalActionKind::BombardColony: return "bombard enemy colony";
    case FleetArrivalActionKind::FieldResearch: return "field research";
    case FleetArrivalActionKind::RecoverWreckage: return "recover wreckage";
    case FleetArrivalActionKind::ScrapFleet: return "Scrap Fleet";
    case FleetArrivalActionKind::BroadcastDecoy: return "Broadcast Decoy";
    case FleetArrivalActionKind::ScanOnce: return "Scan once";
    case FleetArrivalActionKind::RecoverSample: return "recover scientific specimen";
    case FleetArrivalActionKind::DeployOutpost: return "deploy permanent outpost";
    case FleetArrivalActionKind::SupplyOutpost: return QString("transfer fuel; keep %1 mg").arg(action.reserveFuel);
    case FleetArrivalActionKind::RemoteMining: return "remote mining";
    case FleetArrivalActionKind::MergeWithFleet: return "merge with fleet";
    }
    return "none";
}

MineralCargo remoteMiningAtPlanet(const GameState& state, PlayerId player, const Planet& planet)
{
    MineralCargo total;
    const auto* star = find_star(state, planet.star);
    if (!star) return total;
    for (const auto& fleet : state.fleets) {
        if (fleet.owner != player || fleet.task != FleetTask::RemoteMining
            || !same_position(fleet.position, star->position)) {
            continue;
        }
        for (const auto& stack : fleet_ship_stacks(fleet)) {
            const auto* design = find_ship_design(state, stack.design);
            if (!design || !ship_design_can_remote_mine(*design)) continue;
            const auto yield = projected_remote_mining(state, planet, *design);
            total.ironium += yield.ironium * stack.count;
            total.boranium += yield.boranium * stack.count;
            total.germanium += yield.germanium * stack.count;
        }
    }
    return total;
}

} // namespace

QString MainWindow::selectedPlanetPanelSummary() const
{
    const auto* star = selectedStar();
    if (!star) return "<span style='color:#8090a2'>No system selected.</span>";
    const auto& received = receivedPlayerState();

    QStringList lines;
    lines << QString("<b>%1</b>").arg(QString::fromStdString(star->name));
    if (const auto age = system_intel_age(received, pendingOrders_.player, star->id)) {
        lines << (*age == 0
                ? "Planetary intelligence: <b>current</b>"
                : QString("Planetary intelligence: <b>%1 year%2 old</b>")
                      .arg(static_cast<qulonglong>(*age)).arg(*age == 1 ? "" : "s"));
    } else {
        lines << "Planetary intelligence: <b>never scanned</b>";
    }

    if (!is_surveyed(received, pendingOrders_.player, star->id)) {
        if (survey_level(received, pendingOrders_.player, star->id) >= SurveyLevel::SystemScan) {
            lines << "<b>SYSTEM CONTACT</b> — ordinary scanner data received";
            lines << "Planetary parameters require orbit or a penetrating scanner.";
        } else {
            lines << "<b>UNSURVEYED</b> — planetary data unknown";
            lines << "Bring the star inside friendly sensor coverage to detect it.";
        }
        return lines.join("<br>");
    }

    const auto* planet = find_planet_at_star(received, star->id);
    if (!planet) {
        lines << "No planet in this system.";
        return lines.join("<br>");
    }

    const auto knownHabitability = known_planet_habitability(received, pendingOrders_.player, planet->id);
    const auto knownOwner = known_planet_owner(received, pendingOrders_.player, planet->id);
    const auto estimated = survey_level(received, pendingOrders_.player, star->id) == SurveyLevel::BasicScan;
    lines << QString("%1 • Habitability <b>%2%3%</b>")
                 .arg(QString::fromStdString(planet->name))
                 .arg(estimated ? "~" : "")
                 .arg(knownHabitability.value_or(0));
    if (estimated) lines << "Basic scan estimate — enter orbit to confirm";
    const auto* empire = find_player(received, pendingOrders_.player);
    const bool radarKnown = empire && std::any_of(empire->surveyKnowledge.begin(), empire->surveyKnowledge.end(),
        [&](const auto& k) { return k.star == star->id && k.observedOwner == pendingOrders_.player
            && k.planetSnapshot && k.planetSnapshot->habitat; });
    lines << (radarKnown ? QString("Planetary radar: <b>%1</b> (%2 ly)")
        .arg(planet->radar == PlanetaryRadarLevel::Full ? "Full" : planet->radar == PlanetaryRadarLevel::Local ? "Local" : "None")
        .arg(planetary_radar_range(planet->radar), 0, 'f', 0) : QString("Planetary radar: <b>unknown</b>"));
    if (const auto artifactHint = known_precursor_artifact_hint(received, pendingOrders_.player, planet->id)) {
        lines << (*artifactHint
                ? "<span style='color:#d8bd72'><b>Deep survey:</b> possible artificial structures</span>"
                : "Deep survey complete — no unexamined unusual sites");
    }
    if (const auto variability = known_stellar_variability(received, pendingOrders_.player, star->id);
        variability && variability->variable) {
        if (variability->characterized) {
            lines << QString("<b>Variable star</b> • period %1 years • luminosity ±%2% • now %3%")
                         .arg(variability->periodTurns)
                         .arg(variability->amplitudePercent)
                         .arg(qRound(stellar_luminosity(*star, received.turn) * 100.0));
        } else {
            lines << "<b>Variable star detected</b> • remain in orbit to characterize its cycle";
        }
    }

    if (planet->owner == pendingOrders_.player) {
        const auto& planned = fleetPlanningState();
        const auto* afterCargo = find_planet(planned, planet->id);
        const auto workforce = colony_workforce(planned, afterCargo ? *afterCargo : *planet);
        lines << QString("<span style='color:#85d5a5'><b>Your colony</b></span>");
        lines << QString("Active / built — Factories %1 / %2 • Mines %3 / %4 • Output %5 / turn")
                     .arg(workforce.operatingFactories).arg(planet->industry)
                     .arg(workforce.operatingMines).arg(planet->mines)
                     .arg(net_colony_output(planned, afterCargo ? *afterCargo : *planet,
                         projected_mineral_mining(received, *planet)));
        lines << QString("Defenses %1 / %2 • bombardment protection: population %3%, installations %4%")
            .arg(planet->defenses).arg(kMaximumColonyDefenses)
            .arg(colony_defense_coverage(*planet)*100,0,'f',1).arg(colony_defense_coverage(*planet)*50,0,'f',1);
        const auto* station = known_orbital_station(received, pendingOrders_.player, planet->id);
        const bool hasShipyard = station && orbital_station_has_module(*station, OrbitalStationModule::Shipyard);
        if (station) {
            QStringList services;
            if (hasShipyard) {
                services << "shipyard";
            }
            if (orbital_station_has_module(*station, OrbitalStationModule::RefuelingDepot)) {
                services << "refueling depot";
            }
            lines << QString("Orbital station: <b>%1</b> • %2")
                         .arg(QString::fromStdString(station->name))
                         .arg(services.isEmpty() ? "no services" : services.join(" • "));
            lines << QString("%1 • armor %2 • shields %3 • damage %4%")
                .arg(station_hull_spec(station->hull).name).arg(station_armor(*station),0,'f',0)
                .arg(station_shields(*station),0,'f',0).arg(station->damagePercent,0,'f',1);
        } else {
            lines << "Orbital station: <span style='color:#e4b77d'><b>none</b></span> • ships cannot be built or refueled";
        }
        lines << QString("Production: <b>%1</b>").arg(productionLine(received, *planet, hasShipyard));
        if (empire && empire->race.primaryTrait == PrimaryRaceTrait::HabitatCivilization) {
            const auto remote = remoteMiningAtPlanet(received, pendingOrders_.player, *planet);
            lines << QString("Remote mining estimate — I %1 / B %2 / G %3 per turn (last reported tasks)")
                .arg(remote.ironium, 0, 'f', 2).arg(remote.boranium, 0, 'f', 2).arg(remote.germanium, 0, 'f', 2);
        }
    } else if (knownOwner == pendingOrders_.player) {
        lines << "<span style='color:#85d5a5'><b>Your colony at last report</b></span>";
        lines << "Current colony details unavailable until the system is scanned again.";
    } else if (knownOwner && *knownOwner == 0) {
        lines << (estimated ? "<b>Ownership unknown</b>"
            : "<span style='color:#c6b57c'><b>Uncolonized</b></span>");
        lines << QString("%1 population capacity: %2")
                     .arg(estimated ? "Estimated" : "Potential")
                     .arg(static_cast<qulonglong>(std::clamp(knownHabitability.value_or(0), 5, 100))
                         * kPopulationPerHabitability);
        if (planet_geology_known(received, pendingOrders_.player, planet->id)) {
            const auto remoteYield = remoteMiningAtPlanet(received, pendingOrders_.player, *planet);
            if (mineral_cargo_mass(remoteYield) > 0.000001) {
                lines << QString("Remote extraction / turn — I %1 • B %2 • G %3")
                             .arg(remoteYield.ironium, 0, 'f', 2)
                             .arg(remoteYield.boranium, 0, 'f', 2)
                             .arg(remoteYield.germanium, 0, 'f', 2);
            }
        } else {
            lines << "Mineral geology unknown — remain in orbit for a geological survey";
        }
    } else if (knownOwner) {
        lines << "<b>Foreign world</b>";
    } else {
        lines << "<b>Ownership unknown</b>";
    }

    return lines.join("<br>");
}

const FleetFittingObservation* MainWindow::selectedFleetFitting() const
{
    if (!selection_.fleet || selectedFleet()) return nullptr;
    const auto& received = receivedPlayerState();
    const auto* player = find_player(received, pendingOrders_.player);
    if (!player) return nullptr;
    const auto contact = std::find_if(player->enemyContacts.begin(), player->enemyContacts.end(),
        [id = *selection_.fleet](const ReconContact& entry) {
            return entry.fleet == id && !entry.lost && entry.quality != ContactQuality::Probable;
        });
    if (contact == player->enemyContacts.end()) return nullptr;
    const auto fitting = std::find_if(player->fleetFittings.begin(), player->fleetFittings.end(),
        [&](const auto& entry) { return entry.fleet == contact->fleet && entry.owner == contact->owner; });
    return fitting == player->fleetFittings.end() ? nullptr : &*fitting;
}

QString MainWindow::selectedFleetContactSummary() const
{
    if (!selection_.fleet || selectedFleet()) return {};
    const auto& received = receivedPlayerState();
    const auto* player = find_player(received, pendingOrders_.player);
    if (!player) return {};
    const auto found = std::find_if(player->enemyContacts.begin(), player->enemyContacts.end(),
        [id = *selection_.fleet](const ReconContact& contact) {
            return contact.fleet == id && !contact.lost && contact.quality != ContactQuality::Probable;
        });
    if (found == player->enemyContacts.end()) return {};

    const auto& contact = *found;
    const auto age = received.turn > contact.lastSeenTurn ? received.turn - contact.lastSeenTurn : 0;
    auto position = QString("Reported position %1, %2")
        .arg(contact.position.x, 0, 'f', 1).arg(contact.position.y, 0, 'f', 1);
    if (contact.uncertainty > 0) position += QString(" ±%1 ly").arg(contact.uncertainty);
    QStringList lines{
        QString("%1 contact %2 • Empire %3").arg(contact_quality_name(contact.quality))
            .arg(contact.fleet).arg(contact.owner),
        QString("Last seen in year %1 • age %2").arg(qulonglong(contact.lastSeenTurn)).arg(qulonglong(age)),
        position,
        QString("Estimated mass %1–%2 kt").arg(contact.massMinimum, 0, 'f', 0).arg(contact.massMaximum, 0, 'f', 0)
    };
    if (contact.quality == ContactQuality::Identified) {
        QStringList hulls;
        for (const auto hull : contact.hulls) hulls << QString::fromStdString(hull_spec(hull).name);
        lines << QString("Ships: %1").arg(contact.shipCount)
              << QString("Hull classes: %1").arg(hulls.join(", "));
    }
    return lines.join('\n');
}

QString MainWindow::selectedFleetPanelSummary() const
{
    const auto* authoritativeFleet = selectedFleet();
    if (!authoritativeFleet) return "<span style='color:#8090a2'>No fleet selected.</span>";
    const auto visibleFleet = selectedFleetPlanningView().value_or(
        fleet_player_view(state_, *authoritativeFleet));
    const auto* fleet = &visibleFleet;

    QStringList lines;
    lines << QString("<b>%1</b>").arg(QString::fromStdString(fleet->name));
    QStringList composition;
    for (const auto& stack : fleet_ship_stacks(*fleet)) {
        const auto* stackDesign = find_ship_design(state_, stack.design);
        composition << QString("%1× %2")
                           .arg(stack.count)
                           .arg(stackDesign
                               ? QString::fromStdString(stackDesign->name)
                               : QString("Design %1").arg(stack.design));
    }
    lines << QString("Ships: <b>%1</b> • %2 design%3 • safe W%4 • %5 kt")
                 .arg(fleet_ship_count(*fleet))
                 .arg(static_cast<qulonglong>(composition.size()))
                 .arg(composition.size() == 1 ? "" : "s")
                 .arg(fleet_max_warp(state_, *fleet))
                 .arg(fleet_gross_mass(state_, *fleet), 0, 'f', 1);
    if (composition.size() > 1) lines << composition.join(" • ");
    else if (!composition.isEmpty()) lines.last() += QString(" • %1").arg(composition.front());

    if (fleet->destination) {
        const auto* target = findStarAtPosition(state_, *fleet->destination);
        QString route = QString("Route: <b>%1</b> • W%2 • ETA %3")
                            .arg(target ? QString::fromStdString(target->name) : "course target")
                            .arg(fleet->warp)
                            .arg(fleet_eta(state_, *fleet));
        if (fleet->arrivalAction) route += QString(" • arrival: %1").arg(arrivalName(*fleet->arrivalAction));
        if (!fleet->waypointQueue.empty()) {
            route += QString(" • +%1 waypoint%2")
                         .arg(static_cast<qulonglong>(fleet->waypointQueue.size()))
                         .arg(fleet->waypointQueue.size() == 1 ? "" : "s");
        }
        lines << route;
    } else {
        lines << "Route: stationary";
    }

    if (fleet->task == FleetTask::RemoteMining) {
        const auto& received = receivedPlayerState();
        const auto* star = findStarAtPosition(received, fleet->position);
        const auto* planet = star ? find_planet_at_star(received, star->id) : nullptr;
        if (planet) {
            MineralCargo yield;
            for (const auto& stack : fleet_ship_stacks(*fleet)) {
                const auto* stackDesign = find_ship_design(received, stack.design);
                if (!stackDesign || !ship_design_can_remote_mine(*stackDesign)) continue;
                const auto perShip = projected_remote_mining(received, *planet, *stackDesign);
                yield.ironium += perShip.ironium * stack.count;
                yield.boranium += perShip.boranium * stack.count;
                yield.germanium += perShip.germanium * stack.count;
            }
            lines << QString("<span style='color:#d7bf78'><b>Remote Mining assigned</b></span> — I %1 / B %2 / G %3 per turn")
                         .arg(yield.ironium, 0, 'f', 2)
                         .arg(yield.boranium, 0, 'f', 2)
                         .arg(yield.germanium, 0, 'f', 2);
        } else {
            lines << "<span style='color:#d7bf78'><b>Remote Mining assigned</b></span>";
        }
    } else if (const auto* sent = unconfirmed_fleet_program(receivedPlayerState(), *fleet); sent && sent->task == FleetTask::RemoteMining) {
        lines << "<span style='color:#d7bf78'><b>Remote Mining order sent</b></span>";
    }

    const auto sensor = fleet_sensor_range(state_, *fleet);
    const auto penetrating = fleet_penetrating_sensor_range(state_, *fleet);
    lines << QString("Sensors: %1")
                 .arg(sensor <= 0.0
                         ? "none"
                         : penetrating > 0.0
                             ? QString("%1 ly detection • %2 ly penetrating")
                                   .arg(sensor, 0, 'f', 0).arg(penetrating, 0, 'f', 0)
                             : QString("%1 ly detection").arg(sensor, 0, 'f', 0));

    if (fleet->colonists && fleet_radiation_hazard(state_, *fleet) > 0.0) {
        if (fleet_radiation_safe(state_, *fleet)) {
            lines << "<span style='color:#83c99a'>Radiating drive: safe for this race</span>";
        } else {
            lines << QString("<span style='color:#df9b78'><b>Radiating drive:</b> projected loss %1 colonists per travel turn</span>")
                         .arg(static_cast<qulonglong>(projected_fleet_radiation_losses(state_, *fleet)));
        }
    }

    return lines.join("<br>");
}

void MainWindow::refreshFleetCompositionTable()
{
    if (!fleetCompositionTree_) return;
    fleetCompositionTree_->clear();
    const auto planningView = selectedFleetPlanningView();
    if (!planningView) {
        fleetCompositionTree_->setToolTip("Select a fleet to inspect every ship in it.");
        return;
    }

    const auto& fleet = *planningView;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        const auto* design = find_ship_design(state_, stack.design);
        auto* row = new QTreeWidgetItem(fleetCompositionTree_);
        row->setText(0, design
            ? QString::fromStdString(design->name)
            : QString("Design %1").arg(stack.design));
        row->setText(1, QString::number(stack.count));
        row->setTextAlignment(1, Qt::AlignCenter);
        row->setText(2, design
            ? QString::fromStdString(hull_spec(design->hull).name)
            : QString("Unknown"));
    }
    fleetCompositionTree_->setToolTip(
        QString("%1 ship%2 in FleetId %3. This table includes current-year merge and split orders.")
            .arg(fleet_ship_count(fleet))
            .arg(fleet_ship_count(fleet) == 1 ? "" : "s")
            .arg(fleet.id));
}

} // namespace suns
