#include "suns/orbital_habitats.hpp"
#include "main_window.hpp"
#include "suns/campaign.hpp"
#include "suns/production.hpp"
#include "suns/science_samples.hpp"
#include "suns/exotic_materials.hpp"
#include "suns/equipment.hpp"
#include "suns/hulls.hpp"
#include "suns/scanners.hpp"
#include "suns/mining.hpp"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <QShowEvent>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QStringList>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <limits>
#include <iterator>
#include <functional>

namespace suns {

namespace {

class ResearchDialog final : public QDialog {
public:
    ResearchDialog(QWidget* parent, Qt::WindowFlags flags, std::function<void()> refresh)
        : QDialog(parent, flags), refresh_(std::move(refresh)) {}

protected:
    void showEvent(QShowEvent* event) override
    {
        QDialog::showEvent(event);
        // Automatic workspace updates may leave a hidden tool untouched.
        // Refresh every show path, including direct window/layout restoration.
        refresh_();
    }

private:
    std::function<void()> refresh_;
};

constexpr std::array<ResearchField, kResearchFieldCount> kResearchFields = {
    ResearchField::Energy,
    ResearchField::Propulsion,
    ResearchField::Construction,
    ResearchField::Electronics,
    ResearchField::Biology,
    ResearchField::Weapons,
};

QString fieldName(ResearchField field)
{
    return QString::fromStdString(research_field_name(field));
}

} // namespace

void MainWindow::installResearch()
{
    if (researchDialog_) return;

    researchDialog_ = new ResearchDialog(this, Qt::Window | Qt::WindowTitleHint
        | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint,
        [this] { refreshResearchPanel(false); });
    researchDialog_->setObjectName("researchDialog");
    researchDialog_->setWindowTitle("Suns! — Empire Research");
    researchDialog_->setModal(false);
    researchDialog_->resize(900, 750);
    auto* windowLayout = new QVBoxLayout(researchDialog_);

    auto* scroll = new QScrollArea(researchDialog_);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto* content = new QWidget(scroll);
    content->setMinimumWidth(620);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(7);

    researchSummary_ = new QLabel(content);
    researchSummary_->setObjectName("researchSummary");
    researchSummary_->setWordWrap(true);
    layout->addWidget(researchSummary_);

    researchProgress_ = new QProgressBar(content);
    researchProgress_->setObjectName("researchProgress");
    researchProgress_->setTextVisible(true);
    layout->addWidget(researchProgress_);

    researchUnlock_ = new QLabel(content);
    researchUnlock_->setObjectName("researchUnlock");
    researchUnlock_->setWordWrap(true);
    layout->addWidget(researchUnlock_);

    auto* technologies = new QTreeWidget(content);
    technologies->setObjectName("technologyCatalog");
    technologies->setHeaderLabels({"Technology", "Requirement", "Status", "Capability"});
    technologies->setRootIsDecorated(false);
    technologies->setAlternatingRowColors(true);
    technologies->setMinimumHeight(160);
    technologies->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    technologies->header()->setSectionResizeMode(3, QHeaderView::Stretch);
    technologies->setToolTip("Double-click a locked technology to queue the required levels.");
    layout->addWidget(technologies, 3);
    connect(technologies, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        const auto index = item->data(0, Qt::UserRole + 2).toUInt();
        if (index >= research_unlocks().size()) return;
        const auto& unlock = research_unlocks()[index];
        if (!research_unlock_applicable(state_, pendingOrders_.player, unlock)) return;
        auto required = unlock.extraLevels;
        required[static_cast<std::size_t>(unlock.field)] = std::max(
            required[static_cast<std::size_t>(unlock.field)], unlock.level);
        bool changed = false;
        for (std::size_t fieldIndex = 0; fieldIndex < kResearchFieldCount; ++fieldIndex) {
            const auto field = static_cast<ResearchField>(fieldIndex);
            int planned = technology_level(state_, pendingOrders_.player, field);
            for (int row = 0; row < researchPlanTree_->topLevelItemCount(); ++row)
                if (researchPlanTree_->topLevelItem(row)->data(0, Qt::UserRole).toInt() == int(field)) ++planned;
            for (; planned < required[fieldIndex]; ++planned) {
                auto* row = new QTreeWidgetItem(researchPlanTree_);
                row->setData(0, Qt::UserRole, int(field));
                changed = true;
            }
        }
        if (changed) queueResearchPlan();
    });

