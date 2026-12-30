#include "main_window.hpp"
#include "suns/propulsion.hpp"
#include "mineral_stock_panel.hpp"
#include "visitor_offer_text.hpp"
#include "suns/planetary_engineering.hpp"
#include "suns/megaprojects.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/unknown_objects.hpp"
#include "suns/interstellar_medium.hpp"
#include "suns/communications.hpp"
#include "suns/deep_space.hpp"

#include <QAction>
#include <QColor>
#include <QDockWidget>
#include <QFont>
#include <QGraphicsView>
#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTextBrowser>
#include <QVariant>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace suns {

namespace {

constexpr int kEventIdRole = Qt::UserRole + 1;
constexpr int kStarIdRole = Qt::UserRole + 2;
constexpr int kUnreadRole = Qt::UserRole + 3;
constexpr int kFleetIdRole = Qt::UserRole + 4;
constexpr int kPositionXRole = Qt::UserRole + 5;
constexpr int kPositionYRole = Qt::UserRole + 6;
constexpr int kMessageClassRole = Qt::UserRole + 7;
constexpr int kEventIndexRole = Qt::UserRole + 8;

enum class MessageTypeFilter {
    All,
    Exploration,
    Archaeology,
    FleetMovement,
    ShipConstruction,
    Infrastructure,
    Colonization,
    Freight,
    EnemyContacts,
    Combat,
    ObservedHostileActivity,
    Research,
    ProductionDelays,
    Warnings,
};

QString production_item_name(const GameState& state, const GameEvent& event)
{
    if (event.productionKind == ProductionKind::ShipRefit) return "Ship refit";
    if (event.productionKind == ProductionKind::Terraforming) return "Terraforming";
    if (event.productionKind == ProductionKind::AdvancedFactory) return "Advanced factory";
    if (event.productionKind == ProductionKind::AdvancedMine) return "Advanced mine";
    if (event.productionKind == ProductionKind::UpgradeFactory) return "Factory upgrade";
    if (event.productionKind == ProductionKind::UpgradeMine) return "Mine upgrade";
    if (event.productionKind == ProductionKind::Factory) return "Basic factory";
    if (event.productionKind == ProductionKind::Mine) return "Mine";
    if (event.productionKind == ProductionKind::ReconstructFactory) return "Factory reconstruction";
    if (event.productionKind == ProductionKind::ReconstructMine) return "Mine reconstruction";
    if (event.productionKind == ProductionKind::CleanupContamination) return "Contamination cleanup";
    if (event.productionKind == ProductionKind::OrbitalStation) return "Orbital station";
    if (event.productionKind == ProductionKind::ColonyDefense) return "Colony defense";
    if (const auto* design = find_ship_design(state, event.shipDesign)) {
        return QString::fromStdString(design->name);
    }
    return "Ship";
}

QString event_planet_name(const GameState& state, const GameEvent& event)
{
    const auto planet = event.planet != 0
        ? std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& candidate) {
              return candidate.id == event.planet;
          })
        : state.planets.end();
    if (planet != state.planets.end()) return QString::fromStdString(planet->name);
    if (const auto* atStar = event.star ? find_planet_at_star(state, event.star) : nullptr) {
        return QString::fromStdString(atStar->name);
    }
    return event.planet != 0 ? QString("Planet %1").arg(event.planet) : QString{};
}

QString mobile_stargate_destination(const GameState& state, const GameEvent& event)
{
    const auto coordinates = QString("(%1, %2) ly").arg(event.position.x, 0, 'f', 1).arg(event.position.y, 0, 'f', 1);
    const auto colony = event_planet_name(state, event);
    return colony.isEmpty() ? coordinates : QString("%1 %2").arg(colony, coordinates);
}

QString event_subject(const GameState& state, const GameEvent& event)
{
    const auto* star = event.star ? find_star(state, event.star) : nullptr;
    const auto starName = star ? QString::fromStdString(star->name) : QString("deep space");
    const auto fleet = event.fleet
        ? std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
              return candidate.id == event.fleet;
          })
        : state.fleets.end();
    const auto fleetName = fleet != state.fleets.end()
        ? QString::fromStdString(fleet->name)
        : QString("Fleet %1").arg(event.fleet);
    const auto planetName = event_planet_name(state, event);

    QString subject;
    switch (event.kind) {
    case GameEventKind::VisitorSighted: subject=QString("Intergalactic visitor V%1 sighted; check Visitors for the dated offer/track").arg(event.quantity); break;
    case GameEventKind::VisitorCourseChanged: subject=QString("Visitor V%1 changed course — new track received").arg(event.quantity); break;
    case GameEventKind::VisitorExchangeCompleted: subject=QString("Visitor V%1: %2 exchanged; %3 received").arg(event.quantity)
        .arg(visitor_request_text(event.visitorProfile)).arg(visitor_gift_text(event.visitorProfile)); break;
    case GameEventKind::VisitorExchangeFailed: subject=QString("Visitor V%1: encounter ended without exchange (%2 required)").arg(event.quantity).arg(visitor_request_text(event.visitorProfile)); break;
    case GameEventKind::VisitorDeparted: subject=QString("Visitor V%1 departure observed").arg(event.quantity); break;
    case GameEventKind::InterstellarMediumObserved: subject=QString("Cloud C%1: %2").arg(event.mediumObservation?event.mediumObservation->id:0)
        .arg(event.mediumObservation && event.mediumObservation->level==MediumKnowledgeLevel::Characterized?"Characterized":"Detected"); break;
    case GameEventKind::UnknownObjectObserved: subject=QString("Object X%1: %2").arg(event.objectObservation?event.objectObservation->id:0)
        .arg(event.objectObservation?object_knowledge_name(event.objectObservation->level):"Unknown"); break;
    case GameEventKind::RemoteGeologyObserved: subject = QString("%1 — remote geology").arg(planetName); break;
    case GameEventKind::PlanetaryAftermath: subject=QString("Aftermath report: %1").arg(planetName); break;
    case GameEventKind::Bombardment: subject = QString("Bombardment of %1: %2 colonists, %3 installations lost").arg(planetName).arg(qulonglong(event.deliveredColonists)).arg(event.quantity); break;
    case GameEventKind::MineStrike: subject = QString("%1 hit a minefield — damage %2%, movement stopped").arg(fleetName).arg(qulonglong(event.deliveredColonists)); break;
    case GameEventKind::SampleRecovered: subject = QString("Specimen X%1 recovered aboard %2 (5 kt)").arg(event.quantity).arg(fleetName); break;
    case GameEventKind::SampleDepleted: subject = QString("Object X%1: no physical specimen remains").arg(event.quantity); break;
    case GameEventKind::SampleHoldFull: subject = QString("%1: specimen X%2 needs 5 kt of free hold").arg(fleetName).arg(event.quantity); break;
    case GameEventKind::XenocrystalDiscovered: subject = QString("%1: finite xenocrystal deposit discovered — %2 units remaining").arg(planetName).arg(event.quantity); break;
    case GameEventKind::XenocrystalAcquired:
        subject = QString("%1 xenocrystals physically transferred").arg(event.quantity);
        if (!planetName.isEmpty()) subject.prepend(planetName + ": ");
        break;
    case GameEventKind::XenocrystalDepleted: subject = QString("%1: xenocrystal deposit exhausted; surface cache %2 units").arg(planetName).arg(event.quantity); break;
    case GameEventKind::ResonanceProjectStatus:
        subject = event.quantity > 600
            ? QString("%1: resonance construction stopped — deliver %2 more xenocrystals").arg(planetName).arg(event.quantity - 600)
            : QString("%1: resonance laboratory status changed (%2/600 work); check Rare materials").arg(planetName).arg(event.quantity); break;
    case GameEventKind::SampleDelivered: subject = QString("Specimen X%1 delivered to %2").arg(event.quantity).arg(planetName); break;
    case GameEventKind::SampleRetained: subject = QString("Specimen X%1 retained as a working research artifact").arg(event.quantity); break;
    case GameEventKind::ScientificData: subject = QString("Field science: +%1 %2 research points").arg(event.quantity).arg(QString::fromStdString(research_field_name(event.researchField))); break;
    case GameEventKind::EmissionDetected:
        subject = event.emission && event.emission->activity != SignalActivity::Unclassified
            ? QString("Emission pattern — %1").arg(signal_activity_name(event.emission->activity))
            : QString("Unidentified emission — uncertainty %1 ly").arg(event.quantity);
        break;
    case GameEventKind::AnomalyDetected: subject = QString("Spatial anomaly %1 detected").arg(event.wormholeEndpoint); break;
    case GameEventKind::WormholeClassified: subject = QString("WH %1 classified").arg(event.wormholeEndpoint); break;
    case GameEventKind::WormholeEntered: subject = QString("%1 entered WH %2").arg(fleetName).arg(event.wormholeEndpoint); break;
    case GameEventKind::WormholeEmerged: subject = QString("%1 emerged at WH %2").arg(fleetName).arg(event.wormholeEndpoint); break;
    case GameEventKind::WormholeEntryMissed: subject = QString("%1: WH entry not found at rendezvous").arg(fleetName); break;
    case GameEventKind::WormholeOverdue: subject = QString("%1: OVERDUE / NO CONTACT").arg(fleetName); break;
    case GameEventKind::WormholePresumedLost: subject = QString("%1: PRESUMED LOST after WH transit").arg(fleetName); break;
    case GameEventKind::WormholeCollapsed: subject = QString("WH %1: collapse observed").arg(event.wormholeEndpoint); break;
    case GameEventKind::SpaceBattle: {
        std::uint64_t lost = 0, stationsLost = 0;
        if (event.battle) for (const auto& unit : event.battle->units)
            if (unit.owner == event.recipient) {
                if (unit.station) stationsLost += unit.initialShips - unit.survivingShips;
                else lost += unit.initialShips - unit.survivingShips;
            }
        subject = QString("Space battle at %1 — %2 own ships lost").arg(starName).arg(qulonglong(lost));
        if (stationsLost) subject += QString(" / %1 station lost").arg(qulonglong(stationsLost));
        break;
    }
    case GameEventKind::SystemSurveyed: subject = QString("Survey report: %1").arg(starName); break;
    case GameEventKind::FleetArrived: subject = QString("%1 arrived at %2").arg(fleetName, starName); break;
    case GameEventKind::EngineeringProgress: {
        QString stage=event.quantity==0?"started":event.quantity==100?"completed":QString("%1% milestone").arg(event.quantity);
        if(event.productionKind==ProductionKind::RadicalTransformation) {
            if(event.quantity==100)stage="preparation ready";
            if(event.quantity==kTransformationProgressBase)stage="irreversible transition committed";
            if(event.quantity>kTransformationProgressBase)stage=event.quantity==kTransformationProgressBase+100?"permanent transformation complete":QString("transition %1%").arg(event.quantity-kTransformationProgressBase);
        }
        if(event.productionKind==ProductionKind::WormholeExperiment && event.quantity==kExperimentOpenedProgress)stage="unknown-exit wormhole opened";
        subject=QString("%1: engineering project %2").arg(event_planet_name(state,event),stage);break;
    }
    case GameEventKind::EngineeringPaused: subject=QString("%1: engineering project interrupted").arg(event_planet_name(state,event)); break;
    case GameEventKind::EngineeringResumed: subject=QString("%1: engineering project resumed").arg(event_planet_name(state,event)); break;
    case GameEventKind::EngineeringCaptured: subject=QString("%1: engineering project captured").arg(event_planet_name(state,event)); break;
    case GameEventKind::EngineeringDismantled: subject=QString("%1: engineering project dismantled").arg(event_planet_name(state,event)); break;
    case GameEventKind::OutpostDeployed: subject = QString("%1: outpost deployed").arg(fleetName); break;
    case GameEventKind::OutpostDeploymentFailed: subject = QString("%1: deployment rejected").arg(fleetName); break;
    case GameEventKind::OrbitalBaseStatus: subject = event.quantity>=4
        ? QString("%1: %2").arg(fleetName,event.quantity==5?"base dismantled; colony station queued":"base dismantled; orbit freed")
        : QString("%1: orbital life support / refit; %2 residents lost").arg(fleetName).arg(qulonglong(event.deliveredColonists)); break;
    case GameEventKind::OutpostFuelExhausted: subject = QString("%1: outpost fuel exhausted").arg(fleetName); break;
    case GameEventKind::StargateTransit:
        subject = QString("%1 transited to %2").arg(fleetName, planetName.isEmpty()
            ? QString("(%1, %2) ly").arg(event.position.x, 0, 'f', 1).arg(event.position.y, 0, 'f', 1) : planetName);
        if (event.quantity < 0) subject += QString(" • %1% hull damage").arg(event.quantity / -10.0, 0, 'f', 1);
        break;
    case GameEventKind::StargateTransitFailed:
        subject = QString(event.quantity < 0 ? "%1: lost in a stargate overload" : "%1: stargate transit rejected").arg(fleetName);
        break;
    case GameEventKind::MobileStargateTransit:
        subject = QString("%1 jumped to %2").arg(fleetName, mobile_stargate_destination(state, event)); break;
    case GameEventKind::MobileStargateTransitFailed:
        subject = QString("%1 • Expedition Stargate transit failed").arg(fleetName); break;
    case GameEventKind::RouteCompleted: subject = QString("%1 completed its route").arg(fleetName); break;
    case GameEventKind::FleetStalledForFuel: subject = QString("%1 stalled: insufficient fuel").arg(fleetName); break;
    case GameEventKind::ProductionCompleted:
        subject = QString("%1 completed on %2").arg(production_item_name(state, event), planetName);
        if (event.terraformingHabitability)
            subject += QString(" — Habitability %1%").arg(*event.terraformingHabitability);
        break;
    case GameEventKind::FleetFittingScanned:
        subject = QString("Fitting scan received for contact %1").arg(event.fleet);
        break;
    case GameEventKind::ColonyFounded: subject = QString("New colony on %1").arg(planetName); break;
    case GameEventKind::ProductionWaitingForMinerals:
        subject = QString("%1 waits for minerals on %2").arg(production_item_name(state, event), planetName);
        break;
    case GameEventKind::ResearchLevelCompleted:
        subject = QString("Research: %1 %2")
                      .arg(QString::fromStdString(research_field_name(event.researchField)))
                      .arg(static_cast<int>(event.technologyLevel));
        break;
    case GameEventKind::FleetTargetLost: subject = QString("%1 lost its fleet target").arg(fleetName); break;
    case GameEventKind::FleetsMerged: subject = QString("Fleets merged into %1").arg(fleetName); break;
    case GameEventKind::FleetScrapStatus: subject = QString("Scrap Fleet — %1%2").arg(fleetName,
        event.quantity <= 2 ? "" : " (waiting)"); break;
    case GameEventKind::DecoyBroadcastStatus: subject = QString("Broadcast Decoy — %1%2").arg(fleetName,
        event.quantity <= 2 ? "" : " (waiting)"); break;
    case GameEventKind::RadioSilenceEnded: subject = QString("%1 ended radio silence").arg(fleetName); break;
    case GameEventKind::ProductionWaitingForShipyard:
        subject = QString("%1 waits for a shipyard on %2").arg(production_item_name(state, event), planetName);
        break;
    case GameEventKind::PrecursorArtifactsDiscovered:
        subject = QString("Precursor artifacts found on %1").arg(planetName);
        break;
    case GameEventKind::GroundInvasionWon:
        subject = QString("Ground invasion captured %1").arg(planetName);
        break;
    case GameEventKind::LandingBlocked:
        subject = QString("%1: landing blocked at %2").arg(fleetName, planetName);
        break;
    case GameEventKind::GroundInvasionLost:
        subject = QString("Ground invasion repelled on %1").arg(planetName);
        break;
    case GameEventKind::GroundDefenseWon:
        subject = QString("Ground defense held on %1").arg(planetName);
        break;
    case GameEventKind::ColonyLost:
        subject = QString("Colony lost on %1").arg(planetName);
        break;
    case GameEventKind::FreightDelivered:
        subject = QString("Cargo delivered to %1").arg(planetName);
        break;
    case GameEventKind::RemoteMiningOutput:
        subject = QString("Remote mining at %1: I %2 / B %3 / G %4 kt")
            .arg(planetName).arg(event.deliveredMinerals.ironium, 0, 'f', 2)
            .arg(event.deliveredMinerals.boranium, 0, 'f', 2).arg(event.deliveredMinerals.germanium, 0, 'f', 2);
        break;
    case GameEventKind::NativeOrbitalRadiationLoss:
        subject = QString("%1: orbital radiation, %2 residents lost")
            .arg(planetName).arg(qulonglong(event.deliveredColonists));
        break;
    case GameEventKind::NativeOrbitalSupportRestored:
        subject = QString("%1: orbital life support operational").arg(planetName);
        break;
    case GameEventKind::NativeOrbitalReserveUsed:
        subject = QString("%1: emergency life-support reserve in use").arg(planetName);
        break;
    case GameEventKind::NativeOrbitalSupportFailure:
        subject = QString("%1: life-support shortage, %2 residents lost").arg(planetName).arg(qulonglong(event.deliveredColonists));
        break;
    case GameEventKind::EnemyFleetDetected:
        subject = event.contact?QString("%1 contact %2 detected").arg(contact_quality_name(event.contact->quality)).arg(event.fleet)
            : QString("Enemy fleet %1 detected").arg(event.fleet);
        break;
    case GameEventKind::EnemyFleetReclassified:
        subject=QString("Contact %1 reclassified: %2").arg(event.fleet).arg(event.contact?contact_quality_name(event.contact->quality):"unknown"); break;
    case GameEventKind::SensorInterferenceChanged:
        subject = event.sensorStatus && event.sensorStatus->fastLinkJammed
            ? QString("Fast radio jammed • detection range reduced by %1%").arg(event.quantity)
            : event.quantity ? QString("Sensor interference: %1% reduction").arg(event.quantity) : "Sensor interference cleared";
        break;
    case GameEventKind::EnemyFleetLost:
        subject = QString("Contact lost: %1").arg(event.fleet);
        break;
    case GameEventKind::FleetMobilityRestored:
        subject = QString("%1 can fly again after repairs").arg(fleetName);
        break;
    }
    return QString("T%1  %2").arg(static_cast<qulonglong>(event.turn)).arg(subject);
}

