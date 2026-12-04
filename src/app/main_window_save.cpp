#include "main_window.hpp"
#include "save_game.hpp"
#include "ship_designer_dialog.hpp"

#include <QAction>
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsScene>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>

#include <algorithm>

namespace suns {

namespace {

std::uint8_t legalWarpForFleet(const GameState& state, FleetId fleetId, std::uint8_t requested)
{
    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [fleetId](const Fleet& candidate) {
        return candidate.id == fleetId;
    });
    if (fleet == state.fleets.end()) return requested;

    if (fleet_max_warp(state, *fleet) == 0) return requested;
    return static_cast<std::uint8_t>(std::clamp<int>(requested, 1, kMaxWarp));
}

bool normalizeLoadedWarpLimits(GameState& state, PlayerOrders& pendingOrders)
{
    bool adjusted = false;

    for (auto& fleet : state.fleets) {
        const auto maxWarp = fleet_max_warp(state, fleet);
        if (maxWarp == 0) continue;

        const auto legal = static_cast<std::uint8_t>(std::clamp<int>(fleet.warp, 1, kMaxWarp));
        if (legal != fleet.warp) {
            fleet.warp = legal;
            adjusted = true;
        }

        for (auto& waypoint : fleet.waypointQueue) {
            const auto waypointWarp = static_cast<std::uint8_t>(std::clamp<int>(waypoint.warp, 1, kMaxWarp));
            if (waypointWarp != waypoint.warp) {
                waypoint.warp = waypointWarp;
                adjusted = true;
            }
        }
    }

    for (auto& order : pendingOrders.orders) {
        auto* move = std::get_if<MoveFleetOrder>(&order);
        if (!move) continue;

        if (move->warp != 0) {
            const auto legal = legalWarpForFleet(state, move->fleet, move->warp);
            if (legal != move->warp) {
                move->warp = legal;
                adjusted = true;
            }
        }

        const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
            return candidate.id == move->fleet;
        });
        const auto maxWarp = fleet == state.fleets.end() ? 0 : fleet_max_warp(state, *fleet);
        if (maxWarp == 0) continue;

        for (auto& waypoint : move->queuedWaypoints) {
            const auto legal = static_cast<std::uint8_t>(std::clamp<int>(waypoint.warp, 1, kMaxWarp));
            if (legal != waypoint.warp) {
                waypoint.warp = legal;
                adjusted = true;
            }
        }
    }

    return adjusted;
}

} // namespace

bool MainWindow::installSaveMenuBootstrap()
{
    // MainWindow's legacy UI builds its menus late in the constructor. Queue
    // this once so File appears after that setup without coupling persistence
    // code to the large visual-layout implementation.
    QTimer::singleShot(0, this, [this] {
        auto* fileMenu = new QMenu("&File", this);
        fileMenu->setObjectName("fileMenu");
        const auto existingMenus = menuBar()->actions();
        menuBar()->insertMenu(existingMenus.empty() ? nullptr : existingMenus.front(), fileMenu);

        auto* campaignAction = fileMenu->addAction("New campaign (races / multiplayer)…");
        campaignAction->setObjectName("newCampaignAction");
        connect(campaignAction, &QAction::triggered, this, &MainWindow::newCampaign);
        auto* raceAction = fileMenu->addAction("Race designer…");
        raceAction->setObjectName("openRaceDesignerAction");
        raceAction->setToolTip("Prepare your race independently and save a .sunsrace file for the campaign host");
        connect(raceAction, &QAction::triggered, this, &MainWindow::openRaceDesigner);
        auto* playerTurnsAction = fileMenu->addAction("Export player turns…");
        playerTurnsAction->setObjectName("exportPlayerTurnsAction");
        connect(playerTurnsAction, &QAction::triggered, this, &MainWindow::exportPlayerTurns);
        fileMenu->addSeparator();
        auto* openAction = fileMenu->addAction("&Open game…");
        openAction->setShortcut(QKeySequence::Open);
        openAction->setToolTip("Open a .suns save game");
        connect(openAction, &QAction::triggered, this, [this] { openGame(); });
#ifdef SUNS_NETWORK_PLAY
        auto* connectAction = fileMenu->addAction("Connect to host…");
        connectAction->setObjectName("connectToNetworkHostAction");
        connect(connectAction, &QAction::triggered, this, &MainWindow::connectToNetworkHost);
#endif

        fileMenu->addSeparator();

        auto* saveAction = fileMenu->addAction("&Save game");
        saveAction->setShortcut(QKeySequence::Save);
        connect(saveAction, &QAction::triggered, this, [this] { saveGame(); });

        auto* saveAsAction = fileMenu->addAction("Save game &as…");
        saveAsAction->setShortcut(QKeySequence::SaveAs);
        connect(saveAsAction, &QAction::triggered, this, [this] { saveGameAs(); });

        fileMenu->addSeparator();

        auto* exportOrdersAction = fileMenu->addAction("&Export pending orders…");
        exportOrdersAction->setObjectName("exportTurnOrdersAction");
        exportOrdersAction->setToolTip("Write this player's current orders to a portable .sunsorders file");
        connect(exportOrdersAction, &QAction::triggered, this, [this] { exportTurnOrders(); });

        auto* importOrdersAction = fileMenu->addAction("&Import pending orders…");
        importOrdersAction->setToolTip("Replace this player's current orders from a matching .sunsorders file");
        connect(importOrdersAction, &QAction::triggered, this, [this] { importTurnOrders(); });

        // Keep the title's turn counter current even when no save operation is
        // performed on that turn.
        connect(endTurnButton_, &QPushButton::clicked, this, [this] {
            QTimer::singleShot(0, this, [this] { updateSaveWindowTitle(); });
        });

        // Successful creation detaches the old file inside newGalaxy(). A
        // refused menu action must keep its save path and document title.

        updateSaveWindowTitle();
    });
    return true;
}