    auto* allocationRow = new QHBoxLayout;
    allocationRow->addWidget(new QLabel("Guaranteed research allocation", content));
    researchAllocationSpin_ = new QSpinBox(content);
    researchAllocationSpin_->setObjectName("researchAllocationSpin");
    researchAllocationSpin_->setRange(0, 100);
    researchAllocationSpin_->setSingleStep(5);
    researchAllocationSpin_->setSuffix("%");
    researchAllocationSpin_->setToolTip(
        "This share of every colony's yearly output goes to empire research before local production. "
        "Output left after a colony finishes its queue also becomes research.");
    allocationRow->addWidget(researchAllocationSpin_);
    layout->addLayout(allocationRow);

    auto* planLabel = new QLabel(
        "Research plan — every row may be reordered or removed; invested RP remains in its field.",
        content);
    planLabel->setWordWrap(true);
    layout->addWidget(planLabel);

    researchPlanTree_ = new QTreeWidget(content);
    researchPlanTree_->setObjectName("researchPlanTree");
    researchPlanTree_->setColumnCount(5);
    researchPlanTree_->setHeaderLabels({"#", "Field", "Target", "Work", "Status"});
    researchPlanTree_->setRootIsDecorated(false);
    researchPlanTree_->setAlternatingRowColors(true);
    researchPlanTree_->setSelectionMode(QAbstractItemView::SingleSelection);
    researchPlanTree_->setMinimumHeight(100);
    researchPlanTree_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    researchPlanTree_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    researchPlanTree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    researchPlanTree_->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    researchPlanTree_->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    layout->addWidget(researchPlanTree_, 1);

    auto* addRow = new QHBoxLayout;
    researchAddCombo_ = new QComboBox(content);
    researchAddCombo_->setObjectName("researchAddCombo");
    for (const auto field : kResearchFields) {
        researchAddCombo_->addItem(fieldName(field), static_cast<int>(field));
    }
    researchAddButton_ = new QPushButton("Add to plan", content);
    researchAddButton_->setObjectName("researchAddButton");
    addRow->addWidget(researchAddCombo_, 1);
    addRow->addWidget(researchAddButton_);
    layout->addLayout(addRow);

    auto* editRow = new QHBoxLayout;
    researchMoveUpButton_ = new QPushButton("Move up", content);
    researchMoveDownButton_ = new QPushButton("Move down", content);
    researchRemoveButton_ = new QPushButton("Remove", content);
    researchMoveUpButton_->setToolTip("Move the selected queued level earlier");
    researchMoveDownButton_->setToolTip("Move the selected queued level later");
    researchRemoveButton_->setToolTip("Remove the selected queued level");
    editRow->addWidget(researchMoveUpButton_);
    editRow->addWidget(researchMoveDownButton_);
    editRow->addWidget(researchRemoveButton_);
    layout->addLayout(editRow);