QString message_class(const GameEvent& event)
{
    auto key = QString::number(static_cast<int>(event.kind));
    if (event.mediumObservation) key+=QString(":cloud-%1").arg(event.mediumObservation->id);
    if (event.kind == GameEventKind::SystemSurveyed) {
        key += QString(":survey-%1").arg(static_cast<int>(event.surveyLevel));
    } else if (event.kind == GameEventKind::ProductionCompleted
        || event.kind == GameEventKind::ProductionWaitingForMinerals
        || event.kind == GameEventKind::ProductionWaitingForShipyard) {
        const bool ship = event.productionKind == ProductionKind::ColonyShip;
        key += ship ? ":ship" : QString(":infrastructure-%1").arg(static_cast<int>(event.productionKind));
    }
    return key;
}

bool matches_type(const GameEvent& event, MessageTypeFilter filter)
{
    switch (filter) {
    case MessageTypeFilter::All: return true;
    case MessageTypeFilter::Exploration:
        if(is_visitor_event(event.kind)) return true;
        if(event.kind==GameEventKind::UnknownObjectObserved || event.objectObservation || event.mediumObservation) return true;
        return event.kind == GameEventKind::SystemSurveyed
            || event.kind == GameEventKind::RemoteGeologyObserved
            || event.kind == GameEventKind::PrecursorArtifactsDiscovered
            || event.kind == GameEventKind::AnomalyDetected
            || event.kind == GameEventKind::WormholeClassified
            || event.kind == GameEventKind::WormholeCollapsed;
    case MessageTypeFilter::Archaeology:
        return event.kind == GameEventKind::PrecursorArtifactsDiscovered;
    case MessageTypeFilter::FleetMovement:
        return event.kind == GameEventKind::FleetArrived
            || event.kind == GameEventKind::OutpostDeployed
            || event.kind == GameEventKind::OutpostDeploymentFailed
            || event.kind == GameEventKind::OutpostFuelExhausted
            || event.kind == GameEventKind::StargateTransit
            || event.kind == GameEventKind::StargateTransitFailed
            || event.kind == GameEventKind::MobileStargateTransit
            || event.kind == GameEventKind::MobileStargateTransitFailed
            || event.kind == GameEventKind::RouteCompleted
            || event.kind == GameEventKind::FleetTargetLost
            || event.kind == GameEventKind::FleetsMerged
            || event.kind == GameEventKind::RadioSilenceEnded
            || event.kind == GameEventKind::FleetFittingScanned
            || event.kind == GameEventKind::FleetMobilityRestored
            || event.kind == GameEventKind::WormholeEntered
            || event.kind == GameEventKind::WormholeEmerged
            || event.kind == GameEventKind::WormholeEntryMissed
            || event.kind == GameEventKind::WormholeOverdue
            || event.kind == GameEventKind::WormholePresumedLost;
    case MessageTypeFilter::ShipConstruction:
        return event.kind == GameEventKind::ProductionCompleted
            && event.productionKind == ProductionKind::ColonyShip;
    case MessageTypeFilter::Infrastructure:
        return (event.kind>=GameEventKind::EngineeringProgress && event.kind<=GameEventKind::EngineeringDismantled) || event.kind == GameEventKind::OutpostDeployed || event.kind == GameEventKind::OutpostDeploymentFailed
            || event.kind == GameEventKind::OutpostFuelExhausted || (event.kind == GameEventKind::ProductionCompleted
            && event.productionKind != ProductionKind::ColonyShip);
    case MessageTypeFilter::Colonization: return event.kind == GameEventKind::ColonyFounded;
    case MessageTypeFilter::Freight: return event.kind == GameEventKind::FreightDelivered;
    case MessageTypeFilter::EnemyContacts:
        return event.kind == GameEventKind::EnemyFleetDetected
            || event.kind == GameEventKind::EnemyFleetLost || event.kind == GameEventKind::EmissionDetected
            || event.kind == GameEventKind::EnemyFleetReclassified || event.kind == GameEventKind::SensorInterferenceChanged;
    case MessageTypeFilter::Combat:
        return event.kind == GameEventKind::PlanetaryAftermath || event.kind == GameEventKind::Bombardment || event.kind == GameEventKind::MineStrike
            || event.kind == GameEventKind::SpaceBattle || event.kind == GameEventKind::GroundInvasionWon
            || event.kind == GameEventKind::GroundInvasionLost
            || event.kind == GameEventKind::LandingBlocked
            || event.kind == GameEventKind::GroundDefenseWon
            || event.kind == GameEventKind::ColonyLost;
    case MessageTypeFilter::ObservedHostileActivity:
        // Only delivered recipient-specific reports are displayed. A computer
        // opponent's hidden goals and undiscovered combat remain invisible.
        return matches_type(event, MessageTypeFilter::EnemyContacts)
            || matches_type(event, MessageTypeFilter::Combat);
    case MessageTypeFilter::Research:
        return event.kind == GameEventKind::ScientificData || event.kind == GameEventKind::SampleRecovered
            || event.kind == GameEventKind::SampleRetained || event.kind == GameEventKind::SampleDelivered || event.kind == GameEventKind::SampleDepleted
            || event.kind == GameEventKind::SampleHoldFull || event.kind == GameEventKind::ResearchLevelCompleted
            || event.kind == GameEventKind::XenocrystalDiscovered || event.kind == GameEventKind::XenocrystalAcquired
            || event.kind == GameEventKind::XenocrystalDepleted || event.kind == GameEventKind::ResonanceProjectStatus
            || event.kind == GameEventKind::PrecursorArtifactsDiscovered;
    case MessageTypeFilter::ProductionDelays:
        return event.kind == GameEventKind::ProductionWaitingForMinerals
            || event.kind == GameEventKind::ResonanceProjectStatus
            || event.kind == GameEventKind::ProductionWaitingForShipyard;
    case MessageTypeFilter::Warnings: return event.severity != GameEventSeverity::Information;
    }
    return true;
}