void MainWindow::saveGame()
{
    if (currentSavePath_.isEmpty()) {
        saveGameAs();
        return;
    }
    saveGameToPath(currentSavePath_);
}

void MainWindow::saveGameAs()
{
    QString suggested = currentSavePath_;
    if (suggested.isEmpty()) {
        suggested = QString("suns-turn-%1.suns").arg(static_cast<qulonglong>(state_.turn));
    }

    auto path = QFileDialog::getSaveFileName(
        this,
        "Save Suns! Game",
        suggested,
        "Suns! save games (*.suns);;All files (*)");
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".suns";
    saveGameToPath(path);
}

void MainWindow::openGame()
{
    const auto path = QFileDialog::getOpenFileName(
        this,
        "Open Suns! Game",
        currentSavePath_.isEmpty() ? QString{} : QFileInfo(currentSavePath_).absolutePath(),
        "Suns! games and player turns (*.suns *.sunsturn);;All files (*)");
    if (path.isEmpty()) return;
    loadGameFromPath(path);
}

bool MainWindow::saveGameToPath(const QString& path)
{
    SaveGameData save = campaignSnapshot();
    save.selectedStar = selection_.star;
    save.selectedFleet = selection_.fleet;
    save.showSensorRanges = showSensorRanges_;
    save.strategicMessages = sessionMode_ == SessionMode::Host ? campaignMessages_ : turnMessages_;
    save.readStrategicMessageIds.assign(
        readTurnMessageIds_.begin(), readTurnMessageIds_.end());

    QString error;
    if (!write_save_game_file(path, save, error)) {
        QMessageBox::warning(this, "Save Game Failed", error);
        statusBar()->showMessage("Save failed", 3000);
        return false;
    }

    currentSavePath_ = QFileInfo(path).absoluteFilePath();
    updateSaveWindowTitle();
    statusBar()->showMessage(
        QString("Saved turn %1 to %2")
            .arg(static_cast<qulonglong>(state_.turn))
            .arg(QFileInfo(currentSavePath_).fileName()),
        3000);
    return true;
}

bool MainWindow::loadGameFromPath(const QString& path)
{
    cancelRouteProgramMapTargetPick();
    SaveGameData loaded;
    QString error;
    if (!read_save_game_file(path, loaded, error)) {
        QMessageBox::warning(this, "Open Game Failed", error);
        statusBar()->showMessage("Open game failed", 3000);
        return false;
    }
#ifdef SUNS_NETWORK_PLAY
    if (!leaveNetworkGame()) return false;
#endif
    installGame(std::move(loaded), QFileInfo(path).absoluteFilePath());
    return true;
}