    connect(researchAddButton_, &QPushButton::clicked, this, &MainWindow::addResearchPlanItem);
    connect(researchAddCombo_, &QComboBox::currentIndexChanged, this, [this] {
        const auto target = researchAddCombo_->currentData(Qt::UserRole + 1).toInt();
        researchAddButton_->setEnabled(target > 0 && target <= kMaximumResearchLevel);
    });
    connect(researchMoveUpButton_, &QPushButton::clicked, this,
        [this] { moveSelectedResearchPlanItem(-1); });
    connect(researchMoveDownButton_, &QPushButton::clicked, this,
        [this] { moveSelectedResearchPlanItem(1); });
    connect(researchRemoveButton_, &QPushButton::clicked, this, &MainWindow::removeSelectedResearchPlanItem);
    connect(researchAllocationSpin_, &QSpinBox::valueChanged,
        this, &MainWindow::queueResearchAllocation);
    connect(researchPlanTree_, &QTreeWidget::itemSelectionChanged, this, [this] {
        const auto row = researchPlanTree_->indexOfTopLevelItem(researchPlanTree_->currentItem());
        const auto count = researchPlanTree_->topLevelItemCount();
        researchMoveUpButton_->setEnabled(row > 0);
        researchMoveDownButton_->setEnabled(row >= 0 && row + 1 < count);
        researchRemoveButton_->setEnabled(row >= 0);
    });
    scroll->setWidget(content);
    windowLayout->addWidget(scroll, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, researchDialog_);
    connect(buttons, &QDialogButtonBox::rejected, researchDialog_, &QDialog::close);
    windowLayout->addWidget(buttons);
    refreshResearchPanel();
}

void MainWindow::openResearchDialog()
{
    installResearch();
    if (researchDialog_->isVisible()) refreshResearchPanel(false);
    if (researchDialog_->isMinimized())
        researchDialog_->setWindowState(researchDialog_->windowState() & ~Qt::WindowMinimized);
    researchDialog_->show();
    researchDialog_->raise();
    researchDialog_->activateWindow();
}