const GameEvent* find_event(const std::vector<GameEvent>& events, const QListWidgetItem* item)
{
    if (!item) return nullptr;
    // Store an offset, never a pointer into the shared, appendable history.
    // A peer may already have cleared the history before this view refreshes.
    const auto index = item->data(kEventIndexRole).toULongLong();
    if (index >= events.size() || events[index].id != item->data(kEventIdRole).toULongLong()) return nullptr;
    return &events[index];
}

QString space_battle_text(const GameEvent& event)
{
    if (!event.battle) return "Battle report unavailable.";
    const auto& battle = *event.battle;
    std::uint64_t ownBefore = 0, ownAfter = 0, enemyAfter = 0, stationBefore=0, stationAfter=0;
    std::uint64_t ownWithdrawn = 0, enemyWithdrawn = 0;
    for (const auto& unit : battle.units) {
        if (unit.owner == event.recipient) { if(unit.station) { stationBefore+=unit.initialShips; stationAfter+=unit.survivingShips; } else { ownBefore += unit.initialShips; ownAfter += unit.survivingShips; } }
        else enemyAfter += unit.survivingShips;
        if (unit.withdrawalRound)
            (unit.owner == event.recipient ? ownWithdrawn : enemyWithdrawn) += unit.survivingShips;
    }
    QString outcome;
    if (battle.stalemate) outcome = "Unresolved after round limit";
    else if (!ownAfter && !stationAfter) outcome = enemyAfter ? "Defeat" : "Mutual destruction";
    else if (!enemyAfter) outcome = "Victory";
    else if (ownWithdrawn && enemyWithdrawn) outcome = "Both sides withdrew";
    else if (ownWithdrawn) outcome = "Own ships withdrew";
    else if (enemyWithdrawn) outcome = "Opposing ships withdrew";
    else outcome = "Engagement ended";
    QString text = QString("<b>Space battle — %1</b><br>Observation: turn %2. Report received: turn %3.<br>"
        "Position: %4, %5. Rounds: %6. Own ships lost: %7 of %8.<br><br>")
        .arg(outcome).arg(qulonglong(event.observedTurn)).arg(qulonglong(event.turn))
        .arg(battle.position.x, 0, 'f', 1).arg(battle.position.y, 0, 'f', 1).arg(battle.rounds)
        .arg(qulonglong(ownBefore - ownAfter)).arg(qulonglong(ownBefore));
    text += QString("Own stations lost: %1 of %2.<br><br>").arg(qulonglong(stationBefore-stationAfter)).arg(qulonglong(stationBefore));
    QStringList initiators;
    std::set<std::pair<bool, std::uint32_t>> shownInitiators;
    for (const auto& unit : battle.units) if (unit.initiated
        && shownInitiators.emplace(bool(unit.station), unit.station ? unit.station : unit.fleet).second) {
        initiators << QString("%1%2 / %3")
            .arg(unit.owner == event.recipient ? "Own " : "Empire ").arg(unit.owner)
            .arg(QString::fromStdString(unit.fleetName).toHtmlEscaped());
    }
    if (!initiators.empty())
        text += QString("Initiated on contact by %1.<br><br>").arg(initiators.join(", "));
    text += "<table cellspacing='4'><tr><th>Empire / Fleet or station / Design</th><th>Before</th><th>Lost</th><th>After</th><th>Armor left</th><th>Withdrawal</th></tr>";
    for (const auto& unit : battle.units) {
        QString withdrawal;
        if (unit.withdrawalRound) withdrawal = QString("Escaped in round %1").arg(unit.withdrawalRound);
        else if (unit.attemptedWithdrawal)
            withdrawal = unit.survivingShips ? "Still in combat area" : "Destroyed before escaping";
        text += QString("<tr><td>%1%2 / %3 / %4</td><td>%5</td><td>%6</td><td>%7</td><td>%8</td><td>%9</td></tr>")
        .arg(unit.owner == event.recipient ? "Own " : "Empire ").arg(unit.owner)
        .arg(QString::fromStdString(unit.fleetName).toHtmlEscaped(), QString::fromStdString(unit.designName).toHtmlEscaped())
        .arg(unit.initialShips).arg(unit.initialShips - unit.survivingShips).arg(unit.survivingShips)
        .arg(unit.remainingArmor, 0, 'f', 1).arg(withdrawal);
    }
    text += "</table><br><b>Volley log</b><br>";
    text += "<table cellspacing='4'><tr><th>Round</th><th>Shot</th><th>Range</th><th>Hits</th><th>Shield / Armor damage</th><th>Lost</th></tr>";
    const auto shown = std::min(std::size_t(256), battle.shots.size());
    for (std::size_t i = 0; i < shown; ++i) {
        const auto& shot = battle.shots[i];
        if (shot.attacker >= battle.units.size() || shot.target >= battle.units.size()) continue;
        const auto& source = battle.units[shot.attacker];
        const auto& target = battle.units[shot.target];
        text += QString("<tr><td>%1</td><td>%2 (#%3) → %4 (#%5)<br>%6</td><td>%7</td><td>%8 / %9</td><td>%10 / %11</td><td>%12</td></tr>")
            .arg(shot.round).arg(QString::fromStdString(source.designName).toHtmlEscaped()).arg(source.station ? source.station : source.fleet)
            .arg(QString::fromStdString(target.designName).toHtmlEscaped()).arg(target.station ? target.station : target.fleet)
            .arg(QString::fromStdString(component_spec(shot.weapon).name).toHtmlEscaped())
            .arg(shot.range, 0, 'f', 1).arg(qulonglong(shot.hits)).arg(qulonglong(shot.fired))
            .arg(shot.shieldDamage, 0, 'f', 1).arg(shot.armorDamage, 0, 'f', 1).arg(shot.shipsDestroyed);
    }
    text += "</table>";
    if (shown < battle.shots.size() || battle.logTruncated)
        text += "<br>Volley display is limited; the fleet totals above include the entire battle.";
    text += "<br><br>Battle interrupts routes. Escaped ships regroup in open space near the encounter. Armor damage persists and can be repaired. Shields recharge for the next battle.";
    return text;
}

QString aftermath_text(const GameEvent& event)
{
    if(!event.aftermath) return {};
    const auto& a=*event.aftermath;
    return QString("\n%1 at observation year %2; received year %3.\nRuined factories %4–%5; mines %6–%7; contamination %8–%9/100.\nThis dated snapshot does not track later attacks, reconstruction or natural decay.")
        .arg(a.exact ? "Owner aftermath snapshot" : "Orbital aftermath estimate")
        .arg(qulonglong(a.observedTurn)).arg(qulonglong(a.receivedTurn))
        .arg(qulonglong(a.factoriesMinimum)).arg(qulonglong(a.factoriesMaximum))
        .arg(qulonglong(a.minesMinimum)).arg(qulonglong(a.minesMaximum))
        .arg(a.contaminationMinimum).arg(a.contaminationMaximum);
}