void MainWindow::installGame(SaveGameData loaded, const QString& path)
{
    cancelRouteProgramMapTargetPick();
    auto documentUpdate = session_->beginDocumentUpdate(this);
    if (shipDesigner_) shipDesigner_->close();
    sessionMode_ = loaded.mode;
    empireSetups_.clear();
    playerTokens_ = std::move(loaded.playerTokens);
    inbox_ = std::move(loaded.inbox);
    campaignMessages_ = sessionMode_ == SessionMode::Host ? loaded.strategicMessages : std::vector<GameEvent>{};
    galaxyConfig_ = loaded.galaxyConfig;
    state_ = std::move(loaded.state);
    if (sessionMode_ != SessionMode::PlayerTurn
        && std::all_of(state_.players.begin(), state_.players.end(), [](const Player& player) {
            return player.race.environmentBased;
        })) {
        for (const auto& player : state_.players) {
            const auto preset = player.race.radiationImmune ? RacePreset::Radiotroph
                : player.race.habitableTemperature.minimum == 0 ? RacePreset::Cryophile : RacePreset::Terran;
            empireSetups_.push_back({player.name, preset,
                player.race.improvedFuelEfficiency, player.race.noRamScoopEngines,
                player.race.settlerEngineAccess, player.race.hullAccess,
                player.race.advancedRemoteMining, player.race.basicRemoteMining, player.controller,
                player.race.primaryTrait,
                player.race.factoriesPerTenThousand, player.race.minesPerTenThousand,
                player.race.researchCosts, player.race.populationGrowthRate});
        }
    }
    campaignId_ = loaded.campaignId;
    turnToken_ = loaded.turnToken;
    resetTurnMessages();
    turnMessages_ = std::move(loaded.strategicMessages);
    readTurnMessageIds_ = std::set<std::uint64_t>(
        loaded.readStrategicMessageIds.begin(), loaded.readStrategicMessageIds.end());
    pendingOrders_ = std::move(loaded.pendingOrders);
    historyRangeInitialized_ = false;
    std::erase_if(turnMessages_, [this](const GameEvent& event) {
        return event.recipient != pendingOrders_.player;
    });
    pendingDescriptions_ = std::move(loaded.pendingDescriptions);
    selection_.star = loaded.selectedStar;
    selection_.fleet = loaded.selectedFleet;
    currentDistanceSelectionKind_ = previousDistanceSelectionKind_ = 0;
    currentDistanceSelectionId_ = previousDistanceSelectionId_ = 0;
    if (selection_.star) rememberMapSelection(1, *selection_.star);
    else if (selection_.fleet) rememberMapSelection(2, *selection_.fleet);
    showSensorRanges_ = loaded.showSensorRanges;
    currentSavePath_ = path;

    const bool adjustedLegacyWarp = normalizeLoadedWarpLimits(state_, pendingOrders_);

    warpControlFleetId_.reset();
    logisticsControlFleetId_.reset();

    seedEdit_->setText(QString::number(static_cast<qulonglong>(galaxyConfig_.seed)));
    starCountSpin_->setValue(static_cast<int>(galaxyConfig_.starCount));
    {
        const QSignalBlocker blocker(sensorRangesCheck_);
        sensorRangesCheck_->setChecked(showSensorRanges_);
    }

    scene_->setSceneRect(
        -galaxyConfig_.width / 2.0 - 55.0,
        -galaxyConfig_.height / 2.0 - 55.0,
        galaxyConfig_.width + 110.0,
        galaxyConfig_.height + 110.0);

    documentUpdate.commit();
    emit routeProgramContextChanged(true);
    refreshEmpireHistory();
    refreshShipDesignChoices();
    refreshTurnMessages();
    rebuildScene(false);
    fitGalaxyView();
    updateSaveWindowTitle();

    QString openedMessage = QString("Opened %1 — turn %2, %3 pending order%4")
                                .arg(path.isEmpty() ? QString("network game") : QFileInfo(path).fileName())
                                .arg(static_cast<qulonglong>(state_.turn))
                                .arg(static_cast<qulonglong>(pendingOrders_.orders.size()))
                                .arg(pendingOrders_.orders.size() == 1 ? "" : "s");
    if (loaded.migratedPopulation) openedMessage += " — population converted to people; existing cargo mass preserved";
    if (adjustedLegacyWarp) openedMessage += " — Warp adjusted to current engine limits";
    statusBar()->showMessage(openedMessage, 5000);
}

void MainWindow::exportTurnOrders()
{
    const auto suggested = QString("suns-%1-turn-%2-player-%3.sunsorders")
                               .arg(QString::number(campaignId_, 16))
                               .arg(static_cast<qulonglong>(state_.turn))
                               .arg(static_cast<qulonglong>(pendingOrders_.player));
    auto path = QFileDialog::getSaveFileName(
        this,
        "Export Suns! Pending Orders",
        suggested,
        "Suns! turn orders (*.sunsorders);;All files (*)");
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".sunsorders";

    QString error;
    auto packet = session_->pendingTurnOrders();
    packet.networkOrdersRevision.reset();
    if (!write_turn_order_file(path, packet, error)) {
        QMessageBox::warning(this, "Export Orders Failed", error);
        statusBar()->showMessage("Order export failed", 3000);
        return;
    }

    statusBar()->showMessage(
        QString("Exported %1 order%2 to %3")
            .arg(static_cast<qulonglong>(pendingOrders_.orders.size()))
            .arg(pendingOrders_.orders.size() == 1 ? "" : "s")
            .arg(QFileInfo(path).fileName()),
        5000);
}