void MainWindow::refreshResearchPanel(bool refreshReceivedState)
{
    if (!researchDialog_) return;
    if (!find_player(state_, pendingOrders_.player)) return;
    if (refreshReceivedState) receivedPlayerState_.reset();
    const auto& received = receivedPlayerState();
    const auto& planned = session_->productionState();
    researchPanelRevision_ = planningRevision_;
    const auto* player = find_player(planned, pendingOrders_.player);
    if (!player) return;

    auto planActive = player->technology.researchActive;
    auto focus = player->technology.focus;
    auto queuedFocuses = player->technology.queuedFocuses;
    auto allocationPercent = player->technology.researchAllocationPercent;

    {
        const QSignalBlocker blocker(researchAllocationSpin_);
        researchAllocationSpin_->setValue(allocationPercent);
    }
    std::uint64_t guaranteedRp = 0;
    std::uint64_t artifactRp = 0;
    std::array<std::uint64_t, kResearchFieldCount> parallelRp{};
    if (planActive) {
        for (const auto& planet : planned.planets) {
            if (planet.owner != player->id) continue;
            const auto* beforeCargo = find_planet(received, planet.id);
            const auto mining = beforeCargo ? projected_mineral_mining(received, *beforeCargo) : MineralCargo{};
            guaranteedRp += colony_research_allocation(planned, planet, net_colony_output(planned,planet,mining));
            artifactRp += retained_sample_research(planned, planet);
            const auto parallel = resonance_research(planned, planet);
            for (std::size_t field = 0; field < parallel.size(); ++field) parallelRp[field] += parallel[field];
        }
    }
    guaranteedRp += artifactRp;

    QString levels = "<table width=\"100%\" cellspacing=\"4\"><tr>";
    for (const auto field : kResearchFields) {
        const auto index = static_cast<std::size_t>(field);
        levels += QString("<td>%1<br><span style=\"font-size:18pt\"><b>L%2</b></span></td>")
            .arg(fieldName(field)).arg(player->technology.levels[index]);
    }
    levels += "</tr></table>";
    const auto allocationSummary = planActive
        ? QString("Current-rate estimate — Guaranteed RP next turn: %1, plus unused colony output%2").arg(guaranteedRp)
            .arg(artifactRp ? QString(" (includes %1 from retained artifacts)").arg(artifactRp) : QString{})
        : QString("Research is paused; the allocation is not deducted from colony output");
    researchSummary_->setText(QString("<b>Current technology levels</b>%1%2")
        .arg(levels, allocationSummary));
    researchSummary_->setText(researchSummary_->text()
        + "<br>Stars! costs: base + 10 resources per known technology level, then field cost setting."
        + (planned.slowResearch ? " Slow tech advances: ×2." : ""));
    QStringList parallelFields;
    for (std::size_t field = 0; field < parallelRp.size(); ++field) if (parallelRp[field])
        parallelFields << QString("%1 %2 RP/year").arg(QString::fromStdString(research_field_name(ResearchField(field)))).arg(parallelRp[field]);
    if (!parallelFields.empty()) researchSummary_->setText(researchSummary_->text()
        + "<br>Parallel artifact reports: " + parallelFields.join(" • ") + " (credited after communication delivery)");

    const auto index = static_cast<std::size_t>(focus);
    const auto level = player->technology.levels[index];
    if (planActive && level < kMaximumResearchLevel) {
        const auto progress = player->technology.progress[index];
        const auto cost = research_level_cost(planned, player->id, focus, static_cast<std::uint8_t>(level + 1));
        researchProgress_->setRange(0, static_cast<int>(cost));
        researchProgress_->setValue(static_cast<int>(std::min(progress, cost)));
        researchProgress_->setFormat(QString("%1 %2 → %3: %4 / %5 RP")
            .arg(fieldName(focus)).arg(level).arg(level + 1).arg(progress).arg(cost));
    } else {
        researchProgress_->setRange(0, 1);
        researchProgress_->setValue(0);
        researchProgress_->setFormat(planActive ? "Maximum research level reached (26)" : "Research paused — add a field to the plan");
    }

    QStringList nextUnlocks;
    auto* catalog = researchDialog_->findChild<QTreeWidget*>("technologyCatalog");
    catalog->clear();
    // Only compare one next technology level against received prerequisites;
    // no future annual production/research simulation belongs in this window.
    auto projected = received;
    auto& projectedPlayer = *std::find_if(projected.players.begin(), projected.players.end(),
        [player](const auto& candidate) { return candidate.id == player->id; });
    if (level < kMaximumResearchLevel)
        projectedPlayer.technology.levels[static_cast<std::size_t>(focus)] = level + 1;
    for (std::size_t unlockIndex = 0; unlockIndex < research_unlocks().size(); ++unlockIndex) {
        const auto& unlock = research_unlocks()[unlockIndex];
        if (unlock.legacyPropulsion && !player_uses_legacy_propulsion(received, player->id)) continue;
        if (unlock.legacyScanner && !player_uses_legacy_scanners(received, player->id)) continue;
        if (unlock.legacyHull && !player_uses_legacy_hulls(received, player->id)) continue;
        if (unlock.legacyMining && !player_uses_legacy_mining(received, player->id)) continue;
        if (unlock.legacyEquipment && !player_uses_legacy_equipment(received, player->id)) continue;
        auto* row = new QTreeWidgetItem(catalog);
        row->setText(0, QString::fromStdString(unlock.name) + (unlock.legacyPropulsion || unlock.legacyHull || unlock.legacyScanner || unlock.legacyMining || unlock.legacyEquipment ? " (legacy)" : ""));
        row->setText(1, QString::fromStdString(research_unlock_requirement(unlock)));
        const bool legacyBiology = unlock.field == ResearchField::Biology
            && !unlock.component && !player->race.environmentBased;
        const bool applicable = research_unlock_applicable(received, player->id, unlock);
        const auto* hull = unlock.hull ? reference_hull(*unlock.hull) : nullptr;
        const auto* equipment = unlock.component ? equipment_technology(*unlock.component) : nullptr;
        row->setText(2, legacyBiology ? "Legacy rules" : !applicable ? ((hull && hull->mysteryTrader)
                || (equipment && equipment->access == EquipmentAccess::MysteryTrader) ? "Acquisition required" : "Race restriction")
            : research_unlock_available(received, player->id, unlock) ? "Available" : "Locked");
        row->setText(3, QString::fromStdString(unlock.description));
        row->setData(0, Qt::UserRole, int(unlock.field));
        row->setData(0, Qt::UserRole + 1, int(unlock.level));
        row->setData(0, Qt::UserRole + 2, uint(unlockIndex));
        bool next = unlock.field == focus && unlock.level == level + 1;
        next = next || unlock.extraLevels[static_cast<std::size_t>(focus)] == level + 1;
        if (next && !legacyBiology && applicable && research_unlock_available(projected, player->id, unlock))
            nextUnlocks << QString::fromStdString(unlock.name);
    }
    researchUnlock_->setText(!planActive ? "Research paused; accumulated RP is preserved."
        : nextUnlocks.isEmpty() ? "No new capability becomes available at the next level with current prerequisites."
        : "Next unlock: " + nextUnlocks.join(", "));

    const auto previousRow = researchPlanTree_->indexOfTopLevelItem(researchPlanTree_->currentItem());
    researchPlanTree_->clear();
    auto projectedLevels = player->technology.levels;
    auto projectedProgress = player->technology.progress;
    std::vector<ResearchField> planFields;
    if (planActive) planFields.push_back(focus);
    planFields.insert(planFields.end(), queuedFocuses.begin(), queuedFocuses.end());
    std::array<int, kResearchFieldCount> nextTargets{};
    for (std::size_t field = 0; field < nextTargets.size(); ++field)
        nextTargets[field] = int(player->technology.levels[field]) + 1;
    for (const auto field : planFields) ++nextTargets[static_cast<std::size_t>(field)];
    for (std::size_t planIndex = 0; planIndex < planFields.size(); ++planIndex) {
        const auto field = planFields[planIndex];
        const auto fieldIndex = static_cast<std::size_t>(field);
        const auto fromLevel = projectedLevels[fieldIndex];
        const auto toLevel = fromLevel >= kMaximumResearchLevel ? fromLevel : static_cast<std::uint8_t>(fromLevel + 1);
        projectedPlayer.technology.levels = projectedLevels;
        const auto levelCost = fromLevel >= kMaximumResearchLevel ? 0U
            : research_level_cost(projected, player->id, field, toLevel);
        const auto completedRp = std::min(projectedProgress[fieldIndex], levelCost);

        auto* row = new QTreeWidgetItem(researchPlanTree_);
        row->setText(0, QString::number(planIndex + 1));
        row->setText(1, fieldName(field));
        row->setText(2, fromLevel >= kMaximumResearchLevel ? QString("Maximum (L%1)").arg(fromLevel)
            : QString("L%1 → L%2").arg(fromLevel).arg(toLevel));
        row->setText(3, QString("%1 / %2 RP").arg(completedRp).arg(levelCost));
        const bool alreadyActive = planIndex == 0
            && player->technology.researchActive
            && field == player->technology.focus;
        row->setText(4, planIndex == 0
            ? alreadyActive ? "In progress" : "Next after End Turn"
            : "Queued");
        row->setData(0, Qt::UserRole, static_cast<int>(field));

        projectedLevels[fieldIndex] = std::max(fromLevel, toLevel);
        projectedProgress[fieldIndex] = 0;
    }
    const auto rowCount = researchPlanTree_->topLevelItemCount();
    if (rowCount > 0) {
        const auto selectedRow = std::clamp(previousRow, 0, rowCount - 1);
        researchPlanTree_->setCurrentItem(researchPlanTree_->topLevelItem(selectedRow));
    }
    const auto row = researchPlanTree_->indexOfTopLevelItem(researchPlanTree_->currentItem());
    researchMoveUpButton_->setEnabled(row > 0);
    researchMoveDownButton_->setEnabled(row >= 0 && row + 1 < rowCount);
    researchRemoveButton_->setEnabled(row >= 0);
    {
        const QSignalBlocker blocker(researchAddCombo_);
        auto* model = qobject_cast<QStandardItemModel*>(researchAddCombo_->model());
        for (int choice = 0; choice < researchAddCombo_->count(); ++choice) {
            const auto field = static_cast<ResearchField>(researchAddCombo_->itemData(choice).toInt());
            const auto fieldIndex = static_cast<std::size_t>(field);
            const int current = player->technology.levels[fieldIndex];
            const int target = nextTargets[fieldIndex];
            const bool available = target <= kMaximumResearchLevel;
            researchAddCombo_->setItemText(choice, available
                ? QString("%1 (L%2 now → L%3 after queue)").arg(fieldName(field)).arg(current).arg(target)
                : QString("%1 (L%2 now; maximum planned)").arg(fieldName(field)).arg(current));
            researchAddCombo_->setItemData(choice, target, Qt::UserRole + 1);
            researchAddCombo_->setItemData(choice, available
                ? QString("Current level: L%1. Existing plan reaches L%2. Append one step targeting L%3.")
                    .arg(current).arg(target - 1).arg(target)
                : QString("The plan already reaches the maximum level L%1.")
                    .arg(kMaximumResearchLevel), Qt::ToolTipRole);
            if (model) model->item(choice)->setEnabled(available);
        }
    }
    const auto target = researchAddCombo_->currentData(Qt::UserRole + 1).toInt();
    researchAddButton_->setEnabled(target > 0 && target <= kMaximumResearchLevel);
}