QString event_text(const GameState& state, const GameEvent& event)
{
    if (is_visitor_event(event.kind)) {
        QString text=QString("%1\nObserved year %2; received year %3.\nReported position: %4, %5.\n")
            .arg(event_subject(state,event)).arg(qulonglong(event.observedTurn)).arg(qulonglong(event.turn))
            .arg(event.position.x,0,'f',1).arg(event.position.y,0,'f',1);
        if (event.kind==GameEventKind::VisitorExchangeCompleted)
            text+=QString("The physical exchange consumed %1. The %2 is now acquired; normal technology, fitting, production and mineral costs still apply.")
                .arg(visitor_request_text(event.visitorProfile)).arg(visitor_gift_text(event.visitorProfile));
        else if (event.kind==GameEventKind::VisitorExchangeFailed)
            text+=QString("The mission ended without a successful exchange. The announced intercept window, legal Warp, an available offer and %1 at timed physical contact are required. No cargo was charged for this failed encounter.")
                .arg(visitor_request_text(event.visitorProfile));
        else if (event.kind==GameEventKind::VisitorCourseChanged)
            text+="A receiver measured a changed course. Open Intergalactic visitors for the newly received trajectory and announced departure. Earlier predictions may miss the visitor. An already dispatched intercept keeps its own track until the courier observes the visitor or receives a replacement order.";
        else if (event.kind==GameEventKind::VisitorDeparted)
            text+="A receiver observed departure. The visitor has left; this is a delivered observation, distinct from an old trajectory forecast.";
        else text+=QString("Open Intergalactic visitors for the dated offer and trajectory forecast: %1. Bring the requested minerals to a physical rendezvous before the announced departure. Hidden events do not refresh old contacts.")
            .arg(visitor_offer_text(event.visitorProfile));
        return text;
    }
    if (event.mediumObservation) {
        const auto& x=*event.mediumObservation;
        return QString("Cloud C%1 — %2\nObserved year %3; received year %4.\nReported centre %5, %6; radii %7 × %8 ly.\nPeak density %9–%10.\n"
            "Active sensors characterize the profile inside its core. Received profiles adjust route estimates; unsurveyed density remains uncertain. "
            "Conventional engines use more fuel, ram-scoops collect more, and active sensors are attenuated. See View → Interstellar medium.")
            .arg(x.id).arg(x.level==MediumKnowledgeLevel::Characterized?"Characterized":"Detected")
            .arg(qulonglong(x.observedTurn)).arg(qulonglong(x.receivedTurn)).arg(x.center.x,0,'f',1).arg(x.center.y,0,'f',1)
            .arg(x.radiusX,0,'f',1).arg(x.radiusY,0,'f',1).arg(x.densityMinimum,0,'f',2).arg(x.densityMaximum,0,'f',2);
    }
    if(event.objectObservation) {
        const auto& x=*event.objectObservation;
        QString text=QString("Object X%1 — %2\n%3\nObserved year %4; received year %5.\nPosition %6, %7 ±%8 ly.")
            .arg(x.id).arg(x.kind?unknown_object_name(*x.kind):"Unclassified physical contact")
            .arg(object_knowledge_name(x.level)).arg(qulonglong(x.observedTurn)).arg(qulonglong(x.receivedTurn))
            .arg(x.position.x,0,'f',1).arg(x.position.y,0,'f',1).arg(x.uncertainty);
        if (event.kind == GameEventKind::ScientificData)
            text += QString("\nExpedition complete: %1 %2 research points delivered. Each empire can study this object once.")
                .arg(event.quantity).arg(QString::fromStdString(research_field_name(event.researchField)));
        else
            text += "\nUse Field research with active scanners within 20 ly, limited by scanner range.";
        if (x.expiresTurn) text += QString("\nReported dissipation year %1.").arg(qulonglong(x.expiresTurn));
        return text;
    }
    if (event.kind == GameEventKind::SpaceBattle) return space_battle_text(event);
    if(event.contact) {
        const auto& c=*event.contact;
        QString text=QString("Contact %1 — %2%3\nObserved year %4; received year %5. Last position seen in year %6: (%7, %8), uncertainty %9 ly.\nMass estimate: %10–%11 kt. %12 observation%13.")
            .arg(c.fleet).arg(contact_quality_name(c.quality)).arg(c.lost?" / lost":"")
            .arg(qulonglong(c.observedTurn)).arg(qulonglong(event.turn)).arg(qulonglong(c.lastSeenTurn))
            .arg(c.position.x,0,'f',1).arg(c.position.y,0,'f',1).arg(c.uncertainty)
            .arg(c.massMinimum,0,'f',0).arg(c.massMaximum,0,'f',0)
            .arg(c.sensor==ContactSensor::Active?"Active":"Passive").arg(c.jammed?"; sensor quality reduced by interference":"");
        if(c.owner) text+=QString("\nObserved owner: Empire %1.").arg(c.owner);
        if(c.quality==ContactQuality::Identified) {
            QStringList hulls; for(auto h:c.hulls) hulls<<QString::fromStdString(hull_spec(h).name);
            text+=QString("\n%1 ships; hull classes: %2. Equipment, cargo and orders unknown.").arg(c.shipCount).arg(hulls.join(", "));
        }
        text+="\nThis is dated sensor evidence; loss of contact does not imply destruction.";
        return text;
    }
    if(event.sensorStatus) {
        const auto& s=*event.sensorStatus;
        auto status = QString("Observer %1 — sensor interference %2%\nObserved year %3. Received year %4.\nActive range %5 ly. Passive hull baseline %6 ly. Emission reception %7 ly.")
            .arg(s.fleet?QString("fleet %1").arg(s.fleet):QString("colony %1").arg(s.colony))
            .arg(s.interferencePercent).arg(qulonglong(s.observedTurn)).arg(qulonglong(event.turn))
            .arg(s.activeRange,0,'f',1).arg(s.passiveRange,0,'f',1).arg(s.emissionRange,0,'f',1);
        if (s.fastLinkJammed) status += "\nFast radio was jammed here. Distant commands and reports use slow radio while the interference lasts.";
        else if (s.interferencePercent) status += "\nLocal interference can also delay communication.";
        return status;
    }

    const auto* star = find_star(state, event.star);
    const auto* planet = event.planet != 0 ? find_planet_at_star(state, event.star) : nullptr;
    const auto battlePlanetName = planet
        ? QString::fromStdString(planet->name)
        : QString("Planet %1").arg(event.planet);
    const auto starName = star
        ? QString::fromStdString(star->name)
        : QString("deep space (%1, %2)").arg(event.position.x, 0, 'f', 0).arg(event.position.y, 0, 'f', 0);

    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
        return candidate.id == event.fleet;
    });
    const auto fleetName = fleet != state.fleets.end()
        ? QString::fromStdString(fleet->name)
        : QString("Fleet %1").arg(event.fleet);

    QString text;
    if (event.kind == GameEventKind::NativeOrbitalSupportRestored || event.kind == GameEventKind::NativeOrbitalReserveUsed
        || event.kind == GameEventKind::NativeOrbitalSupportFailure) {
        text = event_subject(state, event) + QString("\nPaid I/B/G: %1 / %2 / %3 kt. Remaining reserve: %4 support kits.\n"
            "One kit covers up to 25,000 residents for one annual bill. Reserve operation stops growth and production. "
            "Each year, 10% of residents without supplies or kits are lost. Deliver minerals or evacuate before stocks run out.")
            .arg(event.deliveredMinerals.ironium).arg(event.deliveredMinerals.boranium).arg(event.deliveredMinerals.germanium)
            .arg(event.quantity);
    } else if (event.kind == GameEventKind::NativeOrbitalRadiationLoss) {
        text = event_subject(state, event) + "\nThese residents were lost aboard the inhabited station. "
            "Refit a stronger radiation screen or evacuate. Protection changes only when the paid refit completes.";
    } else if (event.kind == GameEventKind::ResonanceProjectStatus) {
        text = event_subject(state,event) + QString("\nObserved turn %1; received turn %2.\nProgress: %3 / 600 work.")
            .arg(qulonglong(event.observedTurn)).arg(qulonglong(event.turn)).arg(event.quantity <= 600 ? event.quantity : 0);
        if (event.quantity > 600) text += QString("\nAwaiting %1 physically delivered xenocrystals.").arg(event.quantity-600);
        return text;
    } else if (event.kind == GameEventKind::RemoteMiningOutput) {
        text = event_subject(state, event) + "\nThe ore went into the world's mineral stockpile. "
            "History records it in the year the report arrived.";
    } else if ((event.kind >= GameEventKind::Bombardment && event.kind <= GameEventKind::EmissionDetected)
        || event.kind==GameEventKind::PlanetaryAftermath) {
        text = event_subject(state,event) + QString("\nObserved turn %1; received turn %2.\nPosition: %3, %4.")
            .arg(qulonglong(event.observedTurn)).arg(qulonglong(event.turn))
            .arg(event.position.x,0,'f',1).arg(event.position.y,0,'f',1);
        if (event.kind == GameEventKind::ScientificData)
            text += "\nThese research points have been delivered to your empire. Each field objective is finite; wreckage must contain unfamiliar technology.";
        else if (event.kind == GameEventKind::EmissionDetected) {
            if(event.emission) text+=QString("\n%1 channel. Emitted year %2; intercepted year %3; received year %4.")
                .arg(event.emission->channel==SignalChannel::Slow?"Slow":"Fast")
                .arg(qulonglong(event.emission->emittedTurn)).arg(qulonglong(event.observedTurn)).arg(qulonglong(event.turn));
            if (event.emission && event.emission->activity != SignalActivity::Unclassified)
                text += QString("\nObserved pattern — %1.").arg(signal_activity_name(event.emission->activity));
            if (event.quantity == kLocalizedEmissionRadiusLy)
                text += QString("\nCombined receiver bearings narrowed the signal area to ±%1 ly.").arg(event.quantity);
            text += "\nThis is an uncertain emission-time signal area. The source, owner and fleet composition are unverified; it may be a decoy. It does not track a departed source or decode its messages. The marker expires after this planning year.";
        }
        else if (event.kind == GameEventKind::MineStrike)
            text += "\nThe route was interrupted. A safe Warp or beam-equipped sweeping fleet can help with known fields.";
        else if(event.kind==GameEventKind::Bombardment) text += "\nReported population and installation losses are from this bombardment. Current colony conditions may have changed since the observation.";
        text+=aftermath_text(event);
        return text.toHtmlEscaped().replace("\n","<br>");
    } else if (event.kind >= GameEventKind::AnomalyDetected && event.kind <= GameEventKind::WormholeCollapsed) {
        text = event_subject(state, event) + QString("\nObservation: turn %1. Report received: turn %2.\nPosition: %3, %4.\n")
            .arg(static_cast<qulonglong>(event.observedTurn)).arg(static_cast<qulonglong>(event.turn))
            .arg(event.position.x, 0, 'f', 1).arg(event.position.y, 0, 'f', 1);
        text += event.kind == GameEventKind::WormholePresumedLost || event.kind == GameEventKind::WormholeOverdue
            ? "No emergence report has arrived. This is an assessment from missing contact, not immediate proof of destruction."
            : "Natural wormholes drift and may collapse. Exit knowledge is partial; transit can destroy the entire fleet.";
        return text.toHtmlEscaped().replace("\n", "<br>");
    } else if (event.kind == GameEventKind::RemoteGeologyObserved) {
        const auto c = event.deliveredMinerals;
        return event_subject(state, event) + QString("\nObserved by fleet #%1 in year %2. Received in year %3.\nDeposit estimates: I %4 / B %5 / G %6.")
            .arg(event.fleet).arg(qulonglong(event.observedTurn)).arg(qulonglong(event.turn))
            .arg(geology_band_text(c.ironium), geology_band_text(c.boranium), geology_band_text(c.germanium));
    } else if (event.kind == GameEventKind::SystemSurveyed) {
        QString detail;
        if (event.surveyLevel == SurveyLevel::SystemScan) {
            detail = "Ordinary scanner contact — planetary parameters require orbit or a penetrating scanner";
        } else if (planet) {
            detail = QString("%1 — habitability %2%3")
                         .arg(QString::fromStdString(planet->name))
                         .arg(event.quantity)
                         .arg(event.surveyLevel == SurveyLevel::BasicScan ? " estimated" : " confirmed");
            if (event.surveyLevel >= SurveyLevel::GeologicalSurvey) {
                const auto concentrations = planet_mineral_concentration(state, *planet);
                detail += QString(", deposits I %1 / B %2 / G %3")
                              .arg(concentrations.ironium, 0, 'f', 1)
                              .arg(concentrations.boranium, 0, 'f', 1)
                              .arg(concentrations.germanium, 0, 'f', 1);
            }
            if (event.surveyLevel >= SurveyLevel::DeepSurvey) {
                detail += event.precursorArtifactHint
                    ? "\nPossible artificial structures detected — exact nature unknown"
                    : "\nDeep survey complete — no unexamined unusual sites detected";
            }
        }
        if (star && star_is_variable(*star) && event.surveyLevel >= SurveyLevel::OrbitalSurvey) {
            detail += event.surveyLevel >= SurveyLevel::GeologicalSurvey
                ? QString("\nVariable star characterized — period %1 years, luminosity amplitude ±%2%")
                      .arg(star->variability.periodTurns)
                      .arg(star->variability.amplitudePercent)
                : QString("\nVariable star detected — remain in orbit to characterize its cycle");
        }
        QString surveyName = event.surveyLevel == SurveyLevel::SystemScan
            ? "Long-range system scan"
            : "Penetrating scan";
        if (event.surveyLevel == SurveyLevel::OrbitalSurvey) surveyName = "Orbital survey";
        else if (event.surveyLevel == SurveyLevel::GeologicalSurvey) surveyName = "Geological survey";
        else if (event.surveyLevel >= SurveyLevel::DeepSurvey) surveyName = "Deep survey";
        text = QString("Turn %1  •  %2: %3")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(surveyName, starName);
        if (!detail.isEmpty()) text += QString("\n%1").arg(detail);
    } else if(event.kind>=GameEventKind::EngineeringProgress && event.kind<=GameEventKind::EngineeringDismantled) {
        const auto project=QString::fromStdString(engineering_name(engineering_project_kind(event.productionKind)));
        QString detail;
        if(event.kind==GameEventKind::EngineeringPaused) detail=QString::fromStdString(engineering_block_name(EngineeringBlock(event.quantity)))+". Progress and paid materials remain on the planet.";
        else if(event.kind==GameEventKind::EngineeringCaptured) detail=QString("Captured at %1% progress. Resume through ordinary production with the new owner's technology and supporting station.").arg(event.quantity);
        else if(event.kind==GameEventKind::EngineeringDismantled) detail="Owner dismantled the project. Investment is not refunded; its environmental effect is removed.";
        else if(event.kind==GameEventKind::EngineeringResumed) detail=QString("Work or operation resumed at %1% progress.").arg(event.quantity);
        else if(event.quantity==0) detail=QString("Construction started; at least %1 years at maximum assembly capacity.").arg(engineering_work(engineering_project_kind(event.productionKind))/kEngineeringWorkPerYear);
        else if(event.quantity==100) detail=QString("Construction completed. Supported operation changes its environmental axis; output can be set from 0 to %1.").arg(engineering_max_strength(engineering_project_kind(event.productionKind)));
        else detail=QString("Construction milestone: %1% complete.").arg(event.quantity);
        if(event.productionKind==ProductionKind::OrbitalHabitat) {
            if(event.kind==GameEventKind::EngineeringProgress && event.quantity==100) detail="Construction complete: empty habitat for 2 million residents with three emergency reserve years. Transport or resettle real colonists.";
            if(event.kind==GameEventKind::EngineeringPaused || event.kind==GameEventKind::EngineeringResumed)
                detail+=QString(" Emergency reserve reported: %1 years; orbital residents lost in this annual status report: %2. Ordinary delayed observations provide the population manifest.").arg(event.technologyLevel).arg(qulonglong(event.deliveredColonists));
        }
        if(event.productionKind==ProductionKind::RadicalTransformation) {
            if(event.kind==GameEventKind::EngineeringProgress && event.quantity==100)detail="Preparation complete. Explicit commitment is required; preparation can still be cancelled without a refund.";
            if(event.kind==GameEventKind::EngineeringProgress && event.quantity>=kTransformationProgressBase)
                detail=event.quantity==kTransformationProgressBase?"Point of no return passed. Residents are sheltered; surface mining, production, research and growth stop. Transport residents elsewhere to keep them productive.":event.quantity==kTransformationProgressBase+100?"Permanent transformation complete. The planet now has the initiating race's target axes and a new stable natural baseline.":QString("Irreversible transition %1% complete. Loss of support pauses progress without rolling back physical changes.").arg(event.quantity-kTransformationProgressBase);
            if(event.kind==GameEventKind::EngineeringDismantled)detail="Equipment removed without refund. Any completed permanent transformation remains on the planet.";
        }
        if(event.productionKind==ProductionKind::WormholeExperiment) {
            if(event.kind==GameEventKind::EngineeringProgress && event.quantity==100)detail="Generator construction complete; explicit experiment activation is required.";
            if(event.kind==GameEventKind::EngineeringProgress && event.quantity==kExperimentOpenedProgress)detail="An experimental transient wormhole opened. Its exit is unknown until explored and reported. Ordinary drift, fleet-loss risk and delayed observations apply; the generator is spent.";
            if(event.kind==GameEventKind::EngineeringDismantled)detail="Generator removed without refund. A wormhole already opened continues independently until collapse.";
        }
        text=QString("Year %1 • %2 at %3.\n%4").arg(qulonglong(event.observedTurn)).arg(project,event_planet_name(state,event),detail);
    } else if (event.kind == GameEventKind::OrbitalBaseStatus) {
        if (event.quantity==4 || event.quantity==5) {
            text=QString("Year %1 • %2 permanently dismantled after evacuation. Recovered I/B/G %3/%4/%5 kt, all remaining stocks and fuel transferred to the recovery transport. %6")
                .arg(qulonglong(event.observedTurn)).arg(fleetName)
                .arg(event.deliveredMinerals.ironium).arg(event.deliveredMinerals.boranium).arg(event.deliveredMinerals.germanium)
                .arg(event.quantity==5?"A full-price colony station project was queued; services await normal construction.":"The orbital station slot is free.");
        } else text=QString("Year %1 • %2. %3\nResidents lost during the observed year: %4. Radiation protection and emergency life-support reserves are separate; deliver supplies, refit protection or evacuate.")
            .arg(qulonglong(event.observedTurn)).arg(fleetName)
            .arg(event.quantity==3 ? "Paid base refit completed." : event.quantity==2 ? "Base evacuated / empty." : event.quantity==1 ? "Life support supplied." : "Life support unavailable: using reserves or suffering attrition.")
            .arg(qulonglong(event.deliveredColonists));
    } else if (event.kind == GameEventKind::OutpostDeployed || event.kind == GameEventKind::OutpostDeploymentFailed
        || event.kind == GameEventKind::OutpostFuelExhausted) {
        const auto kind=QString::fromStdString(outpost_kind_name(OutpostKind(event.quantity)));
        text=QString("Year %1 • %2 at %3, %4.\n%5")
            .arg(qulonglong(event.observedTurn)).arg(fleetName).arg(event.position.x,0,'f',1).arg(event.position.y,0,'f',1)
            .arg(event.kind==GameEventKind::OutpostDeployed
                ? (event.quantity==int(OutpostKind::OrbitalShipyard) ? QString("Orbital constructor anchored permanently. Six supplied assembly years are required; use Independent orbital shipyards for workers, stocks and radiation protection.")
                    : event.quantity==int(OutpostKind::SensorArray) ? QString("Sensor array permanently deployed. Powered coverage: 250 ly ordinary / 75 ly penetrating. Upkeep: 1 mg/year; tankers replenish fuel. Scans reach headquarters through ordinary communications.")
                    : event.quantity==int(OutpostKind::CargoCache) ? QString("Cargo cache permanently deployed: 2000 kt additional material storage, no population. Use Cargo between co-located friendly ships. No stock is created. Upkeep: 1 mg/year; stored material remains accessible without operating fuel.")
                    : kind + " permanently deployed. Upkeep: 1 mg/year. Depots dispense finite fuel; relays extend communications by 300 ly while powered.")
                : event.kind==GameEventKind::OutpostFuelExhausted
                ? QString("Operating fuel exhausted: fuel-dependent services are offline. Send a tanker with Supply outpost; the installation and its stored cargo remain in place.")
                : event.quantity==int(OutpostKind::OrbitalShipyard) ? QString("Orbital deployment failed. The one-ship constructor must be idle at the selected planet, with no occupied station slot or foreign surface colony.")
                : QString("Deployment failed physical validation. Check one ship with one kit, no colonists, hull condition, an idle final waypoint, 5 ly stellar clearance and 1 ly separation from other installations."));
    } else if (event.kind == GameEventKind::StargateTransit || event.kind == GameEventKind::MobileStargateTransit) {
        const bool mobile = event.kind == GameEventKind::MobileStargateTransit;
        const auto movement = mobile
            ? QString("%1 jumped to %2 through an Expedition Stargate.").arg(fleetName, mobile_stargate_destination(state, event))
            : QString("%1 transited to the gate at %2 without burning fuel.").arg(fleetName, event_planet_name(state, event));
        text = QString("Turn %1  •  %2\n"
                       "Cargo aboard at transit: I %3 / B %4 / G %5 kt; %6 colonists. "
                       "Cargo remains aboard until explicitly unloaded.")
            .arg(qulonglong(event.observedTurn)).arg(movement)
            .arg(event.deliveredMinerals.ironium).arg(event.deliveredMinerals.boranium)
            .arg(event.deliveredMinerals.germanium).arg(qulonglong(event.deliveredColonists));
        if (mobile) text += QString("\nThe mobile gates spent %1 mg of fuel in total. The travelling fleet kept its fuel.")
            .arg(event.quantity / kFuelContainersPerMg);
        else if (event.quantity > 0) text += QString("\nResonant pulse consumed %1 xenocrystals at the source gate.").arg(event.quantity);
        else if (event.quantity < 0) text += QString("\nOverload added %1 percentage points of hull damage.")
            .arg(event.quantity / -10.0, 0, 'f', 1);
    } else if (event.kind == GameEventKind::MobileStargateTransitFailed) {
        text = QString("Turn %1  •  %2 could not transit through an Expedition Stargate. The gates spent no fuel.\n"
                       "The order made one attempt. Send a new transit order to try again.")
            .arg(qulonglong(event.observedTurn)).arg(fleetName);
    } else if (event.kind == GameEventKind::StargateTransitFailed) {
        text = (event.quantity < 0)
            ? QString("Turn %1  •  %2 was lost with all ships and cargo during an overloaded stargate jump.")
                .arg(qulonglong(event.observedTurn)).arg(fleetName)
            : QString("Turn %1  •  %2 could not transit. The transit caused no movement or fuel charge. "
                       "The resolver rechecked gate ownership, fittings, distance, loaded mass, "
                       "fleet condition and any requested resonance technology/source crystals; "
                       "at least one requirement was unavailable. No xenocrystals were consumed by this failed transit. An onboard gate step stays in place and retries next year; Stop or replacement waits for command delivery.")
            .arg(qulonglong(event.observedTurn)).arg(fleetName);
    } else if (event.kind == GameEventKind::FleetArrived) {
        text = QString("Turn %1  •  %2 arrived at %3 and continues its route")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(fleetName, starName);
    } else if (event.kind == GameEventKind::RouteCompleted) {
        text = QString("Turn %1  •  %2 completed its route at %3")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(fleetName, starName);
    } else if (event.kind == GameEventKind::FleetStalledForFuel) {
        text = QString("Turn %1  •  Warning: %2 cannot continue — insufficient fuel")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(fleetName);
    } else if (event.kind == GameEventKind::FleetMobilityRestored) {
        text = QString("Turn %1  •  %2 is operational after hull repairs at %3. "
                       "The previous route was cleared at critical damage; issue a new order to depart.")
                   .arg(static_cast<qulonglong>(event.observedTurn))
                   .arg(fleetName, starName);
    } else if (event.kind == GameEventKind::FleetTargetLost) {
        text = QString("Turn %1  •  Warning: %2 lost moving target Fleet %3; route cleared")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(fleetName)
                   .arg(event.quantity);
    } else if (event.kind == GameEventKind::FleetScrapStatus || event.kind == GameEventKind::DecoyBroadcastStatus) {
        const bool decoy = event.kind == GameEventKind::DecoyBroadcastStatus;
        const auto action = decoy ? QString("Broadcast Decoy") : QString("Scrap Fleet");
        if (event.quantity <= 2) {
            text = decoy ? QString("False signal sent. The probe was expended. ") : QString("Scrap Fleet completed. ");
            text += QString("Recovered I %1 / B %2 / G %3 kt %4. Mineral cargo is included intact; no production resources are refunded.")
            .arg(event.deliveredMinerals.ironium,0,'f',2).arg(event.deliveredMinerals.boranium,0,'f',2)
            .arg(event.deliveredMinerals.germanium,0,'f',2)
            .arg(event.quantity == 1 ? "on the colony surface"
                : event.deliveredMinerals.ironium + event.deliveredMinerals.boranium + event.deliveredMinerals.germanium > 0
                    ? "as collectible wreckage (20-year lifetime)" : "— no recoverable material remains");
        } else {
            text = action + " waits. "
                + (event.quantity == 3 ? "Unload colonists, scientific samples and xenocrystals first. Stop cancels this order."
                    : event.quantity == 4 ? "Use the installation's decommission controls."
                    : event.quantity == 6 ? "The colony mineral stock is full."
                    : event.quantity == 7 ? "Separate a Survey Probe fitted with a Decoy Transmitter."
                    : "Enable transmissions or reach a friendly populated colony to send the final report.");
        }
    } else if (event.kind == GameEventKind::RadioSilenceEnded) {
        text = QString("Turn %1 • %2 returned to Standard mode after %3.")
            .arg(qulonglong(event.observedTurn)).arg(fleetName,
                event.quantity ? "surviving a space battle" : "its onboard sensors detected a foreign hull");
    } else if (event.kind == GameEventKind::FleetsMerged) {
        text = QString("Turn %1  •  Fleet %2 rendezvoused with %3 and merged into it")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(event.quantity)
                   .arg(fleetName);
    } else if (event.kind == GameEventKind::FleetFittingScanned) {
        text = QString("Contact %1 • %2 fitted design(s) observed in year %3. Select the contact and choose View fitting.")
            .arg(event.fleet).arg(event.quantity).arg(qulonglong(event.observedTurn));
    } else if (event.kind == GameEventKind::ProductionCompleted && event.terraformingHabitability) {
        text = QString("%1 — Habitability after terraforming: %2% in year %3.")
            .arg(event_planet_name(state, event)).arg(*event.terraformingHabitability).arg(qulonglong(event.observedTurn));
    } else if (event.kind == GameEventKind::ProductionCompleted) {
        const auto planetName = planet
            ? QString::fromStdString(planet->name)
            : QString("Colony %1").arg(event.planet);
        text = QString("Turn %1  •  %2 completed on %3")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(production_item_name(state, event), planetName);
    } else if (event.kind == GameEventKind::ColonyFounded) {
        const auto planetName = planet
            ? QString::fromStdString(planet->name)
            : QString("Planet %1").arg(event.planet);
        text = QString("Turn %1  •  New colony founded on %2")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(planetName);
    } else if (event.kind == GameEventKind::FreightDelivered) {
        text = QString("Turn %1  •  Cargo delivered to %2\n"
                       "Minerals: I %3 / B %4 / G %5 kt; colonists: %6")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(event_planet_name(state, event))
                   .arg(event.deliveredMinerals.ironium, 0, 'f', 2)
                   .arg(event.deliveredMinerals.boranium, 0, 'f', 2)
                   .arg(event.deliveredMinerals.germanium, 0, 'f', 2)
                   .arg(static_cast<qulonglong>(event.deliveredColonists));
    } else if (event.kind == GameEventKind::EnemyFleetDetected
        || event.kind == GameEventKind::EnemyFleetLost) {
        const auto location = event.star != 0 ? starName
            : QString("(%1, %2)").arg(event.position.x, 0, 'f', 0).arg(event.position.y, 0, 'f', 0);
        text = QString("Turn %1  •  %2: enemy fleet %3 (Empire %4)\n"
                       "Last observed at %5 in year %6. Its current position and composition are unknown.")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(event.kind == GameEventKind::EnemyFleetDetected ? "Contact detected" : "Contact lost")
                   .arg(event.fleet)
                   .arg(event.contactOwner)
                   .arg(location)
                   .arg(static_cast<qulonglong>(event.observedTurn));
    } else if (event.kind == GameEventKind::LandingBlocked) {
        text = QString("Turn %1  •  Landing blocked at %2\n"
                       "A hostile orbital station prevented landing, even if unarmed. "
                       "Destroy it before landing colonists or founding a colony. "
                       "The landing transferred no colonists or cargo; they remained aboard at the time of the report.")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(battlePlanetName);
    } else if (event.kind == GameEventKind::GroundInvasionWon) {
        text = QString("Turn %1  •  Ground invasion succeeded on %2\n"
                       "The colony was captured; %3 attacking colonists survived.")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(battlePlanetName)
                   .arg(event.quantity);
    } else if (event.kind == GameEventKind::GroundInvasionLost) {
        text = QString("Turn %1  •  Warning: ground invasion was repelled on %2\n"
                       "%3 defending colonists remain.")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(battlePlanetName)
                   .arg(event.quantity);
    } else if (event.kind == GameEventKind::GroundDefenseWon) {
        text = QString("Turn %1  •  Ground defenses held on %2\n"
                       "%3 defending colonists remain.")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(battlePlanetName)
                   .arg(event.quantity);
    } else if (event.kind == GameEventKind::ColonyLost) {
        text = QString("Turn %1  •  Critical: %2 is no longer your colony\n"
                       "%3 enemy colonists survived; zero may indicate bombardment emptied the colony.")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(battlePlanetName)
                   .arg(event.quantity);
    } else if (event.kind == GameEventKind::ResearchLevelCompleted) {
        text = QString("Turn %1  •  Research completed: %2 %3")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(QString::fromStdString(research_field_name(event.researchField)))
                   .arg(event.technologyLevel);
        QStringList technologies;
        for (const auto& unlock : research_unlocks()) {
            if (unlock.legacyPropulsion && !player_uses_legacy_propulsion(state, event.recipient)) continue;
            const bool threshold = (unlock.field == event.researchField && unlock.level == event.technologyLevel)
                || unlock.extraLevels[static_cast<std::size_t>(event.researchField)] == event.technologyLevel;
            if (threshold && research_unlock_available(state, event.recipient, unlock))
                technologies << QString::fromStdString(unlock.name);
        }
        if (!technologies.isEmpty()) text += "\nAvailable technologies: " + technologies.join(", ");
    } else if (event.kind == GameEventKind::PrecursorArtifactsDiscovered) {
        const auto planetName = planet
            ? QString::fromStdString(planet->name)
            : QString("Planet %1").arg(event.planet);
        text = QString("Turn %1  •  Archaeological discovery on %2\n"
                       "A precursor site yielded %3 RP to the current %4 research plan. "
                       "The site is now exhausted and remains in the planet's history.")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(planetName)
                   .arg(event.quantity)
                   .arg(QString::fromStdString(research_field_name(event.researchField)));
    } else if (event.kind == GameEventKind::ProductionWaitingForMinerals
        || event.kind == GameEventKind::ProductionWaitingForShipyard) {
        const auto reason = event.kind == GameEventKind::ProductionWaitingForShipyard
            ? "requires an orbital shipyard"
            : "is waiting for minerals";
        text = QString("Turn %1  •  Warning: %2 on %3 %4")
                   .arg(static_cast<qulonglong>(event.turn))
                   .arg(production_item_name(state, event), event_planet_name(state, event), reason);
    } else {
        text = event_subject(state, event);
    }

    text+=aftermath_text(event);
    const auto delay = event.turn > event.observedTurn ? event.turn - event.observedTurn : 0;
    if (delay > 0) {
        text += QString("\nObserved Turn %1 • received after %2 turn%3")
                    .arg(static_cast<qulonglong>(event.observedTurn))
                    .arg(static_cast<qulonglong>(delay))
                    .arg(delay == 1 ? "" : "s");
    }
    return text;
}

} // namespace

