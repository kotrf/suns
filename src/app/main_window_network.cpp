#include "main_window.hpp"

#include "network_client.hpp"

#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace suns {
namespace {
QString displayTime(const QDateTime& timestamp)
{
    return timestamp.isValid() ? QLocale().toString(timestamp.toLocalTime(), QLocale::ShortFormat) : QString("—");
}

QLabel* plainLabel(QWidget* parent)
{
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}
}

void MainWindow::setupNetworkControls()
{
    networkStatusButton_ = new QPushButton(statusBar());
    networkStatusButton_->setObjectName("networkStatusButton");
    statusBar()->addPermanentWidget(networkStatusButton_);
    connect(networkStatusButton_, &QPushButton::clicked, this, &MainWindow::showNetworkStatus);
    networkOpenTurnButton_ = new QPushButton(statusBar());
    networkOpenTurnButton_->setObjectName("networkOpenTurnButton");
    statusBar()->addPermanentWidget(networkOpenTurnButton_);
    connect(networkOpenTurnButton_, &QPushButton::clicked, this, [this] { openNetworkTurn(); });
    connect(session_.get(), &GameSession::networkChanged, this, &MainWindow::refreshNetworkControls);
    connect(session_.get(), &GameSession::networkSubmissionFinished, this,
        [this](const QDateTime& receivedAt, const QString& error) {
            if (shuttingDown_) return;
            statusBar()->showMessage(error.isEmpty()
                ? QString("Orders received by host at %1").arg(displayTime(receivedAt))
                : QString("Orders were not confirmed. %1 Your draft is saved.").arg(error), 9000);
        });
    connect(session_.get(), &GameSession::networkDraftFailed, this, [this](const QString& error) {
        if (!shuttingDown_) statusBar()->showMessage(QString("Network draft could not be saved. %1").arg(error), 9000);
    });
    refreshNetworkControls();
}

void MainWindow::connectToNetworkHost()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Connect to host");
    dialog.resize(460, 130);
    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    auto* address = new QLineEdit(&dialog);
    address->setObjectName("networkHostAddress");
    address->setPlaceholderText("https://host.example.com");
    if (const auto* connected = session_->networkClient()) address->setText(connected->address());
    auto* invitation = new QLineEdit(&dialog);
    invitation->setObjectName("networkInvitationCode");
    invitation->setEchoMode(QLineEdit::Password);
    form->addRow("Host address", address);
    form->addRow("Invitation code", invitation);
    layout->addLayout(form);
    auto* feedback = plainLabel(&dialog);
    layout->addWidget(feedback);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto* join = buttons->button(QDialogButtonBox::Ok);
    join->setText("Connect");
    layout->addWidget(buttons);
    auto network = std::make_unique<NetworkClient>();
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto error = network->connectToHost(address->text(), invitation->text());
        feedback->setText(error.isEmpty() ? QString("Connecting and downloading your turn…") : error);
        join->setEnabled(!error.isEmpty());
    });
    connect(network.get(), &NetworkClient::changed, &dialog, [&] {
        if (network->availableTurn()) dialog.accept();
        else if (!network->error().isEmpty()) {
            feedback->setText(network->error());
            join->setEnabled(true);
        }
    });
    if (dialog.exec() != QDialog::Accepted) return;
    network->disconnect(&dialog);
    openNetworkTurn(std::move(network));
}