void MainWindow::queueResearchAllocation(int percent)
{
    const auto refreshHiddenEditor = qScopeGuard([this] {
        if (researchDialog_ && !researchDialog_->isVisible()) refreshResearchPanel(false);
    });
    const auto* player = find_player(state_, pendingOrders_.player);
    if (!player || percent < 0 || percent > 100) return;

    const auto pending = std::find_if(
        pendingOrders_.orders.begin(), pendingOrders_.orders.end(), [](const Order& order) {
            return std::holds_alternative<SetResearchAllocationOrder>(order);
        });
    if (percent == player->technology.researchAllocationPercent) {
        if (pending == pendingOrders_.orders.end()) return;
        const auto index = static_cast<int>(std::distance(pendingOrders_.orders.begin(), pending));
        pendingOrders_.orders.erase(pending);
        pendingDescriptions_.removeAt(index);
        refreshAfterPanelEdit();
        statusBar()->showMessage("Research allocation reverted to the committed value");
        return;
    }

    const auto description = QString("Allocate %1% of every colony's output to research").arg(percent);
    if (pending != pendingOrders_.orders.end()) {
        const auto index = static_cast<int>(std::distance(pendingOrders_.orders.begin(), pending));
        *pending = SetResearchAllocationOrder{static_cast<std::uint8_t>(percent)};
        pendingDescriptions_[index] = description;
        refreshAfterPanelEdit();
        statusBar()->showMessage(description);
        return;
    }
    appendPendingOrder(SetResearchAllocationOrder{static_cast<std::uint8_t>(percent)}, description);
}