void MainWindow::installTurnMessages()
{
    if (turnMessagesDock_) return;

    turnMessagesDock_ = new QDockWidget("Turn Messages", this);
    turnMessagesDock_->setObjectName("turnMessagesDock");
    turnMessagesDock_->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::RightDockWidgetArea);

    auto* content = new QWidget(turnMessagesDock_);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(5, 5, 5, 5);
    layout->setSpacing(4);

    turnMessagesSummary_ = new QLabel("No strategic reports.", content);
    turnMessagesSummary_->setObjectName("turnMessagesSummary");

    turnMessageAgeFilter_ = new QComboBox(content);
    turnMessageAgeFilter_->setObjectName("turnMessageAgeFilter");
    turnMessageAgeFilter_->addItem("All turns", 0);
    turnMessageAgeFilter_->addItem("This turn", 1);
    turnMessageAgeFilter_->addItem("Last 5 turns", 5);
    turnMessageAgeFilter_->addItem("Last 10 turns", 10);
    turnMessageAgeFilter_->addItem("Last 25 turns", 25);
    turnMessageAgeFilter_->setCurrentIndex(turnMessageAgeFilter_->findData(10));
    turnMessageAgeFilter_->setToolTip("Limit reports by their game turn");

    turnMessageTypeFilter_ = new QComboBox(content);
    turnMessageTypeFilter_->setObjectName("turnMessageTypeFilter");
    turnMessageTypeFilter_->addItem("All subjects", static_cast<int>(MessageTypeFilter::All));
    turnMessageTypeFilter_->addItem("Exploration reports", static_cast<int>(MessageTypeFilter::Exploration));
    turnMessageTypeFilter_->addItem("Archaeological discoveries", static_cast<int>(MessageTypeFilter::Archaeology));
    turnMessageTypeFilter_->addItem("Fleet movement", static_cast<int>(MessageTypeFilter::FleetMovement));
    turnMessageTypeFilter_->addItem("Ships completed", static_cast<int>(MessageTypeFilter::ShipConstruction));
    turnMessageTypeFilter_->addItem("Infrastructure completed", static_cast<int>(MessageTypeFilter::Infrastructure));
    turnMessageTypeFilter_->addItem("New colonies", static_cast<int>(MessageTypeFilter::Colonization));
    turnMessageTypeFilter_->addItem("Cargo deliveries", static_cast<int>(MessageTypeFilter::Freight));
    turnMessageTypeFilter_->addItem("Enemy contacts", static_cast<int>(MessageTypeFilter::EnemyContacts));
    turnMessageTypeFilter_->addItem("Combat", static_cast<int>(MessageTypeFilter::Combat));
    turnMessageTypeFilter_->addItem("Observed hostile activity",
        static_cast<int>(MessageTypeFilter::ObservedHostileActivity));
    turnMessageTypeFilter_->setItemData(
        turnMessageTypeFilter_->findData(static_cast<int>(MessageTypeFilter::ObservedHostileActivity)),
        "Received enemy contacts, emissions, interference and combat reports only; "
        "unknown opponent actions remain hidden.", Qt::ToolTipRole);
    turnMessageTypeFilter_->addItem("Research completed", static_cast<int>(MessageTypeFilter::Research));
    turnMessageTypeFilter_->addItem("Production delays", static_cast<int>(MessageTypeFilter::ProductionDelays));
    turnMessageTypeFilter_->addItem("Warnings", static_cast<int>(MessageTypeFilter::Warnings));
    turnMessageTypeFilter_->setToolTip("Show only one semantic subject category");

    turnMessagePlanetFilter_ = new QComboBox(content);
    turnMessagePlanetFilter_->setObjectName("turnMessagePlanetFilter");
    turnMessagePlanetFilter_->addItem("All planets", static_cast<quint32>(0));
    turnMessagePlanetFilter_->setToolTip("Show reports associated with one planet");

    auto* filterRow = new QHBoxLayout;
    filterRow->addWidget(turnMessageAgeFilter_);
    filterRow->addWidget(turnMessageTypeFilter_);
    filterRow->addWidget(turnMessagePlanetFilter_);

    turnMessagesList_ = new QListWidget(content);
    turnMessagesList_->setObjectName("turnMessagesList");
    turnMessagesList_->setWordWrap(false);
    // Changing a single unread flag must not remeasure every subject.
    turnMessagesList_->setUniformItemSizes(true);
    turnMessagesList_->setAlternatingRowColors(true);
    turnMessagesList_->setMinimumWidth(290);

    turnMessageBody_ = new QTextBrowser(content);
    turnMessageBody_->setObjectName("turnMessageBody");
    turnMessageBody_->setPlaceholderText("Select a report to read it.");

    auto* reader = new QSplitter(Qt::Horizontal, content);
    reader->setObjectName("turnMessageReader");
    reader->setHandleWidth(6);
    reader->setStyleSheet("QSplitter#turnMessageReader::handle { background: #1b2c3b; }"
        "QSplitter#turnMessageReader::handle:hover { background: #3d6583; }");
    reader->addWidget(turnMessagesList_);
    reader->addWidget(turnMessageBody_);
    reader->setStretchFactor(0, 0);
    reader->setStretchFactor(1, 1);
    reader->setSizes({330, 680});

    auto* nextUnread = new QPushButton("Next unread", content);
    nextUnread->setObjectName("nextUnreadTurnMessage");
    auto* previousUnread = new QPushButton("Previous unread", content);
    previousUnread->setObjectName("previousUnreadTurnMessage");
    turnMessageShowOnMapButton_ = new QPushButton("Show on map", content);
    turnMessageShowOnMapButton_->setObjectName("showTurnMessageOnMap");
    turnMessageHideSimilarButton_ = new QPushButton("Hide similar", content);
    turnMessageHideSimilarButton_->setObjectName("hideSimilarTurnMessages");
    turnMessageHideSimilarButton_->setToolTip(
        "Hide this semantic event type, while leaving other subjects visible");
    turnMessageRestoreHiddenButton_ = new QPushButton("Restore hidden", content);
    turnMessageRestoreHiddenButton_->setObjectName("restoreHiddenTurnMessages");
    auto* clearMessages = new QPushButton("Clear messages", content);
    clearMessages->setObjectName("clearTurnMessages");
    clearMessages->setToolTip("Clear all your reports, including those hidden by filters. "
        "In a host game the campaign archive is retained and reports return on reload.");
    auto* navigationRow = new QHBoxLayout;
    navigationRow->addWidget(previousUnread);
    navigationRow->addWidget(nextUnread);
    navigationRow->addStretch(1);
    auto* buttonRow = new QHBoxLayout;
    buttonRow->addWidget(turnMessageShowOnMapButton_);
    buttonRow->addWidget(turnMessageHideSimilarButton_);
    buttonRow->addWidget(turnMessageRestoreHiddenButton_);
    buttonRow->addStretch(1);
    buttonRow->addWidget(clearMessages);
    layout->addWidget(turnMessagesSummary_);
    layout->addLayout(filterRow);
    layout->addWidget(reader, 1);
    layout->addLayout(navigationRow);
    layout->addLayout(buttonRow);
    turnMessagesDock_->setWidget(content);
    addDockWidget(Qt::BottomDockWidgetArea, turnMessagesDock_);
    turnMessagesDock_->hide();

    QMenu* view = menuBar()->findChild<QMenu*>("sunsViewMenu");
    if (!view) {
        view = menuBar()->addMenu("&View");
        view->setObjectName("sunsViewMenu");
    }
    view->addAction(turnMessagesDock_->toggleViewAction());

    QSettings settings("SunsProject", "Suns");
    for (const auto& key : settings.value("messages/hiddenClasses").toStringList()) {
        hiddenTurnMessageClasses_.insert(key);
    }

    const auto selectedEvent = [this]() -> const GameEvent* {
        const auto* item = turnMessagesList_ ? turnMessagesList_->currentItem() : nullptr;
        return find_event(turnMessages_, item);
    };

    const auto showOnMap = [this](const GameEvent& snapshot) {
        const auto* event = &snapshot;
        if (!event) return;
        if (event->kind == GameEventKind::EmissionDetected) {
            const auto size=view_->mapToScene(view_->viewport()->rect()).boundingRect().size();
            const QRectF focus(event->position.x-size.width()/2-2,event->position.y-size.height()/2-2,size.width()+4,size.height()+4);
            scene_->setSceneRect(scene_->sceneRect().united(focus));
            view_->centerOn(event->position.x,event->position.y);return;
        }
        if (event->star == 0 && event->fleet == 0) return;
        const bool battle = event->kind == GameEventKind::SpaceBattle;
        if(event->contact || event->sensorStatus || event->objectObservation || event->mediumObservation) { view_->centerOn(event->position.x,event->position.y); return; }
        const auto& received = receivedPlayerState();
        const auto starId = event->star;
        const auto* star = find_star(received, starId);
        const auto fleet = std::find_if(received.fleets.begin(), received.fleets.end(), [&](const Fleet& candidate) {
            return candidate.id == event->fleet && candidate.owner == pendingOrders_.player;
        });
        // A world report keeps its source fleet ID while focusing the surveyed system.
        const bool worldReport = event->kind == GameEventKind::RemoteMiningOutput
            || event->kind == GameEventKind::RemoteGeologyObserved;
        const bool focusFleet = fleet != received.fleets.end() && !worldReport;
        // Selection callbacks and scene refreshes may replace the received view.
        auto position = event->position;
        if (!battle && focusFleet) position = fleet->position;
        else if (!battle && star) position = star->position;
        if (focusFleet) {
            if (star) selection_.star = starId;
            selectWorkspaceObject(2, event->fleet);
        } else if (star) {
            selectWorkspaceObject(1, starId);
        }
        rebuildScene(false);
        view_->centerOn(position.x, position.y);
    };

    connect(turnMessagesList_, &QListWidget::currentItemChanged, this,
        [this](QListWidgetItem* current, QListWidgetItem*) { displayTurnMessage(current, true); });
    connect(turnMessagesList_, &QListWidget::itemClicked, this,
        [this](QListWidgetItem* item) {
            // currentItemChanged already opens a newly selected row. A click
            // on the initially displayed (unread) row still marks it read.
            if (item->data(kUnreadRole).toBool()) displayTurnMessage(item, true);
        });
    connect(turnMessagesList_, &QListWidget::itemDoubleClicked, this,
        [this, showOnMap](QListWidgetItem* item) {
            const auto* source=find_event(turnMessages_, item);
            if(!source)return;const auto snapshot=*source;
            displayTurnMessage(item,true);showOnMap(snapshot);
        });
    connect(turnMessageShowOnMapButton_, &QPushButton::clicked, this, [this, selectedEvent, showOnMap] {
        const auto* source=selectedEvent();if(!source)return;const auto snapshot=*source;
        displayTurnMessage(turnMessagesList_->currentItem(), true);
        showOnMap(snapshot);
    });
    const auto navigateUnread = [this](int direction) {
        if (!turnMessagesList_ || turnMessagesList_->count() == 0) return;
        const int count = turnMessagesList_->count();
        int start = turnMessagesList_->currentRow();
        if (start < 0) start = direction > 0 ? -1 : 0;
        for (int offset = 1; offset <= count; ++offset) {
            const int row = (start + direction * offset + count) % count;
            auto* item = turnMessagesList_->item(row);
            if (!item->data(kUnreadRole).toBool()) continue;
            if (item == turnMessagesList_->currentItem()) displayTurnMessage(item, true);
            else turnMessagesList_->setCurrentItem(item);
            turnMessagesList_->scrollToItem(item);
            return;
        }
        statusBar()->showMessage("No unread turn messages", 1800);
    };
    connect(nextUnread, &QPushButton::clicked, this,
        [navigateUnread] { navigateUnread(1); });
    connect(previousUnread, &QPushButton::clicked, this,
        [navigateUnread] { navigateUnread(-1); });
    connect(turnMessageHideSimilarButton_, &QPushButton::clicked, this, [this, selectedEvent] {
        const auto* event = selectedEvent();
        if (!event) return;
        hiddenTurnMessageClasses_.insert(message_class(*event));
        QStringList stored;
        for (const auto& key : hiddenTurnMessageClasses_) stored.push_back(key);
        QSettings("SunsProject", "Suns").setValue("messages/hiddenClasses", stored);
        refreshTurnMessages();
    });
    connect(turnMessageRestoreHiddenButton_, &QPushButton::clicked, this, [this] {
        hiddenTurnMessageClasses_.clear();
        QSettings("SunsProject", "Suns").remove("messages/hiddenClasses");
        refreshTurnMessages();
    });
    connect(turnMessageAgeFilter_, &QComboBox::currentIndexChanged, this,
        [this](int) { refreshTurnMessages(); });
    connect(turnMessageTypeFilter_, &QComboBox::currentIndexChanged, this,
        [this](int) { refreshTurnMessages(); });
    connect(turnMessagePlanetFilter_, &QComboBox::currentIndexChanged, this,
        [this](int) { refreshTurnMessages(); });
    connect(clearMessages, &QPushButton::clicked, this, [this] {
        turnMessages_.clear();
        readTurnMessageIds_.clear();
        session_->publishMessages(this);
        refreshTurnMessages();
        statusBar()->showMessage("Turn messages cleared", 1800);
    });

    refreshTurnMessages();
}