void MainWindow::refreshNetworkControls()
{
    if (shuttingDown_ || !networkStatusButton_) return;
    const auto* network = session_->networkClient();
    const auto* status = network && network->status() ? &*network->status() : nullptr;
    const auto* turn = network ? network->availableTurn() : nullptr;
    networkStatusButton_->setVisible(status != nullptr);
    networkOpenTurnButton_->setVisible(turn != nullptr);
    bool canSubmit = true;
    if (status) {
        const auto received = std::count_if(status->players.begin(), status->players.end(), [](const auto& player) {
            return player.receivedAt.isValid();
        });
        const auto notice = network->error().isEmpty() ? status->notice : network->error();
        auto label = QString("Year %1 · %2/%3 submitted")
            .arg(qulonglong(status->year)).arg(received).arg(status->players.size());
        if (!notice.isEmpty()) label += " · Details";
        networkStatusButton_->setText(label);
        networkStatusButton_->setToolTip(notice);
        if (turn) {
            const auto year = turn->save.state.turn;
            networkOpenTurnButton_->setText(year == state_.turn
                ? QString("Open host orders") : QString("Open year %1").arg(qulonglong(year)));
            networkOpenTurnButton_->setEnabled(!network->submitting());
        }
        endTurnButton_->setText(network->submitting() ? "Submitting orders…" : "Submit orders");
        endTurnButton_->setToolTip("Send the current plan to the host. An empty submission passes the year.");
        canSubmit = !network->submitting() && status->acceptingOrders && status->year == state_.turn
            && status->campaign == campaignId_ && status->player == pendingOrders_.player;
    }
    endTurnButton_->setEnabled(canSubmit);
    if (auto* action = findChild<QAction*>("endTurnAction")) {
        action->setText(endTurnButton_->text());
        action->setEnabled(canSubmit);
    }
}

void MainWindow::showNetworkStatus()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Network game");
    dialog.resize(500, 290);
    auto* layout = new QVBoxLayout(&dialog);
    auto* summary = plainLabel(&dialog);
    layout->addWidget(summary);
    auto* table = new QTableWidget(&dialog);
    table->setObjectName("networkReadinessTable");
    table->setColumnCount(3);
    table->setHorizontalHeaderLabels({"Player", "Orders", "Received"});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto* refresh = buttons->addButton("Refresh", QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(refresh, &QPushButton::clicked, &dialog, [this] {
        if (auto* network = session_->networkClient()) network->refresh();
    });
    layout->addWidget(buttons);
    const auto update = [&] {
        const auto* network = session_->networkClient();
        if (!network || !network->status()) { dialog.reject(); return; }
        const auto& status = *network->status();
        auto heading = QString("Year %1 · Last calculated %2")
            .arg(qulonglong(status.year)).arg(displayTime(status.resolvedAt));
        const auto notice = network->error().isEmpty() ? status.notice : network->error();
        if (!notice.isEmpty()) heading += "\n" + notice;
        summary->setText(heading);
        table->setRowCount(int(status.players.size()));
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto& player = status.players[std::size_t(row)];
            const auto name = player.id == status.player ? player.name + " (you)" : player.name;
            table->setItem(row, 0, new QTableWidgetItem(name));
            table->setItem(row, 1, new QTableWidgetItem(player.receivedAt.isValid() ? "Submitted" : "Waiting"));
            table->setItem(row, 2, new QTableWidgetItem(displayTime(player.receivedAt)));
        }
    };
    connect(session_.get(), &GameSession::networkChanged, &dialog, update);
    update();
    if (session_->networkClient()) dialog.exec();
}

bool MainWindow::preserveNetworkDraft()
{
    QString error;
    if (session_->saveNetworkDraft(error)) return true;
    QMessageBox::warning(this, "Save network draft", error + "\n\nChoose a location for the order draft.");
    const auto path = QFileDialog::getSaveFileName(this, "Save network draft",
        QString("network-year-%1.sunsorders").arg(qulonglong(state_.turn)), "Suns! turn orders (*.sunsorders)");
    if (path.isEmpty()) return false;
    if (!write_turn_order_file(path, session_->pendingTurnOrders(), error)) {
        QMessageBox::warning(this, "Save network draft failed", error);
        return false;
    }
    session_->networkDraftDirty_ = false;
    return true;
}

bool MainWindow::leaveNetworkGame()
{
    if (!session_->networkClient()) return true;
    if (!preserveNetworkDraft()) return false;
    session_->setNetworkClient(nullptr);
    return true;
}

