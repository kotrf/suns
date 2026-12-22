#include "main_window.hpp"
#include "ship_designer_dialog.hpp"
#include "drag_enter_fixture.hpp"
#include <QComboBox>
#include <QDialog>
#include <QTableWidget>
#include "suns/stations.hpp"
#include "suns/planetary_recovery.hpp"
#include "suns/production.hpp"
#include <QSpinBox>
#include <QCheckBox>
#include <QEventLoop>
#include <QTimer>
#include "suns/campaign.hpp"
#include <QDropEvent>
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QTemporaryDir>
#include <QToolButton>

#include <QApplication>
#include <QPushButton>
#include <QShortcut>
#include <QTreeWidget>
#include <cassert>

namespace suns {
struct MainWindowTestAccess {
    static void install(MainWindow& w)
    {
        w.state_ = make_demo_game();
        w.state_.players.front().technology.researchAllocationPercent = 100;
        w.state_.planets.front().productionQueue = {{ProductionKind::Factory, 2, 0}};
        set_survey_level(w.state_,1,1,SurveyLevel::DeepSurvey,w.state_.turn);
        w.pendingOrders_ = {1, {QueueProductionOrder{1, ProductionKind::Mine}}};
        w.pendingDescriptions_ = {"Build mine"};
        w.selection_.star = w.state_.planets.front().star;
        w.rebuildScene();
        w.refreshProductionQueue();
    }
    static void advance(MainWindow& w)
    {
        w.endTurn();
        w.selection_.star = w.state_.planets.front().star;
        w.rebuildScene();
        w.refreshProductionQueue();
    }
    static const Planet& colony(const MainWindow& w) { return w.state_.planets.front(); }
    static void moveUp(MainWindow& w) { w.moveSelectedProductionItem(-1); }
    static void dockFixture(MainWindow& w)
    {
        w.state_.orbitalStations.clear();
        w.state_.planets.front().productionQueue = {{ProductionKind::OrbitalStation, 3, 0}};
        set_survey_level(w.state_,1,1,SurveyLevel::DeepSurvey,w.state_.turn);
        w.rebuildScene();
        w.refreshProductionQueue();
    }
    static void planFreshDesign(MainWindow& w)
    {
        w.state_ = make_demo_game();
        w.state_.planets.front().population=6000; w.state_.planets.front().industry=0; w.state_.planets.front().habitability=0;
        set_survey_level(w.state_,1,1,SurveyLevel::DeepSurvey,w.state_.turn);
        w.pendingOrders_ = {1, {}};
        w.pendingDescriptions_.clear();
        w.selection_.star = w.state_.planets.front().star;
        w.appendPendingOrder(CreateShipDesignOrder{
            "Immediate Scout",
            ShipHullType::Scout,
            {ShipComponentType::FusionDrive, ShipComponentType::LongRangeScanner},
        }, "Save ship design Immediate Scout");
        w.refreshShipDesignChoices();
        w.shipDesignCombo_->setCurrentIndex(w.shipDesignCombo_->findData(w.state_.nextShipDesignId));
        w.updateControls();
    }
    static void queueDesign(MainWindow& w) { assert(w.buildShipButton_->isEnabled()); w.queueShipDesign(); w.refreshProductionQueue(); }
    static const PlayerOrders& orders(const MainWindow& w) { return w.pendingOrders_; }
    static void dockMassLimit(MainWindow& w)
    {
        w.state_ = make_demo_game();
        w.state_.players.front().technology.levels.fill(20);
        ShipDesign exact{90, 1, "Dock cruiser", ShipHullType::Cruiser,
            {ShipComponentType::TransGalacticDrive, ShipComponentType::TransGalacticDrive,
                ShipComponentType::Tritanium}};
        auto heavy = exact;
        heavy.id = 91;
        heavy.name = "Heavy cruiser";
        heavy.components.push_back(ShipComponentType::MoleSkinShield);
        assert(ship_design_mass(exact) == 200 && ship_design_mass(heavy) == 201);
        w.state_.shipDesigns.push_back(exact);
        w.state_.shipDesigns.push_back(heavy);
        w.state_.nextShipDesignId = 92;
        w.pendingOrders_ = {1, {}};
        w.pendingDescriptions_.clear();
        w.selection_.star = w.state_.planets.front().star;
        w.rebuildScene();
        w.refreshShipDesignChoices();
        auto* limit = w.findChild<QLabel*>("shipyardMassLimit");
        assert(limit);
        w.shipDesignCombo_->setCurrentIndex(w.shipDesignCombo_->findData(heavy.id));
        assert(!w.buildShipButton_->isEnabled() && !limit->isHidden());
        assert(limit->text().contains("201 kt") && limit->text().contains("200 kt"));
        w.buildShipButton_->click();
        w.queueShipDesign();
        assert(w.pendingOrders_.orders.empty());
        w.shipDesignCombo_->setCurrentIndex(w.shipDesignCombo_->findData(exact.id));
        assert(w.buildShipButton_->isEnabled() && limit->isHidden());
        w.buildShipButton_->click();
        w.buildShipButton_->click();
        assert(w.pendingOrders_.orders.size() == 2);
        assert(std::get<QueueShipDesignOrder>(w.pendingOrders_.orders.front()).design == exact.id);
        w.state_.orbitalStations.front().hull = OrbitalStationHullType::Starbase;
        ++w.state_.turn;
        set_survey_level(w.state_, 1, w.state_.planets.front().star, SurveyLevel::DeepSurvey, w.state_.turn);
        w.rebuildScene();
        w.shipDesignCombo_->setCurrentIndex(w.shipDesignCombo_->findData(heavy.id));
        assert(w.buildShipButton_->isEnabled() && limit->isHidden());
    }
    static void terraformingFixture(MainWindow& w)
    {
        w.state_ = make_demo_game();
        w.state_.players.front().race = race_preset(RacePreset::Terran);
        w.state_.players.front().technology.levels.fill(1);
        w.state_.players.front().technology.researchActive = false;
        w.state_.planets.front().environment = {24, 50, 20};
        w.state_.planets.front().industry = 36;
        w.state_.planets.front().minerals = {1000, 1000, 1000};
        set_survey_level(w.state_,1,1,SurveyLevel::DeepSurvey,w.state_.turn);
        w.pendingOrders_ = {1, {}};
        w.pendingDescriptions_.clear();
        w.selection_.star = w.state_.planets.front().star;
        w.rebuildScene();
        w.refreshProductionQueue();
    }
    static void stationFixture(MainWindow& w)
    {
        w.state_=make_demo_game(); w.state_.players.front().technology.levels.fill(1);
        w.state_.planets.front().productionQueue.clear();
        set_survey_level(w.state_,1,1,SurveyLevel::DeepSurvey,w.state_.turn);
        w.pendingOrders_={1,{}}; w.pendingDescriptions_.clear();
        w.selection_.star=w.state_.planets.front().star; w.rebuildScene(); w.refreshProductionQueue();
    }
    static void recoveryFixture(MainWindow& w)
    {
        w.state_=make_demo_game(); w.state_.players.front().technology.researchActive=false;
        auto& p=w.state_.planets.front(); p.productionQueue.clear(); p.industry=12;
        p.warDamage={3,2,1,0,1,1};
        set_survey_level(w.state_,1,p.star,SurveyLevel::DeepSurvey,w.state_.turn);
        w.pendingOrders_={1,{}}; w.pendingDescriptions_.clear();
        w.selection_.star=p.star; w.rebuildScene(); w.refreshProductionQueue();
    }
    static void contaminationFixture(MainWindow& w, bool orbitalAssistance = false)
    {
        recoveryFixture(w); auto& p=w.state_.planets.front(); p.warDamage.contamination=22;
        if (orbitalAssistance)
            w.state_.players.front().technology.levels[std::size_t(ResearchField::Construction)] = kOrbitalRecoveryConstructionLevel;
        w.rebuildScene();
        w.refreshProductionQueue();
    }
    static void recoveryAfterStationWork(MainWindow& w, bool addsShipyard)
    {
        contaminationFixture(w, true);
        auto& colony = w.state_.planets.front();
        colony.population = 4 * kPopulationPerProductionUnit;
        colony.industry = 0;
        const auto refit = addsShipyard ? OrbitalStationId{} : w.state_.orbitalStations.front().id;
        if (addsShipyard) w.state_.orbitalStations.clear();
        assert(queue_station_construction(w.state_, colony.owner, {
            colony.id, {.loadout = {.shipyard = addsShipyard}, .refitStation = refit}}));
        colony.productionQueue.front().remainingCost = 1;
        set_survey_level(w.state_, colony.owner, colony.star, SurveyLevel::DeepSurvey, w.state_.turn);
        w.rebuildScene();
        w.refreshProductionQueue();
    }
    static QString assistedRecoverySummary(MainWindow& w)
    {
        contaminationFixture(w, true);
        auto& colony = w.state_.planets.front();
        colony.productionQueue = {{ProductionKind::CleanupContamination, 6}};
        set_survey_level(w.state_, colony.owner, colony.star, SurveyLevel::DeepSurvey, w.state_.turn);
        w.rebuildScene();
        w.refreshProductionQueue();
        return w.selectedPlanetPanelSummary();
    }
    static void stationDesigner(MainWindow& w) { w.openStationDesigner(); }
    static const GameState& state(const MainWindow& w) { return w.state_; }
    static void saveTemplate(MainWindow& w) {
        w.appendPendingOrder(SetProductionTemplateOrder{{"Development",
            {{ProductionKind::Factory, kFactoryCost, 0, ProductionAutomation::Annual, 3}}}}, "Save development template");
        w.refreshProductionQueue();
    }
    static bool canQueueDock(const MainWindow& w) { return w.buildOrbitalDockButton_->isEnabled(); }
    static bool save(MainWindow& w, const QString& path) { return w.saveGameToPath(path); }
    static bool load(MainWindow& w, const QString& path) { return w.loadGameFromPath(path); }
    static void research(MainWindow& w) { w.queueResearchAllocation(50); }
    static void skippedDefenseTemplate(MainWindow& w, bool atLimit)
    {
        w.state_ = make_demo_game();
        auto& player = w.state_.players.front();
        player.technology.researchActive = false;
        player.technology.levels[std::size_t(ResearchField::Energy)] = atLimit ? 1 : 0;
        const ProductionTemplate value{"Review defenses", {
            {ProductionKind::ColonyDefense, production_cost(ProductionKind::ColonyDefense), 0,
                ProductionAutomation::None, 100},
            {ProductionKind::Factory, kFactoryCost}}};
        assert(production_template_valid(value));
        player.productionTemplates = {value};
        auto& planet = w.state_.planets.front();
        planet.population = 6 * kPopulationPerProductionUnit;
        planet.industry = 0;
        planet.mines = 0;
        planet.minerals = {1000, 1000, 1000};
        planet.defenses = atLimit ? kMaximumColonyDefenses : 0;
        planet.productionQueue.clear();
        assert(colony_output(w.state_, planet) == 6);
        set_survey_level(w.state_, player.id, planet.star, SurveyLevel::DeepSurvey, w.state_.turn);
        w.pendingOrders_ = {player.id, {ApplyProductionTemplateOrder{planet.id, value.name}}};
        w.pendingDescriptions_ = {"Apply review template"};
        w.selection_.star = planet.star;
        w.rebuildScene();
        w.refreshProductionQueue();
    }
    static void selectOtherWorld(MainWindow& w) {
        w.selectWorkspaceObject(1, w.state_.planets.back().star);
        w.queueMapSelectionRebuild();
    }
};
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    {
        suns::MainWindow dock;
        dock.installUiPolish();
        dock.installProductionQueue();
        dock.installPanelLayoutFixes();
        suns::MainWindowTestAccess::dockMassLimit(dock);
    }
    suns::MainWindow window;
    window.installUiPolish();
    window.installProductionQueue();
    suns::MainWindowTestAccess::install(window);
    for (const bool atLimit : {false, true}) {
        suns::MainWindowTestAccess::skippedDefenseTemplate(window, atLimit);
        auto* queue = window.findChild<QTreeWidget*>("productionQueueTree");
        assert(queue && queue->topLevelItemCount() == 2);
        assert(!queue->topLevelItem(0)->text(3).startsWith("~Turn "));
        const auto nextTurn = suns::MainWindowTestAccess::state(window).turn + 2;
        assert(queue->topLevelItem(1)->text(1) == "Basic factory");
        assert(queue->topLevelItem(1)->text(3) == QString("~Turn %1 (+2)").arg(qulonglong(nextTurn)));
    }
    suns::MainWindowTestAccess::install(window);
    for (const bool stateChangesWhileHeld : {false, true}) {
        // A real user can hold Add across a panel update. Disabling the button
        // between press and release cancels that click, unlike button->click().
        auto* kind = window.findChild<QComboBox*>("productionBatchKind");
        auto* add = window.findChild<QPushButton*>("productionBatchAdd");
        assert(kind && add);
        kind->setCurrentIndex(kind->findText("Basic mines"));
        const auto before = suns::MainWindowTestAccess::orders(window).orders.size();
        const QPointF local(add->rect().center());
        const QPointF global(add->mapToGlobal(local.toPoint()));
        QMouseEvent press(QEvent::MouseButtonPress, local, global,
            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(add, &press);
        assert(add->isDown());
        if (stateChangesWhileHeld) suns::MainWindowTestAccess::research(window);
        QEventLoop idle;
        QTimer::singleShot(350, &idle, &QEventLoop::quit);
        idle.exec();
        QMouseEvent release(QEvent::MouseButtonRelease, local, global,
            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(add, &release);
        assert(suns::MainWindowTestAccess::orders(window).orders.size()
            == before + 1 + (stateChangesWhileHeld ? 1 : 0));
        const auto& batch = std::get<suns::QueueProductionBatchOrder>(
            suns::MainWindowTestAccess::orders(window).orders.back());
        assert(batch.kind == suns::ProductionKind::Mine && batch.quantity == 10);
        suns::MainWindowTestAccess::install(window);
    }
    {
        auto* tree = window.findChild<QTreeWidget*>("productionQueueTree");
        auto* kind = window.findChild<QComboBox*>("productionBatchKind");
        auto* amount = window.findChild<QSpinBox*>("productionBatchQuantity");
        auto* add = window.findChild<QPushButton*>("productionBatchAdd");
        assert(tree && kind && amount && add);
        const QPersistentModelIndex first(tree->model()->index(0, 0));
        kind->setCurrentIndex(kind->findText("Basic factories"));
        amount->setValue(17);
        // Editing a draft and idling must preserve the existing queue model,
        // its selection and scroll context rather than rebuilding it.
        QEventLoop idle;
        QTimer::singleShot(350, &idle, &QEventLoop::quit);
        idle.exec();
        assert(first.isValid());
        QTemporaryDir dir;
        assert(dir.isValid());
        const auto path = dir.filePath("production.suns");
        assert(suns::MainWindowTestAccess::save(window, path));
        add->click();
        assert(tree->topLevelItemCount() == 3);
        assert(tree->topLevelItem(2)->text(1) == "Basic factory ×17");
        const auto oldEta = tree->topLevelItem(0)->text(3);
        suns::MainWindowTestAccess::research(window);
        assert(tree->topLevelItem(0)->text(3) != oldEta);
        assert(suns::MainWindowTestAccess::load(window, path));
        assert(tree->topLevelItemCount() == 2); // same turn/IDs, older orders
        assert(tree->topLevelItem(0)->text(3) == oldEta);
        suns::MainWindowTestAccess::selectOtherWorld(window);
        QApplication::processEvents();
        assert(tree->topLevelItemCount() == 0 && !add->isEnabled());
        suns::MainWindowTestAccess::install(window);
    }
    auto* tree = window.findChild<QTreeWidget*>("productionQueueTree");
    auto* remove = window.findChild<QPushButton*>("productionRemoveButton");
    assert(tree && remove && tree->topLevelItemCount() == 2);
    tree->setCurrentItem(tree->topLevelItem(1));
    suns::MainWindowTestAccess::moveUp(window);
    assert(tree->topLevelItem(0)->text(1) == "Basic mine");
    remove->click(); // newly queued and reordered mine
    assert(tree->topLevelItemCount() == 1 && tree->topLevelItem(0)->text(1) == "Basic factory");
    suns::MainWindowTestAccess::advance(window);
    assert(suns::MainWindowTestAccess::colony(window).productionQueue.size() == 1);
    auto* shortcut = tree->findChild<QShortcut*>();
    assert(shortcut && shortcut->key() == QKeySequence(Qt::Key_Delete));
    assert(shortcut->context() == Qt::WidgetWithChildrenShortcut);
    assert(QMetaObject::invokeMethod(shortcut, "activated", Qt::DirectConnection));
    assert(tree->topLevelItemCount() == 0 && !remove->isEnabled());
    suns::MainWindowTestAccess::advance(window);
    assert(suns::MainWindowTestAccess::colony(window).productionQueue.empty());
    suns::MainWindowTestAccess::dockFixture(window);
    assert(suns::MainWindowTestAccess::canQueueDock(window)); // Existing stations remain manageable.
    remove->click();
    assert(suns::MainWindowTestAccess::canQueueDock(window));

    {
        suns::MainWindowTestAccess::stationFixture(window);
        QTimer::singleShot(0, [&] {
            auto* dialog=window.findChild<QDialog*>("stationDesignerDialog"); assert(dialog);
            auto* hull=dialog->findChild<QComboBox*>("stationHull");
            auto* table=dialog->findChild<QTableWidget*>("stationFittingTable");
            auto* queue=dialog->findChild<QPushButton*>("queueStationFit");
            auto* preview=dialog->findChild<QLabel*>("stationFitPreview");
            assert(hull && table && queue && preview && table->rowCount()==6 && queue->isEnabled());
            hull->setCurrentIndex(hull->findData(int(suns::OrbitalStationHullType::Starbase)));
            assert(table->rowCount()==16 && !queue->isEnabled());
            hull->setCurrentIndex(hull->findData(int(suns::OrbitalStationHullType::OrbitalDock)));
            auto* weapon=qobject_cast<QComboBox*>(table->cellWidget(0,1)); assert(weapon);
            assert(weapon->findData(int(suns::ShipComponentType::FuelMizer))<0);
            const int laser=weapon->findData(int(suns::ShipComponentType::Laser)); assert(laser>=0);
            weapon->setCurrentIndex(laser);
            assert(queue->isEnabled() && preview->text().contains("Cost"));
            dialog->grab().save("/tmp/station-designer.png");
            queue->click();
        });
        suns::MainWindowTestAccess::stationDesigner(window);
        const auto& orders=suns::MainWindowTestAccess::orders(window).orders;
        assert(orders.size()==1);
        const auto& fit=std::get<suns::QueueStationOrder>(orders.front());
        assert(fit.construction.refitStation==1 && fit.construction.loadout.components==std::vector<suns::ShipComponentType>{suns::ShipComponentType::Laser});
        assert(tree->topLevelItemCount()==1 && tree->topLevelItem(0)->text(1).contains("Refit"));
        auto* kind=window.findChild<QComboBox*>("productionBatchKind"); assert(kind);
        assert(kind->findData(int(suns::ProductionKind::ColonyDefense))>=0);
        kind->setCurrentIndex(kind->findText("Colony defenses"));
        auto* add=window.findChild<QPushButton*>("productionBatchAdd"); assert(add && add->isEnabled());
        add->click(); assert(tree->topLevelItemCount()==2);
        tree->setCurrentItem(tree->topLevelItem(0)); remove->click();
        assert(tree->topLevelItemCount()==1 && tree->topLevelItem(0)->text(1).contains("defense"));

    }

    {
        suns::ShipDesignerDialog designer(suns::make_demo_game(), 1);
        auto* catalog = designer.findChild<QListWidget*>("shipComponentCatalog");
        auto* details = designer.findChild<QLabel*>("shipComponentDetails");
        assert(catalog && details);
        assert(details->text().contains("W8:"));
        assert(details->text().contains("Minerals (kt)"));
        for (int row = 0; row < catalog->count(); ++row) {
            const auto component = static_cast<suns::ShipComponentType>(catalog->item(row)->data(Qt::UserRole).toInt());
            if (component == suns::ShipComponentType::PenetratingScanner) {
                catalog->setCurrentRow(row);
                assert(details->text().contains("Penetrating: surveys planets"));
                assert(details->text().contains("Locked — requires Electronics 3"));
                auto* fit = designer.findChild<QPushButton*>("fitSelectedComponent");
                assert(fit && !fit->isEnabled());
            }
        }
    }

    {
        // Exercise an actual press/release on a fitted cell. QToolButton::click()
        // skips the mouse handlers that run in the user's designer.
        suns::ShipDesignerDialog designer(suns::make_demo_game(), 1);
        auto* hull = designer.findChild<QComboBox*>("shipHullCatalog");
        assert(hull);
        hull->setCurrentIndex(hull->findData(static_cast<int>(suns::ShipHullType::Utility)));
        designer.show();
        QApplication::processEvents();
        auto* first = designer.findChild<QToolButton*>("shipSlot_100");
        auto* second = designer.findChild<QToolButton*>("shipSlot_101");
        auto* remove = designer.findChild<QPushButton*>("removeSelectedComponent");
        assert(first && second && remove);
        const auto mouseClick = [](QToolButton* button) {
            const QPointF local(button->rect().center());
            const QPointF global(button->mapToGlobal(local.toPoint()));
            QMouseEvent press(QEvent::MouseButtonPress, local, global,
                Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(button, &press);
            QMouseEvent release(QEvent::MouseButtonRelease, local, global,
                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(button, &release);
        };
        mouseClick(second);
        assert(second->isChecked() && !first->isChecked() && remove->isEnabled());
        mouseClick(second);
        assert(second->isChecked());
        mouseClick(first);
        assert(first->isChecked() && !second->isChecked());

        // A drop must not destroy either button while Qt is finishing QDrag::exec().
        auto* source = designer.findChild<QToolButton*>("shipSlot_200");
        auto* target = designer.findChild<QToolButton*>("shipSlot_201");
        assert(source && target && !source->text().contains("Empty") && target->text().contains("Empty"));
        const QPointer<QToolButton> sourceGuard(source);
        const QPointer<QToolButton> targetGuard(target);
        QMimeData mime;
        mime.setData("application/x-suns-ship-component",
            QByteArray::number(static_cast<int>(suns::ShipComponentType::LongRangeScanner)) + ":200");
        auto enter = editor_test::dragEnter(target->rect().center(), Qt::MoveAction, &mime);
        QApplication::sendEvent(target, &enter);
        assert(enter.isAccepted());
        QDropEvent drop(QPointF(target->rect().center()), Qt::MoveAction, &mime,
            Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &drop);
        assert(drop.isAccepted());
        assert(sourceGuard && targetGuard);
        assert(designer.findChild<QToolButton*>("shipSlot_200") == source);
        assert(designer.findChild<QToolButton*>("shipSlot_201") == target);
        assert(source->text().contains("Empty"));
        assert(!target->text().contains("Empty"));
        assert(designer.draft().placements.size() == 3);
        assert(designer.draft().placements.back().slot == 201);
    }

    {
        auto state = suns::make_demo_game();
        const suns::ShipDesign archived{
            state.nextShipDesignId++, 1, "Archive", suns::ShipHullType::Scout,
            {suns::ShipComponentType::FusionDrive, suns::ShipComponentType::FuelTank,
                suns::ShipComponentType::LongRangeScanner},
            {{100, suns::ShipComponentType::FusionDrive},
                {200, suns::ShipComponentType::FuelTank},
                {201, suns::ShipComponentType::LongRangeScanner}},
        };
        state.shipDesigns.push_back(archived);
        auto foreign = archived;
        foreign.id = state.nextShipDesignId++;
        foreign.owner = 2;
        foreign.name = "Hidden design";
        state.shipDesigns.push_back(foreign);
        suns::ShipDesignerDialog designer(state, 1);
        auto* source = designer.findChild<QComboBox*>("shipDesignTemplate");
        assert(source && source->findData(archived.id) >= 0);
        assert(source->findData(foreign.id) < 0);
        source->setCurrentIndex(source->findData(archived.id));
        const auto draft = designer.draft();
        assert(draft.name == "Archive Gen2");
        assert(draft.hull == archived.hull);
        assert(draft.components == archived.components);
        assert(draft.placements == archived.placements);
        assert(state.shipDesigns[state.shipDesigns.size() - 2].name == "Archive");
    }

    suns::MainWindowTestAccess::planFreshDesign(window);
    assert(suns::MainWindowTestAccess::orders(window).orders.size() == 1);
    suns::MainWindowTestAccess::queueDesign(window);
    assert(tree->topLevelItemCount() == 1);
    assert(tree->topLevelItem(0)->text(1) == "Immediate Scout");
    assert(tree->topLevelItem(0)->text(3).startsWith("~Turn "));
    assert(tree->headerItem()->text(3).contains("Approx."));
    auto* minerals = window.findChild<QLabel*>("productionMineralDetails");
    assert(minerals && minerals->text().contains("I 6.0 / B 4.0 / G 5.0 kt"));
    const auto& queued = std::get<suns::QueueShipDesignOrder>(suns::MainWindowTestAccess::orders(window).orders.back());
    assert(queued.design == 0 && queued.pendingDesignName == "Immediate Scout");
    suns::MainWindowTestAccess::advance(window);
    assert(suns::MainWindowTestAccess::colony(window).productionQueue.size() == 1);
    assert(tree->topLevelItem(0)->text(1) == "Immediate Scout");

    suns::MainWindowTestAccess::terraformingFixture(window);
    auto* kind = window.findChild<QComboBox*>("productionBatchKind");
    auto* quantity = window.findChild<QSpinBox*>("productionBatchQuantity");
    auto* add = window.findChild<QPushButton*>("productionBatchAdd");
    auto* templateName = window.findChild<QComboBox*>("productionTemplateName");
    auto* applyTemplate = window.findChild<QPushButton*>("productionTemplateApply");
    auto* editTemplates = window.findChild<QPushButton*>("productionTemplateEdit");
    assert(kind && quantity && add && templateName && applyTemplate && editTemplates);
    kind->setCurrentIndex(kind->findText("Auto factories ↻")); quantity->setValue(3); add->click();
    assert(tree->topLevelItemCount() == 1 && tree->topLevelItem(0)->text(1).contains("↻ Basic factory") && tree->topLevelItem(0)->text(2) == "≤3/yr");
    assert(tree->topLevelItem(0)->font(1).italic());
    assert(tree->topLevelItem(0)->text(3) == "Annual rule");
    kind->setCurrentIndex(kind->findText("Basic mines")); quantity->setValue(2); add->click();
    assert(tree->topLevelItemCount() == 2 && tree->topLevelItem(1)->text(1).contains("×2"));
    suns::MainWindowTestAccess::saveTemplate(window);
    templateName->setCurrentIndex(templateName->findText("Development"));
    assert(applyTemplate->isEnabled()); applyTemplate->click();
    assert(tree->topLevelItemCount() == 2 && tree->topLevelItem(0)->text(1).contains("mine",Qt::CaseInsensitive));
    suns::MainWindowTestAccess::advance(window);
    const auto& developed = suns::MainWindowTestAccess::colony(window);
    assert(developed.mines == 2 && developed.industry == 39);
    assert(developed.productionQueue.size() == 1);
    assert(!suns::MainWindowTestAccess::state(window).players.front().productionTemplates.front().defaultForNewColonies);
    kind->setCurrentIndex(kind->findText("Terraform")); quantity->setValue(1);
    assert(add->isEnabled()); add->click();
    assert(tree->topLevelItemCount() == 2 && tree->topLevelItem(1)->text(1) == "Terraforming");
    assert(tree->topLevelItem(1)->text(3) == QString::fromUtf8("—"));
    if (const auto path = qEnvironmentVariable("SUNS_TERRAFORM_SCREENSHOT"); !path.isEmpty()) {
        window.installPanelLayoutFixes();
        window.resize(1400, 900); window.show();
        QEventLoop loop; QTimer::singleShot(220, &loop, &QEventLoop::quit); loop.exec();
        assert(window.grab().save(path));
    }
    suns::MainWindowTestAccess::advance(window);
    assert(suns::MainWindowTestAccess::colony(window).environment.temperature == 25);
    assert(suns::MainWindowTestAccess::colony(window).naturalEnvironment->temperature == 24);
    suns::MainWindowTestAccess::recoveryFixture(window);
    kind->setCurrentIndex(kind->findData(int(suns::ProductionKind::ReconstructFactory)));
    assert(add->isEnabled() && quantity->maximum()==2);
    quantity->setValue(2); add->click();
    assert(tree->topLevelItemCount()==1 && tree->topLevelItem(0)->text(1).contains("Reconstruct factory"));
    assert(tree->topLevelItem(0)->text(3) == QString::fromUtf8("—") && !add->isEnabled());
    assert(tree->topLevelItem(0)->toolTip(1).contains("4 production"));
    const auto count=suns::MainWindowTestAccess::orders(window).orders.size(); add->click();
    assert(suns::MainWindowTestAccess::orders(window).orders.size()==count);
    kind->setCurrentIndex(kind->findData(int(suns::ProductionKind::ReconstructMine)));
    assert(add->isEnabled() && quantity->maximum()==2); quantity->setValue(2); add->click();
    assert(tree->topLevelItemCount()==2 && !add->isEnabled());
    suns::MainWindowTestAccess::advance(window);
    const auto& repaired=suns::MainWindowTestAccess::colony(window);
    assert(repaired.industry==14 && repaired.mines==2 && repaired.productionQueue.empty());
    assert(repaired.warDamage.factoriesReconstructed==3 && repaired.warDamage.minesReconstructed==2);
    assert(!add->isEnabled());

    suns::MainWindowTestAccess::contaminationFixture(window);
    kind->setCurrentIndex(kind->findData(int(suns::ProductionKind::CleanupContamination)));
    assert(add->isEnabled() && quantity->maximum()==3);
    quantity->setValue(2); add->click();
    assert(tree->topLevelItemCount()==1 && tree->topLevelItem(0)->text(1).contains("Contamination cleanup"));
    assert(tree->topLevelItem(0)->toolTip(1).contains("Natural") || tree->topLevelItem(0)->toolTip(1).contains("Decay"));
    assert(quantity->maximum()==1); add->click(); assert(!add->isEnabled());
    suns::MainWindowTestAccess::advance(window);
    assert(suns::MainWindowTestAccess::colony(window).warDamage.contamination==0);
    assert(suns::MainWindowTestAccess::colony(window).productionQueue.empty() && !add->isEnabled());

    suns::MainWindowTestAccess::contaminationFixture(window, true);
    kind->setCurrentIndex(kind->findData(int(suns::ProductionKind::CleanupContamination)));
    assert(add->isEnabled() && add->toolTip().contains("3 resources"));
    quantity->setValue(2);
    add->click();
    const auto* assisted = tree->topLevelItem(0);
    assert(assisted && assisted->text(2) == "6" && assisted->text(3) == QString::fromUtf8("—"));
    assert(assisted->toolTip(1).contains("orbital shipyard doubles recovery work"));

    for (const bool addsShipyard : {false, true}) {
        suns::MainWindowTestAccess::recoveryAfterStationWork(window, addsShipyard);
        kind->setCurrentIndex(kind->findData(int(suns::ProductionKind::CleanupContamination)));
        const auto price = QString::number(addsShipyard ? 3 : 6);
        assert(tree->topLevelItemCount() == 1 && add->isEnabled());
        assert(add->toolTip().contains(price + " resources"));
        quantity->setValue(1);
        add->click();
        assert(tree->topLevelItemCount() == 2 && tree->topLevelItem(1)->text(2) == price);
        suns::MainWindowTestAccess::advance(window);
        const auto& colony = suns::MainWindowTestAccess::colony(window);
        assert(colony.warDamage.contamination == (addsShipyard ? 10 : 20));
        if (addsShipyard) assert(colony.productionQueue.empty());
        else assert(colony.productionQueue.size() == 1 && colony.productionQueue.front().remainingCost == 3);
    }

    const auto summary = suns::MainWindowTestAccess::assistedRecoverySummary(window);
    assert(tree->topLevelItem(0) && tree->topLevelItem(0)->text(2) == "3");
    assert(summary.contains("Contamination cleanup — 3 production remaining"));
}