void MainWindow::appendTurnMessages(const std::vector<GameEvent>& events)
{
    if (events.empty() && turnMessages_.empty()) return;
    if (!turnMessagesDock_) installTurnMessages();

    // Index just the incoming batch. Scan history once, then append the first
    // occurrence of each new recipient event in its original delivery order.
    std::unordered_set<std::uint64_t> incoming;
    for (const auto& event : events)
        if (event.recipient == pendingOrders_.player) incoming.insert(event.id);
    const auto previousSize = turnMessages_.size();
    if (!incoming.empty()) {
        for (const auto& existing : turnMessages_) incoming.erase(existing.id);
        for (const auto& event : events)
            if (event.recipient == pendingOrders_.player && incoming.erase(event.id)) turnMessages_.push_back(event);
    }

    // Age filters advance even in a year with no reports for this player.
    if (turnMessages_.empty()) return;
    const bool ageOnly = turnMessages_.size() == previousSize;
    session_->publishMessages(this, ageOnly);
    refreshTurnMessages(ageOnly);
    if (ageOnly) return;
    turnMessagesDock_->show();
    turnMessagesDock_->raise();
}

void MainWindow::displayTurnMessage(QListWidgetItem* item, bool markRead)
{
    const auto* event = find_event(turnMessages_, item);
    if (!event) {
        if (turnMessageBody_) turnMessageBody_->clear();
        if (turnMessageShowOnMapButton_) turnMessageShowOnMapButton_->setEnabled(false);
        if (turnMessageHideSimilarButton_) turnMessageHideSimilarButton_->setEnabled(false);
        return;
    }
    if (markRead && readTurnMessageIds_.insert(event->id).second) session_->publishMessages(this);
    const bool unread = !readTurnMessageIds_.contains(event->id);
    if (unread != item->data(kUnreadRole).toBool()) {
        item->setData(kUnreadRole, unread);
        auto font = item->font();
        font.setBold(unread);
        item->setFont(font);
        updateTurnMessagesSummary();
    }
    const auto text = event_text(receivedPlayerState(), *event);
    if (event->kind == GameEventKind::SpaceBattle) turnMessageBody_->setHtml(text);
    else if (turnMessageBody_->toPlainText() != text) turnMessageBody_->setPlainText(text);
    turnMessageShowOnMapButton_->setEnabled(event->kind == GameEventKind::EmissionDetected || event->star != 0 || event->fleet != 0);
    turnMessageHideSimilarButton_->setEnabled(true);
}