void MainWindow::openNetworkTurn(std::unique_ptr<NetworkClient> joining)
{
    auto* network = joining ? joining.get() : session_->networkClient();
    if (!network || !network->availableTurn() || network->submitting() || !preserveNetworkDraft()
        || (!joining && network != session_->networkClient())) return;
    const auto* offered = network->availableTurn();
    if (!offered) return;
    const auto& saved = offered->save;
    const bool samePlayer = sessionMode_ == SessionMode::PlayerTurn && saved.campaignId == campaignId_
        && saved.pendingOrders.player == pendingOrders_.player;
    const bool reload = !joining && samePlayer && saved.state.turn == state_.turn;
    QString warning;
    if (!session_->lockNetworkDraft(saved, warning)) {
        statusBar()->showMessage(warning, 9000);
        return;
    }
    if (reload) {
        // Open host orders explicitly replaces this year's local draft.
        const TurnOrderFileData draft{saved.campaignId, saved.state.turn, saved.turnToken,
            saved.pendingOrders, saved.pendingDescriptions, offered->ordersRevision};
        if (!session_->writeNetworkDraft(draft, warning)) {
            statusBar()->showMessage(QString("Could not load the host orders. %1").arg(warning), 9000);
            return;
        }
    }
    auto received = network->openAvailableTurn();
    if (!received) return;
    if (joining) session_->setNetworkClient(std::move(joining));
    auto& next = received->save;
    if (samePlayer) {
        if (selection_.star && find_star(next.state, *selection_.star)) next.selectedStar = selection_.star;
        if (selection_.fleet && std::any_of(next.state.fleets.begin(), next.state.fleets.end(),
            [this](const auto& fleet) { return fleet.id == *selection_.fleet; })) next.selectedFleet = selection_.fleet;
        next.showSensorRanges = showSensorRanges_;
        next.readStrategicMessageIds.assign(readTurnMessageIds_.begin(), readTurnMessageIds_.end());
    }
    std::optional<std::uint32_t> baseRevision = received->ordersRevision;
    if (!reload) warning = session_->restoreNetworkDraft(next, baseRevision);
    session_->setNetworkOrdersRevision(baseRevision);
    installGame(std::move(next), {});
    if (!warning.isEmpty()) statusBar()->showMessage(QString("Could not restore local draft. %1").arg(warning), 9000);
}

void MainWindow::submitNetworkOrders()
{
    auto* network = session_->networkClient();
    if (!network) return;
    auto baseRevision = session_->networkOrdersRevision_.value_or(0);
    if (const auto& status = network->status(); status && status->acceptingOrders && status->year == state_.turn
        && status->campaign == campaignId_ && status->player == pendingOrders_.player
        && status->ordersRevision != baseRevision) {
        const auto hostRevision = status->ordersRevision;
        const auto document = session_->documentGeneration();
        QMessageBox conflict(QMessageBox::Warning, "Orders changed on host",
            QString("The host has accepted revision %1 for this year. Load the host orders to replace your local draft, "
                "or submit your draft to replace that revision on the host.").arg(hostRevision), QMessageBox::Cancel, this);
        auto* load = conflict.addButton("Load host orders", QMessageBox::ActionRole);
        load->setObjectName("loadHostOrders");
        auto* replace = conflict.addButton("Replace host orders", QMessageBox::DestructiveRole);
        replace->setObjectName("replaceHostOrders");
        conflict.setDefaultButton(QMessageBox::Cancel);
        conflict.exec();
        if (network != session_->networkClient() || document != session_->documentGeneration()) return;
        if (conflict.clickedButton() == load) {
            network->reloadTurn();
            statusBar()->showMessage("Downloading host orders…", 5000);
            return;
        }
        if (conflict.clickedButton() != replace) return;
        // The host can advance while the confirmation dialog is open.
        // Confirm only the revision actually shown in the dialog.
        baseRevision = hostRevision;
    }
    QString error;
    if (session_->saveNetworkDraft(error, true)) error = session_->submitNetworkDraft(baseRevision);
    else error = QString("Could not save your draft before submitting. %1").arg(error);
    if (!error.isEmpty()) statusBar()->showMessage(error, 9000);
}

} // namespace suns