void MainWindow::importTurnOrders()
{
    const auto path = QFileDialog::getOpenFileName(
        this,
        "Import Suns! Pending Orders",
        currentSavePath_.isEmpty() ? QString{} : QFileInfo(currentSavePath_).absolutePath(),
        "Suns! turn orders (*.sunsorders);;All files (*)");
    if (path.isEmpty()) return;

    TurnOrderFileData packet;
    QString error;
    if (!read_turn_order_file(path, packet, error)) {
        QMessageBox::warning(this, "Import Orders Failed", error);
        statusBar()->showMessage("Order import failed", 3000);
        return;
    }

    if (sessionMode_ == SessionMode::Host && packet.orders.player != pendingOrders_.player) {
        const auto mismatch = validate_turn_submission(campaignSnapshot(), packet);
        if (!mismatch.isEmpty()) {
            QMessageBox::warning(this, "Orders Do Not Match", mismatch);
            return;
        }
        auto existing = std::find_if(inbox_.begin(), inbox_.end(), [&](const PlayerOrders& orders) {
            return orders.player == packet.orders.player;
        });
        if (existing != inbox_.end()) {
            if (QMessageBox::question(this, "Replace submitted orders?",
                QString("Replace player %1's accepted submission for this turn?").arg(packet.orders.player),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
            *existing = std::move(packet.orders);
        } else inbox_.push_back(std::move(packet.orders));
        updateControls();
        if (!currentSavePath_.isEmpty()) saveGameToPath(currentSavePath_);
        const auto remoteHumans = std::count_if(state_.players.begin(), state_.players.end(), [this](const Player& player) {
            return player.id != pendingOrders_.player && player.controller == PlayerController::Human;
        });
        statusBar()->showMessage(QString("Orders received: %1 / %2 remote humans")
            .arg(qulonglong(inbox_.size())).arg(qulonglong(remoteHumans)), 5000);
        return;
    }

    QString mismatch;
    if (packet.campaignId != campaignId_) mismatch = "These orders belong to a different campaign.";
    else if (packet.turn != state_.turn) {
        mismatch = QString("These orders are for turn %1, but the open game is on turn %2.")
                       .arg(static_cast<qulonglong>(packet.turn))
                       .arg(static_cast<qulonglong>(state_.turn));
    } else if (packet.turnToken != turnToken_) {
        mismatch = "These orders refer to a different state of this turn.";
    } else if (packet.orders.player != pendingOrders_.player) {
        mismatch = QString("These orders belong to player %1, not player %2.")
                       .arg(static_cast<qulonglong>(packet.orders.player))
                       .arg(static_cast<qulonglong>(pendingOrders_.player));
    }
    if (!mismatch.isEmpty()) {
        QMessageBox::warning(this, "Orders Do Not Match", mismatch);
        statusBar()->showMessage("Orders do not match the open game", 4000);
        return;
    }

    if (!pendingOrders_.orders.empty()) {
        const auto choice = QMessageBox::question(
            this,
            "Replace Pending Orders?",
            QString("Replace the %1 pending order%2 currently planned for this turn?")
                .arg(static_cast<qulonglong>(pendingOrders_.orders.size()))
                .arg(pendingOrders_.orders.size() == 1 ? "" : "s"),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (choice != QMessageBox::Yes) return;
    }

#ifdef SUNS_NETWORK_PLAY
    if (session_->networkClient()) session_->setNetworkOrdersRevision(packet.networkOrdersRevision);
#endif
    pendingOrders_ = std::move(packet.orders);
    pendingDescriptions_ = std::move(packet.descriptions);
    rebuildScene();
    statusBar()->showMessage(
        QString("Imported %1 order%2 from %3")
            .arg(static_cast<qulonglong>(pendingOrders_.orders.size()))
            .arg(pendingOrders_.orders.size() == 1 ? "" : "s")
            .arg(QFileInfo(path).fileName()),
        5000);
}

void MainWindow::resetTurnExchangeIdentity() { session_->resetExchangeIdentity(); }
void MainWindow::rotateTurnExchangeToken() { session_->rotateTurnToken(); }

void MainWindow::updateSaveWindowTitle()
{
    session_->publishMetadata(this);
    const auto session = sessionMode_ == SessionMode::Host ? "Host" :
        sessionMode_ == SessionMode::PlayerTurn ? "Player turn" : "Solo";
    if (sessionMode_ != SessionMode::Solo) {
        QString title = session;
#ifdef SUNS_NETWORK_PLAY
        if (session_->networkClient()) title = "Network game";
#endif
        setWindowTitle(QString("Suns! — %1 — Player %2 — Turn %3")
            .arg(title).arg(pendingOrders_.player).arg(qulonglong(state_.turn)));
        return;
    }
    if (currentSavePath_.isEmpty()) {
        setWindowTitle(QString("Suns! — Turn %1").arg(static_cast<qulonglong>(state_.turn)));
        return;
    }

    setWindowTitle(QString("Suns! — %1 — Turn %2")
        .arg(QFileInfo(currentSavePath_).fileName())
        .arg(static_cast<qulonglong>(state_.turn)));
}

} // namespace suns