void MainWindow::queueResearchPlan()
{
    const auto refreshHiddenEditor = qScopeGuard([this] {
        if (researchDialog_ && !researchDialog_->isVisible()) refreshResearchPanel(false);
    });
    const auto* player = find_player(state_, pendingOrders_.player);
    if (!player || !researchPlanTree_) return;
    std::vector<ResearchField> planFields;
    planFields.reserve(static_cast<std::size_t>(researchPlanTree_->topLevelItemCount()));
    for (int row = 0; row < researchPlanTree_->topLevelItemCount(); ++row) {
        planFields.push_back(static_cast<ResearchField>(
            researchPlanTree_->topLevelItem(row)->data(0, Qt::UserRole).toInt()));
    }

    const bool active = !planFields.empty();
    const auto focus = active ? planFields.front() : player->technology.focus;
    std::vector<ResearchField> queuedFocuses;
    if (active) queuedFocuses.assign(planFields.begin() + 1, planFields.end());

    const auto pendingPlan = std::find_if(
        pendingOrders_.orders.begin(), pendingOrders_.orders.end(), [](const Order& order) {
            return std::holds_alternative<SetResearchPlanOrder>(order);
        });
    if (active == player->technology.researchActive
        && (!active || focus == player->technology.focus)
        && queuedFocuses == player->technology.queuedFocuses) {
        if (pendingPlan == pendingOrders_.orders.end()) return;
        const auto index = static_cast<int>(std::distance(pendingOrders_.orders.begin(), pendingPlan));
        pendingOrders_.orders.erase(pendingPlan);
        pendingDescriptions_.removeAt(index);
        refreshAfterPanelEdit();
        statusBar()->showMessage("Research plan reverted to the current committed queue");
        return;
    }

    QStringList futureNames;
    for (const auto field : queuedFocuses) futureNames << fieldName(field);
    const auto description = !active
        ? QString("Pause empire research; preserve accumulated RP")
        : futureNames.empty()
        ? QString("Research %1").arg(fieldName(focus))
        : QString("Research %1; then %2").arg(fieldName(focus), futureNames.join(" → "));

    if (pendingPlan != pendingOrders_.orders.end()) {
        const auto index = static_cast<int>(std::distance(pendingOrders_.orders.begin(), pendingPlan));
        *pendingPlan = SetResearchPlanOrder{focus, queuedFocuses, active};
        pendingDescriptions_[index] = description;
        refreshAfterPanelEdit();
        statusBar()->showMessage(description);
        return;
    }
    appendPendingOrder(SetResearchPlanOrder{focus, queuedFocuses, active}, description);
}

