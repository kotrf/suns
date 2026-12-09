#include "main_window.hpp"
#include "ship_designer_dialog.hpp"
#include "suns/scanners.hpp"
#include "suns/mining.hpp"
#include "suns/equipment.hpp"
#include "remote_receiver_fixture.hpp"

#include <QApplication>
#include <QPushButton>
#include <QComboBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QListWidget>
#include <QLabel>
#include <QMimeData>
#include <QKeyEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QToolButton>
#include <QTreeWidget>

#include <algorithm>
#include <cassert>

namespace suns {
struct MainWindowTestAccess {
    static void setup(MainWindow& window)
    {
        window.state_ = generate_campaign(GalaxyConfig{}, {{"Research", RacePreset::Terran}});
        window.pendingOrders_ = {1, {}};
        window.pendingDescriptions_.clear();
        window.installResearch();
        window.refreshResearchPanel();
    }
    static void receiverResearch(MainWindow& window, std::uint8_t allocation, bool active = true,
        bool queueReceiver = true)
    {
        window.state_ = make_demo_game();
        auto& colony = window.state_.planets.front();
        colony.population=6000; colony.industry=0; colony.habitability=0;
        colony.radar = PlanetaryRadarLevel::None;
        colony.minerals = {100, 100, 100};
        colony.productionQueue.clear();
        window.state_.players.front().technology.researchAllocationPercent = allocation;
        window.state_.players.front().technology.researchActive = active;
        set_survey_level(window.state_, 1, colony.star, SurveyLevel::DeepSurvey, window.state_.turn);
        window.pendingOrders_ = {1, {}};
        window.pendingDescriptions_.clear();
        if (queueReceiver) window.pendingOrders_.orders.emplace_back(
            QueueProductionBatchOrder{colony.id, ProductionKind::LocalRadar});
        window.pendingOrders_.orders.emplace_back(QueueProductionOrder{colony.id, ProductionKind::Factory});
        window.refreshResearchPanel();
    }
    static GameState resolveResearch(const MainWindow& window)
    {
        return TurnProcessor{}.process(window.state_, {window.pendingOrders_});
    }
    static void loadResearch(MainWindow& window, const GameState& state)
    {
        window.state_ = state;
        window.pendingOrders_ = {1, {}};
        window.pendingDescriptions_.clear();
        window.refreshResearchPanel();
    }
    static GameState plannedLevels(MainWindow& window)
    {
        window.state_ = make_demo_game();
        auto& tech = window.state_.players.front().technology;
        tech.levels.fill(1);
        tech.levels[static_cast<std::size_t>(ResearchField::Energy)] = 3;
        tech.levels[static_cast<std::size_t>(ResearchField::Propulsion)] = 4;
        tech.focus = ResearchField::Energy;
        tech.researchActive = true;
        tech.researchAllocationPercent = 100;
        tech.progress[static_cast<std::size_t>(ResearchField::Energy)] = research_level_cost(window.state_, 1, ResearchField::Energy, 4) - 1;
        tech.queuedFocuses = {ResearchField::Propulsion, ResearchField::Energy};
        window.pendingOrders_ = {1, {}};
        window.pendingDescriptions_.clear();
        window.rebuildScene();
        return window.state_;
    }
    static void removeResearch(MainWindow& window) { window.removeSelectedResearchPlanItem(); }
    static void moveResearch(MainWindow& window) { window.moveSelectedResearchPlanItem(-1); }
};
} // namespace suns

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    using namespace suns;
    MainWindow window;
    MainWindowTestAccess::setup(window);
    {
        MainWindow levelsWindow;
        levelsWindow.installResearch();
        levelsWindow.findChild<QDialog*>("researchDialog")->show();
        const auto initial = MainWindowTestAccess::plannedLevels(levelsWindow);
        auto* fields = levelsWindow.findChild<QComboBox*>("researchAddCombo");
        auto* add = levelsWindow.findChild<QPushButton*>("researchAddButton");
        auto* queue = levelsWindow.findChild<QTreeWidget*>("researchPlanTree");
        const auto energy = fields->findData(int(ResearchField::Energy));
        fields->setCurrentIndex(energy);
        // Current L3, two Energy steps already planned: append reaches L6.
        assert(fields->currentText().contains("L3") && fields->currentText().contains("L6"));
        add->click();
        assert(queue->topLevelItem(3)->text(2) == "L5 → L6");
        assert(fields->currentText().contains("L7"));
        MainWindowTestAccess::removeResearch(levelsWindow);
        assert(queue->topLevelItemCount() == 3 && fields->currentText().contains("L6"));
        queue->setCurrentItem(queue->topLevelItem(1));
        MainWindowTestAccess::moveResearch(levelsWindow);
        assert(queue->topLevelItem(0)->text(1) == "Propulsion");
        assert(fields->currentData().toInt() == int(ResearchField::Energy) && fields->currentText().contains("L6"));
        // A physical research completion changes the current level while the
        // next append still accounts for the remaining Energy step.
        const auto completed = TurnProcessor{}.process(initial, {});
        assert(completed.players.front().technology.levels[0] == 4);
        MainWindowTestAccess::loadResearch(levelsWindow, completed);
        assert(fields->currentText().contains("L4") && fields->currentText().contains("L6"));
        MainWindowTestAccess::loadResearch(levelsWindow, initial);
        assert(fields->currentText().contains("L3") && fields->currentText().contains("L6"));
        auto capped = completed;
        capped.players.front().technology.levels[0] = 255;
        capped.players.front().technology.researchActive = false;
        capped.players.front().technology.queuedFocuses.clear();
        MainWindowTestAccess::loadResearch(levelsWindow, capped);
        assert(!add->isEnabled());
        add->click();
        assert(queue->topLevelItemCount() == 0);
        fields->setCurrentIndex(fields->findData(int(ResearchField::Propulsion)));
        assert(add->isEnabled());
    }
    auto* catalog = window.findChild<QTreeWidget*>("technologyCatalog");
    auto* plan = window.findChild<QTreeWidget*>("researchPlanTree");
    assert(catalog && plan);
    const auto find = [catalog](const QString& name) {
        for (int row = 0; row < catalog->topLevelItemCount(); ++row)
            if (catalog->topLevelItem(row)->text(0) == name) return catalog->topLevelItem(row);
        return static_cast<QTreeWidgetItem*>(nullptr);
    };
    auto* scoop = find("Sub-Galactic Fuel Scoop");
    auto* mizer = find("Fuel Mizer");
    assert(scoop && mizer && scoop->text(1).contains("Energy 2") && scoop->text(1).contains("Propulsion 8"));
    assert(mizer->text(2) == "Race restriction");
    assert(find("Rhino Scanner") && find("Rhino Scanner")->text(2) == "Available");
    assert(find("Ferret Scanner") && find("Ferret Scanner")->text(1).contains("Biology 2"));
    assert(find("Chameleon Scanner")->text(2) == "Race restriction");
    assert(!find("Compact Scanner (legacy)"));
    assert(!find("Remote Mining (legacy)"));
    assert(find("Robo-Mini-Miner") && find("Robo-Mini-Miner")->text(1).contains("Electronics 1"));
    assert(find("Robo-Midget Miner")->text(2) == "Race restriction");
    const auto count = plan->topLevelItemCount();
    catalog->itemDoubleClicked(mizer, 0);
    assert(plan->topLevelItemCount() == count);
    catalog->itemDoubleClicked(find("Robo-Midget Miner"), 0);
    assert(plan->topLevelItemCount() == count);
    catalog->itemDoubleClicked(find("Robo-Miner"), 0);
    int miningConstruction = 0, miningElectronics = 0;
    for (int row = 0; row < plan->topLevelItemCount(); ++row) {
        const auto field = static_cast<ResearchField>(plan->topLevelItem(row)->data(0, Qt::UserRole).toInt());
        miningConstruction += field == ResearchField::Construction;
        miningElectronics += field == ResearchField::Electronics;
    }
    assert(miningConstruction == 4 && miningElectronics == 1); // Starting Electronics 1 is already known.
    scoop = find("Sub-Galactic Fuel Scoop"); // The catalog rebuilds after adding research.
    catalog->itemDoubleClicked(scoop, 0);
    int energy = 0, propulsion = 0;
    for (int row = 0; row < plan->topLevelItemCount(); ++row) {
        const auto field = static_cast<ResearchField>(plan->topLevelItem(row)->data(0, Qt::UserRole).toInt());
        energy += field == ResearchField::Energy;
        propulsion += field == ResearchField::Propulsion;
    }
    assert(energy == 2 && propulsion == 8);
    const auto after = plan->topLevelItemCount();
    scoop = find("Sub-Galactic Fuel Scoop");
    catalog->itemDoubleClicked(scoop, 0);
    assert(plan->topLevelItemCount() == after);
    auto* dreadnought = find("Dreadnought");
    auto* morph = find("Mini Morph");
    assert(dreadnought && morph && morph->text(2) == "Acquisition required");
    catalog->itemDoubleClicked(dreadnought, 0);
    catalog->itemDoubleClicked(morph, 0);
    assert(plan->topLevelItemCount() == after);
    auto* nubian = find("Nubian");
    assert(nubian && nubian->text(1) == "Construction 26");
    catalog->itemDoubleClicked(nubian, 0);
    int construction = 0;
    for (int row = 0; row < plan->topLevelItemCount(); ++row)
        construction += plan->topLevelItem(row)->data(0, Qt::UserRole).toInt() == int(ResearchField::Construction);
    assert(construction == 26);
    const auto withNubian = plan->topLevelItemCount();
    catalog->itemDoubleClicked(find("Nubian"), 0);
    assert(plan->topLevelItemCount() == withNubian);

    // Pending receiver construction reserves one point even at 100% science.
    // Compare the displayed guarantee with actual End Turn, not the UI helper.
    MainWindowTestAccess::receiverResearch(window, 100);
    auto* summary = window.findChild<QLabel*>("researchSummary");
    assert(summary && summary->text().contains("Guaranteed RP next turn: 5,"));
    assert(MainWindowTestAccess::resolveResearch(window).players.front().technology.progress[3] == 5);
    MainWindowTestAccess::receiverResearch(window, 50);
    assert(summary->text().contains("Guaranteed RP next turn: 3,"));
    assert(MainWindowTestAccess::resolveResearch(window).players.front().technology.progress[3] == 3);
    MainWindowTestAccess::receiverResearch(window, 100, true, false);
    assert(summary->text().contains("Guaranteed RP next turn: 6,"));
    assert(MainWindowTestAccess::resolveResearch(window).players.front().technology.progress[3] == 6);
    MainWindowTestAccess::receiverResearch(window, 100, false);
    assert(summary->text().contains("Research is paused"));
    assert(MainWindowTestAccess::resolveResearch(window).players.front().technology.progress[3] == 0);

    auto remote = test::remote_receiver_fixture();
    // The HQ contributes six RP; the remote colony contributes five.
    MainWindowTestAccess::loadResearch(window, remote);
    assert(summary->text().contains("Guaranteed RP next turn: 11,"));
    remote = TurnProcessor{}.process(remote, {});
    assert(remote.planets[1].radar == PlanetaryRadarLevel::Local);
    MainWindowTestAccess::loadResearch(window, remote);
    assert(summary->text().contains("Guaranteed RP next turn: 11,"));
    test::deliver_receiver_report(remote);
    MainWindowTestAccess::loadResearch(window, remote);
    assert(summary->text().contains("Guaranteed RP next turn: 12,"));

    auto state = generate_campaign(GalaxyConfig{}, {{"Designer", RacePreset::Terran, true}});
    state.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Propulsion)] = 20;
    state.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Energy)] = 5;
    ShipDesignerDialog designer(state, 1);
    auto* components = designer.findChild<QListWidget*>("shipComponentCatalog");
    assert(components && designer.draft().components.front() == ShipComponentType::QuickJump5);
    const auto initialDraft = designer.draft();
    assert(std::find(initialDraft.components.begin(), initialDraft.components.end(), ShipComponentType::RhinoScanner)
        != initialDraft.components.end());
    int scanners = 0;
    int engines = 0;
    int robots = 0;
    for (int row = 0; row < components->count(); ++row) {
        const auto component = static_cast<ShipComponentType>(components->item(row)->data(Qt::UserRole).toInt());
        assert(!legacy_propulsion_component(component));
        assert(!legacy_scanner_component(component));
        assert(component != ShipComponentType::RemoteMiningModule);
        if (mining_technology(component)) {
            ++robots;
            assert(components->item(row)->toolTip().contains("planet's surface"));
        }
        if (scanner_technology(component)) {
            ++scanners;
            assert(components->item(row)->toolTip().contains("penetrating"));
        }
        engines += component_spec(component).kind == ShipComponentKind::Engine;
    }
    assert(engines == 15 && scanners == 17 && robots == 6);
    auto* initialHulls = designer.findChild<QComboBox*>("shipHullCatalog");
    assert(initialHulls && initialHulls->count() == 34);
    auto* hullModel = qobject_cast<QStandardItemModel*>(initialHulls->model());
    assert(hullModel && !hullModel->item(initialHulls->findData(int(ShipHullType::Battleship)))->isEnabled());
    assert(initialHulls->findData(int(ShipHullType::Scout)) < 0);
    designer.show();
    QApplication::processEvents();
    auto* target = designer.findChild<QToolButton*>("shipSlot_100");
    assert(target);
    QMimeData mime;
    mime.setData("application/x-suns-ship-component",
        QByteArray::number(static_cast<int>(ShipComponentType::GalaxyScoop)) + ":0");
    QDragEnterEvent enter(target->rect().center(), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(target, &enter);
    assert(enter.isAccepted());
    QDropEvent drop(QPointF(target->rect().center()), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(target, &drop);
    assert(drop.isAccepted());
    assert(designer.draft().components.front() == ShipComponentType::GalaxyScoop);

    auto* preview = designer.findChild<QLabel*>("shipDesignPreview");
    assert(preview && preview->text().contains("collects 1 mg/ly"));
    assert(preview->text().contains("Fuel efficiency applies in flight"));
    state.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Construction)] = 13;
    state.players.front().race.hullAccess = HullAccess::InnerStrength;
    ShipDesignerDialog heavyDesigner(state, 1);
    auto* hulls = heavyDesigner.findChild<QComboBox*>("shipHullCatalog");
    assert(hulls);
    const auto superFreighter = hulls->findData(static_cast<int>(ShipHullType::SuperFreighter));
    assert(superFreighter >= 0);
    hulls->setCurrentIndex(superFreighter);
    heavyDesigner.show();
    QApplication::processEvents();
    auto* bank = heavyDesigner.findChild<QToolButton*>("shipSlot_100");
    assert(bank);
    QDragEnterEvent bankEnter(bank->rect().center(), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bank, &bankEnter);
    QDropEvent bankDrop(QPointF(bank->rect().center()), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bank, &bankDrop);
    assert(bankDrop.isAccepted());
    const auto engineDraft = heavyDesigner.draft();
    assert(std::count(engineDraft.components.begin(), engineDraft.components.end(), ShipComponentType::GalaxyScoop) == 3);
    preview = heavyDesigner.findChild<QLabel*>("shipDesignPreview");
    assert(preview && preview->text().contains("collects 3 mg/ly"));

    state.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Electronics)] = 5;
    ShipDesignerDialog bankDesigner(state, 1);
    auto* bankHulls = bankDesigner.findChild<QComboBox*>("shipHullCatalog");
    bankHulls->setCurrentIndex(bankHulls->findData(int(ShipHullType::Frigate)));
    bankDesigner.show(); QApplication::processEvents();
    const auto fit = [&](ShipComponentType component, int slot, int source = 0) {
        auto* cell = bankDesigner.findChild<QToolButton*>(QString("shipSlot_%1").arg(slot));
        assert(cell);
        QMimeData payload;
        payload.setData("application/x-suns-ship-component", QByteArray::number(int(component)) + ":" + QByteArray::number(source));
        const auto action = source ? Qt::MoveAction : Qt::CopyAction;
        QDragEnterEvent enter(cell->rect().center(), action, &payload, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(cell, &enter);
        QDropEvent drop(QPointF(cell->rect().center()), action, &payload, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(cell, &drop);
        assert(drop.isAccepted());
    };
    const auto remove = [&](int slot) {
        auto* cell = bankDesigner.findChild<QToolButton*>(QString("shipSlot_%1").arg(slot));
        assert(cell);
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
        QApplication::sendEvent(cell, &event);
    };
    const auto fitted = [&](ShipSlotId slot) -> std::optional<ShipComponentType> {
        const auto draft = bankDesigner.draft();
        const auto placed = std::find_if(draft.placements.begin(), draft.placements.end(),
            [slot](const auto& placement) { return placement.slot == slot; });
        return placed == draft.placements.end() ? std::nullopt : std::optional{placed->component};
    };
    const auto fitSelected = [&](ShipComponentType type, ShipSlotId slot) {
        auto* catalog = bankDesigner.findChild<QListWidget*>("shipComponentCatalog");
        QListWidgetItem* item = nullptr;
        for (int row = 0; row < catalog->count(); ++row)
            if (catalog->item(row)->data(Qt::UserRole).toInt() == int(type)) item = catalog->item(row);
        assert(item && item->data(Qt::UserRole + 1).toBool());
        catalog->setCurrentItem(item);
        bankDesigner.findChild<QToolButton*>(QString("shipSlot_%1").arg(slot))->click();
        auto* button = bankDesigner.findChild<QPushButton*>("fitSelectedComponent");
        assert(button && button->isEnabled());
        button->click();
    };
    fit(ShipComponentType::MoleScanner, 200);
    assert(fitted(200) == ShipComponentType::MoleScanner && !fitted(201));
    fit(ShipComponentType::RhinoScanner, 201);
    assert(fitted(200) == ShipComponentType::MoleScanner && fitted(201) == ShipComponentType::RhinoScanner);
    fitSelected(ShipComponentType::StarsFuelTank, 202);
    assert(fitted(202) == ShipComponentType::StarsFuelTank && !fitted(203) && !fitted(204));
    fitSelected(ShipComponentType::StarsCargoPod, 203);
    fit(ShipComponentType::Laser, 204);
    assert(fitted(202) == ShipComponentType::StarsFuelTank && fitted(203) == ShipComponentType::StarsCargoPod
        && fitted(204) == ShipComponentType::Laser);
    fit(ShipComponentType::StarsCargoPod, 202, 203);
    assert(fitted(202) == ShipComponentType::StarsCargoPod && fitted(203) == ShipComponentType::StarsFuelTank
        && fitted(204) == ShipComponentType::Laser);
    remove(203);
    assert(!fitted(203) && fitted(202) == ShipComponentType::StarsCargoPod && fitted(204) == ShipComponentType::Laser);
    fit(ShipComponentType::Laser, 203, 204);
    assert(fitted(203) == ShipComponentType::Laser && !fitted(204));
    fit(ShipComponentType::StarsFuelTank, 202);
    assert(fitted(202) == ShipComponentType::StarsFuelTank && fitted(203) == ShipComponentType::Laser && !fitted(204));
    const auto placementsBefore = bankDesigner.draft().placements;
    fit(ShipComponentType::StarsCargoPod, 205); // Shield/armor bank rejects a cargo pod.
    assert(bankDesigner.draft().placements == placementsBefore);
    const auto bankDraft = bankDesigner.draft();
    assert(ship_design_valid({42, 1, bankDraft.name, bankDraft.hull, bankDraft.components, bankDraft.placements}));
    if (qEnvironmentVariableIsSet("SUNS_HULL_SCREENSHOTS"))
        assert(bankDesigner.grab().save("/tmp/suns-frigate-designer.png"));

    state.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Construction)] = 26;
    ShipDesignerDialog nubianDesigner(state, 1);
    auto* nubianHulls = nubianDesigner.findChild<QComboBox*>("shipHullCatalog");
    nubianHulls->setCurrentIndex(nubianHulls->findData(int(ShipHullType::Nubian)));
    nubianDesigner.show(); QApplication::processEvents();
    auto* scroll = nubianDesigner.findChild<QScrollArea*>("shipHullSlotScroll");
    auto* lastCell = nubianDesigner.findChild<QToolButton*>("shipSlot_235");
    assert(scroll && lastCell && scroll->verticalScrollBar()->maximum() > 0);
    scroll->ensureWidgetVisible(lastCell); QApplication::processEvents();
    assert(scroll->viewport()->rect().contains(lastCell->mapTo(scroll->viewport(), lastCell->rect().center())));
    const auto nubianDraft = nubianDesigner.draft();
    assert(ship_design_valid({43, 1, nubianDraft.name, nubianDraft.hull, nubianDraft.components, nubianDraft.placements}));
    if (qEnvironmentVariableIsSet("SUNS_HULL_SCREENSHOTS"))
        assert(nubianDesigner.grab().save("/tmp/suns-nubian-designer.png"));
    auto miningState = generate_campaign({}, {{"Mining designer"}});
    miningState.players.front().technology.levels[std::size_t(ResearchField::Construction)] = 2;
    ShipDesignerDialog miningDesigner(miningState, 1);
    auto* miningHulls = miningDesigner.findChild<QComboBox*>("shipHullCatalog");
    miningHulls->setCurrentIndex(miningHulls->findData(int(ShipHullType::MiniMiner)));
    miningDesigner.show(); QApplication::processEvents();
    const auto miningHull = hull_spec(ShipHullType::MiniMiner);
    const auto miningCell = std::find_if(miningHull.fittingSlots.begin(), miningHull.fittingSlots.end(),
        [](const auto& slot) { return slot.category == ShipSlotCategory::Mining; });
    assert(miningCell != miningHull.fittingSlots.end());
    auto* cell = miningDesigner.findChild<QToolButton*>(QString("shipSlot_%1").arg(miningCell->id));
    assert(cell);
    const auto dropRobot = [&](ShipComponentType component) {
        QMimeData payload;
        payload.setData("application/x-suns-ship-component", QByteArray::number(int(component)) + ":0");
        QDragEnterEvent enter(cell->rect().center(), Qt::CopyAction, &payload, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(cell, &enter);
        QDropEvent drop(QPointF(cell->rect().center()), Qt::CopyAction, &payload, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(cell, &drop);
    };
    const auto emptyMiner = miningDesigner.draft().components;
    dropRobot(ShipComponentType::RoboSuperMiner);
    assert(miningDesigner.draft().components == emptyMiner);
    dropRobot(ShipComponentType::RoboMidgetMiner); // No ARM access.
    assert(miningDesigner.draft().components == emptyMiner);
    dropRobot(ShipComponentType::RemoteMiningModule); // Legacy prototype cannot bypass new progression.
    assert(miningDesigner.draft().components == emptyMiner);
    dropRobot(ShipComponentType::RoboMiniMiner);
    const auto miningDraft = miningDesigner.draft();
    assert(std::count(miningDraft.components.begin(), miningDraft.components.end(), ShipComponentType::RoboMiniMiner) == 1);
    preview = miningDesigner.findChild<QLabel*>("shipDesignPreview");
    assert(preview && preview->text().contains("Remote mining 4 kt/mineral/year"));
    assert(ship_design_valid({42, 1, miningDraft.name, miningDraft.hull, miningDraft.components, miningDraft.placements}));
    auto fittingState = generate_campaign({}, {{"Equipment designer"}});
    fittingState.players.front().technology.levels.fill(26);
    ShipDesignerDialog fittingDesigner(fittingState, 1);
    auto* equipmentCatalog = fittingDesigner.findChild<QListWidget*>("shipComponentCatalog");
    auto* search = fittingDesigner.findChild<QLineEdit*>("shipComponentSearch");
    auto* category = fittingDesigner.findChild<QComboBox*>("shipComponentCategory");
    auto* fits = fittingDesigner.findChild<QCheckBox*>("shipComponentFitsHull");
    auto* equipmentHulls = fittingDesigner.findChild<QComboBox*>("shipHullCatalog");
    auto* equipmentDetails = fittingDesigner.findChild<QLabel*>("shipComponentDetails");
    assert(equipmentCatalog && search && category && fits && equipmentHulls && equipmentDetails);
    equipmentHulls->setCurrentIndex(equipmentHulls->findData(int(ShipHullType::Battleship)));
    fittingDesigner.show();
    QApplication::processEvents();
    const auto fitHull = hull_spec(ShipHullType::Battleship);
    const auto dropEquipment = [&](ShipComponentType type, ShipSlotCategory slotCategory) {
        const auto bank = std::find_if(fitHull.fittingSlots.begin(), fitHull.fittingSlots.end(), [&](const auto& s) { return s.category == slotCategory; });
        assert(bank != fitHull.fittingSlots.end());
        auto* target = fittingDesigner.findChild<QToolButton*>(QString("shipSlot_%1").arg(bank->id));
        assert(target);
        QMimeData payload;
        payload.setData("application/x-suns-ship-component", QByteArray::number(int(type)) + ":0");
        QDragEnterEvent enter(target->rect().center(), Qt::CopyAction, &payload, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &enter);
        QDropEvent drop(QPointF(target->rect().center()), Qt::CopyAction, &payload, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &drop);
    };
    dropEquipment(ShipComponentType::Laser, ShipSlotCategory::Weapon);
    dropEquipment(ShipComponentType::MoleSkinShield, ShipSlotCategory::Shield);
    dropEquipment(ShipComponentType::Tritanium, ShipSlotCategory::Armor);
    auto equipmentDraft = fittingDesigner.draft();
    assert(std::count(equipmentDraft.components.begin(), equipmentDraft.components.end(), ShipComponentType::Laser) == 1);
    assert(std::count(equipmentDraft.components.begin(), equipmentDraft.components.end(), ShipComponentType::MoleSkinShield) == 1);
    assert(std::count(equipmentDraft.components.begin(), equipmentDraft.components.end(), ShipComponentType::Tritanium) == 1);
    assert(ship_design_valid({99, 1, equipmentDraft.name, equipmentDraft.hull, equipmentDraft.components, equipmentDraft.placements}));
    preview = fittingDesigner.findChild<QLabel*>("shipDesignPreview");
    assert(preview && preview->text().contains("2050 dp") && preview->text().contains("25 dp"));
    dropEquipment(ShipComponentType::Tritanium, ShipSlotCategory::Weapon);
    assert(fittingDesigner.draft().components == equipmentDraft.components);
    dropEquipment(ShipComponentType::LangstonShell, ShipSlotCategory::Shield); // No acquisition.
    assert(fittingDesigner.draft().components == equipmentDraft.components);
    const auto visibleRows = [&] {
        int count = 0;
        for (int row = 0; row < equipmentCatalog->count(); ++row) count += !equipmentCatalog->item(row)->isHidden();
        return count;
    };
    search->setText("Laser");
    assert(visibleRows() == 2);
    assert(equipmentDetails->text().contains("Active in automatic space combat"));
    search->clear();
    category->setCurrentIndex(category->findData(int(ShipComponentKind::Bomb)));
    assert(visibleRows() == 15);
    fits->setChecked(true);
    assert(visibleRows() == 0); // Battleship cannot mount bombs.
    equipmentHulls->setCurrentIndex(equipmentHulls->findData(int(ShipHullType::B52Bomber)));
    assert(visibleRows() == 15);
    fits->setChecked(false);
    category->setCurrentIndex(0);
    search->setText("Superlatanium");
    assert(visibleRows() == 1);
    assert(equipmentCatalog->currentItem()->data(Qt::UserRole).toInt() == int(ShipComponentType::Superlatanium));
    if (qEnvironmentVariableIsSet("SUNS_EQUIPMENT_SCREENSHOT")) {
        search->clear();
        category->setCurrentIndex(category->findData(int(ShipComponentKind::BeamWeapon)));
        equipmentHulls->setCurrentIndex(equipmentHulls->findData(int(ShipHullType::Battleship)));
        dropEquipment(ShipComponentType::Laser, ShipSlotCategory::Weapon);
        dropEquipment(ShipComponentType::MoleSkinShield, ShipSlotCategory::Shield);
        dropEquipment(ShipComponentType::Tritanium, ShipSlotCategory::Armor);
        fittingDesigner.resize(1100, 850);
        QApplication::processEvents();
        assert(fittingDesigner.grab().save(qEnvironmentVariable("SUNS_EQUIPMENT_SCREENSHOT")));
    }
    return 0;
}