void MainWindow::refreshTurnMessages(bool ageOnly)
{
    if (!turnMessagesList_ || !turnMessagesSummary_) return;
    const auto age = turnMessageAgeFilter_ ? turnMessageAgeFilter_->currentData().toUInt() : 0;
    const auto expired = [this, age](std::uint64_t turn) {
        return age && turn <= state_.turn && state_.turn - turn >= age;
    };

    // The archive can stay fixed while a received contact disappears or a
    // formerly unknown world gains a name. Compare just the subject data.
    const auto* received = turnMessages_.empty() ? nullptr : &receivedPlayerState();
    ReportNames names;
    if (received) {
        for (const auto& fleet : received->fleets) names.fleets.emplace(fleet.id, fleet.name);
        for (const auto& planet : received->planets) names.planets.emplace(planet.id, planet.name);
        for (const auto& design : received->shipDesigns) names.designs.emplace(design.id, design.name);
    }
    const bool planetsChanged = names.planets != reportNames_.planets;
    const bool subjectsChanged = ageOnly && names != reportNames_;
    reportNames_ = std::move(names);
    const auto selectedId = turnMessagesList_->currentItem()
        ? turnMessagesList_->currentItem()->data(kEventIdRole).toULongLong()
        : 0;

    // A star-only report belongs to its first planet. Resolve that relationship
    // once per refresh, including for older reports outside the age filter.
    std::unordered_map<StarId, PlanetId> planetAtStar;
    if (received) {
        for (const auto& planet : received->planets) planetAtStar.try_emplace(planet.star, planet.id);
    }
    const auto reportPlanet = [&](const GameEvent& event) -> PlanetId {
        if (event.planet) return event.planet;
        const auto found = planetAtStar.find(event.star);
        return found == planetAtStar.end() ? 0 : found->second;
    };

    const auto selectedPlanet = turnMessagePlanetFilter_
        ? static_cast<PlanetId>(turnMessagePlanetFilter_->currentData().toUInt())
        : 0;
    if (turnMessagePlanetFilter_ && (!ageOnly || planetsChanged)) {
        std::set<PlanetId> planets;
        for (const auto& event : turnMessages_) {
            if (const auto planet = reportPlanet(event); planet != 0) planets.insert(planet);
        }
        const QSignalBlocker blocker(turnMessagePlanetFilter_);
        turnMessagePlanetFilter_->clear();
        turnMessagePlanetFilter_->addItem("All planets", static_cast<quint32>(0));
        for (const auto planetId : planets) {
            const auto* planet = find_planet(*received, planetId);
            const auto name = planet
                ? QString::fromStdString(planet->name)
                : QString("Planet %1").arg(planetId);
            turnMessagePlanetFilter_->addItem(name, static_cast<quint32>(planetId));
        }
        const auto index = turnMessagePlanetFilter_->findData(static_cast<quint32>(selectedPlanet));
        turnMessagePlanetFilter_->setCurrentIndex(index >= 0 ? index : 0);
    }

    const auto type = turnMessageTypeFilter_
        ? static_cast<MessageTypeFilter>(turnMessageTypeFilter_->currentData().toInt())
        : MessageTypeFilter::All;
    const auto planetFilter = turnMessagePlanetFilter_
        ? static_cast<PlanetId>(turnMessagePlanetFilter_->currentData().toUInt())
        : 0;

    // An age-only notification is shared, but the filters belong to each
    // window. A new planet can also change which star-only reports match.
    if (ageOnly && (!oldestVisibleReportTurn_ || !expired(*oldestVisibleReportTurn_))
        && (!selectedPlanet || !planetsChanged)) {
        if (subjectsChanged) {
            // Update names in place, preserving selection and scroll position.
            for (int row = 0; row < turnMessagesList_->count(); ++row) {
                auto* item = turnMessagesList_->item(row);
                const auto* event = find_event(turnMessages_, item);
                if (!event) continue;
                const auto subject = event_subject(*received, *event);
                if (item->text() == subject) continue;
                item->setText(subject);
                item->setToolTip(QStringLiteral("<qt>%1</qt>").arg(subject.toHtmlEscaped()));
            }
        }
        const auto before = hiddenTurnMessagesCount_;
        while (!hiddenReportsByTurn_.empty() && expired(hiddenReportsByTurn_.begin()->first)) {
            hiddenTurnMessagesCount_ -= hiddenReportsByTurn_.begin()->second;
            hiddenReportsByTurn_.erase(hiddenReportsByTurn_.begin());
        }
        if (before != hiddenTurnMessagesCount_) updateTurnMessagesSummary();
        auto* selected = turnMessagesList_->currentItem();
        const auto* event = find_event(turnMessages_, selected);
        if (event && (subjectsChanged || event->kind == GameEventKind::SystemSurveyed
                      || event->kind == GameEventKind::ResearchLevelCompleted))
            displayTurnMessage(selected, false);
        return;
    }

    oldestVisibleReportTurn_.reset();
    hiddenReportsByTurn_.clear();
    const QSignalBlocker listSignals(turnMessagesList_);
    turnMessagesList_->clear();
    std::size_t hidden = 0;
    QListWidgetItem* restore = nullptr;
    for (auto i = turnMessages_.size(); i > 0; --i) {
        const auto* event = &turnMessages_[i - 1];
        if (expired(event->turn)) continue;
        if (!matches_type(*event, type)) continue;
        if (planetFilter != 0 && reportPlanet(*event) != planetFilter) continue;
        const auto eventClass = message_class(*event);
        if (hiddenTurnMessageClasses_.contains(eventClass)) {
            ++hidden;
            if (age) ++hiddenReportsByTurn_[event->turn];
            continue;
        }
        if (age && (!oldestVisibleReportTurn_ || event->turn < *oldestVisibleReportTurn_))
            oldestVisibleReportTurn_ = event->turn;

        // Populate the detached row first. Each setData on an attached item
        // would emit dataChanged and invalidate the view's layout.
        auto* item = new QListWidgetItem(event_subject(*received, *event));
        item->setToolTip(QStringLiteral("<qt>%1</qt>").arg(item->text().toHtmlEscaped()));
        item->setData(kEventIndexRole, QVariant::fromValue<qulonglong>(i - 1));
        item->setData(kEventIdRole, QVariant::fromValue<qulonglong>(event->id));
        item->setData(kStarIdRole, static_cast<quint32>(event->star));
        item->setData(kFleetIdRole, static_cast<quint32>(event->fleet));
        item->setData(kPositionXRole, event->position.x);
        item->setData(kPositionYRole, event->position.y);
        item->setData(kMessageClassRole, eventClass);
        const bool unread = !readTurnMessageIds_.contains(event->id);
        item->setData(kUnreadRole, unread);
        if (event->severity == GameEventSeverity::Warning) item->setForeground(QColor(210, 135, 35));
        else if (event->severity == GameEventSeverity::Critical) item->setForeground(QColor(210, 65, 65));
        auto font = item->font();
        font.setBold(unread);
        item->setFont(font);
        turnMessagesList_->addItem(item);
        if (event->id == selectedId) restore = item;
    }

    if (!restore && turnMessagesList_->count() > 0) restore = turnMessagesList_->item(0);
    if (restore) turnMessagesList_->setCurrentItem(restore);
    displayTurnMessage(restore, false); // Rendering/synchronizing a row is not a read action.

    hiddenTurnMessagesCount_ = hidden;
    updateTurnMessagesSummary();
    if (turnMessageRestoreHiddenButton_) {
        turnMessageRestoreHiddenButton_->setEnabled(!hiddenTurnMessageClasses_.empty());
        turnMessageRestoreHiddenButton_->setText(hiddenTurnMessageClasses_.empty()
            ? "Restore hidden"
            : QString("Restore hidden (%1 types)")
                  .arg(static_cast<qulonglong>(hiddenTurnMessageClasses_.size())));
    }
}

void MainWindow::updateTurnMessagesSummary()
{
    if (!turnMessagesList_ || !turnMessagesSummary_) return;
    std::size_t unread = 0;
    for (int row = 0; row < turnMessagesList_->count(); ++row) {
        if (turnMessagesList_->item(row)->data(kUnreadRole).toBool()) ++unread;
    }
    turnMessagesSummary_->setText(QString("%1 shown of %2 reports • %3 unread%4")
        .arg(turnMessagesList_->count())
        .arg(static_cast<qulonglong>(turnMessages_.size()))
        .arg(static_cast<qulonglong>(unread))
        .arg(hiddenTurnMessagesCount_ > 0
            ? QString(" • %1 hidden by Hide").arg(static_cast<qulonglong>(hiddenTurnMessagesCount_))
            : QString{}));
}

void MainWindow::resetTurnMessages()
{
    turnMessages_.clear();
    readTurnMessageIds_.clear();
    session_->publishMessages(this);
    refreshTurnMessages();
    if (turnMessagesDock_) turnMessagesDock_->hide();
}

} // namespace suns