void MainWindow::addResearchPlanItem()
{
    if (!researchPlanTree_ || !researchAddCombo_) return;
    const auto target = researchAddCombo_->currentData(Qt::UserRole + 1).toInt();
    if (target <= 0 || target > kMaximumResearchLevel) return;
    auto* row = new QTreeWidgetItem(researchPlanTree_);
    row->setData(0, Qt::UserRole, researchAddCombo_->currentData());
    const auto selectedRow = researchPlanTree_->topLevelItemCount() - 1;
    queueResearchPlan();
    if (selectedRow < researchPlanTree_->topLevelItemCount()) {
        researchPlanTree_->setCurrentItem(researchPlanTree_->topLevelItem(selectedRow));
    }
}

void MainWindow::moveSelectedResearchPlanItem(int direction)
{
    if (!researchPlanTree_) return;
    const auto from = researchPlanTree_->indexOfTopLevelItem(researchPlanTree_->currentItem());
    const auto to = from + direction;
    if (from < 0 || to < 0 || to >= researchPlanTree_->topLevelItemCount()) return;
    auto* item = researchPlanTree_->takeTopLevelItem(from);
    researchPlanTree_->insertTopLevelItem(to, item);
    researchPlanTree_->setCurrentItem(item);
    queueResearchPlan();
    if (to < researchPlanTree_->topLevelItemCount()) {
        researchPlanTree_->setCurrentItem(researchPlanTree_->topLevelItem(to));
    }
}

void MainWindow::removeSelectedResearchPlanItem()
{
    if (!researchPlanTree_) return;
    const auto row = researchPlanTree_->indexOfTopLevelItem(researchPlanTree_->currentItem());
    if (row < 0) return;
    delete researchPlanTree_->takeTopLevelItem(row);
    queueResearchPlan();
    const auto rowCount = researchPlanTree_->topLevelItemCount();
    if (rowCount > 0) {
        const auto selectedRow = std::min(row, rowCount - 1);
        researchPlanTree_->setCurrentItem(researchPlanTree_->topLevelItem(selectedRow));
    }
}

} // namespace suns
