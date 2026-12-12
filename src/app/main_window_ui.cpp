#include "main_window.hpp"
#include "suns/planetary_engineering.hpp"
#include "suns/megaprojects.hpp"
#include "suns/terraforming.hpp"
#include "suns/campaign.hpp"
#include "suns/native_orbital.hpp"
#include "galaxy_setup_widget.hpp"
#include "map_marker_items.hpp"
#include "toolbar_icons.hpp"

#include <QAction>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QEvent>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPushButton>
#include <QProgressBar>
#include <QScrollArea>
#include <QSizePolicy>
#include <QSettings>
#include <QScrollBar>
#include <QSpinBox>
#include <QStatusBar>
#include <QStyle>
#include <QStyleOptionProgressBar>
#include <QTimer>
#include <QTextBrowser>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace suns {

namespace {

QScrollArea* makeVerticalScrollArea(QWidget* content, QWidget* parent, const char* objectName)
{
    auto* scroll = new QScrollArea(parent);
    scroll->setObjectName(objectName);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setFrameShape(QFrame::NoFrame);

    content->setMinimumWidth(0);
    content->setMaximumWidth(QWIDGETSIZE_MAX);
    content->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    content->setParent(nullptr);
    scroll->setWidget(content);
    return scroll;
}

void clearLayoutPreservingWidgets(QLayout* layout)
{
    if (!layout) return;
    while (layout->count() > 0) {
        auto* item = layout->takeAt(0);
        if (!item) break;
        if (auto* childLayout = item->layout()) {
            clearLayoutPreservingWidgets(childLayout);
            delete childLayout;
            continue;
        }
        if (auto* widget = item->widget()) widget->hide();
        delete item;
    }
}

QGroupBox* makeGroup(const QString& title, const char* objectName, QWidget* parent)
{
    auto* group = new QGroupBox(title, parent);
    group->setObjectName(objectName);
    return group;
}

class EnvironmentRangeBar final : public QProgressBar {
public:
    explicit EnvironmentRangeBar(QWidget* parent = nullptr)
        : QProgressBar(parent)
    {
    }

    void setHabitableRange(RaceEnvironmentRange range)
    {
        lower_ = std::clamp<int>(range.minimum, minimum(), maximum());
        upper_ = std::clamp<int>(range.maximum, minimum(), maximum());
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QProgressBar::paintEvent(event);

        QStyleOptionProgressBar option;
        initStyleOption(&option);
        auto area = style()->subElementRect(QStyle::SE_ProgressBarContents, &option, this);
        area.adjust(1, 1, -1, -1);
        if (area.width() <= 1 || area.height() <= 1 || maximum() <= minimum()) return;

        const auto markerX = [&](int value) {
            const auto fraction = static_cast<double>(value - minimum())
                / static_cast<double>(maximum() - minimum());
            return area.left() + qRound(fraction * static_cast<double>(area.width() - 1));
        };
        QPainter painter(this);
        for (const auto value : {lower_, upper_}) {
            const auto x = markerX(value);
            painter.setPen(QPen(QColor("#081018"), 3.0));
            painter.drawLine(x, area.top(), x, area.bottom());
            painter.setPen(QPen(QColor("#f4d36c"), 1.0));
            painter.drawLine(x, area.top(), x, area.bottom());
        }
    }

private:
    int lower_{};
    int upper_{100};
};

} // namespace

void MainWindow::installUiPolish()
{
    QWidget* commandPanel = nullptr;
    QWidget* fleetPanel = nullptr;
    QWidget* productionPanel = nullptr;
    QLabel* planetInfo = nullptr;
    QLabel* fleetInfo = nullptr;

    // Rebuild the chronological side panel as a dockable workspace. Map state,
    // fleet operations and production each get a stable thematic home; the
    // final layout pass combines fleet telemetry and route editing.
    if (auto* central = centralWidget()) {
        if (auto* layout = qobject_cast<QHBoxLayout*>(central->layout()); layout && layout->count() >= 2) {
            commandPanel = layout->itemAt(1)->widget();
            if (commandPanel && !qobject_cast<QScrollArea*>(commandPanel)) {
                if (auto* sideLayout = qobject_cast<QVBoxLayout*>(commandPanel->layout())) {
                    clearLayoutPreservingWidgets(sideLayout);
                    sideLayout->setContentsMargins(5, 5, 5, 5);
                    sideLayout->setSpacing(5);

                    auto* empireGroup = makeGroup("Empire", "empireGroup", commandPanel);
                    auto* empireLayout = new QVBoxLayout(empireGroup);
                    galaxyLabel_->show();
                    empireLabel_->show();
                    empireLayout->addWidget(galaxyLabel_);
                    empireLayout->addWidget(empireLabel_);
                    sideLayout->addWidget(empireGroup);

                    endTurnButton_->hide();
                    auto* ordersWindow = new QDialog(this);
                    ordersWindow->setObjectName("turnOrdersDialog");
                    ordersWindow->setWindowTitle("Orders this turn");
                    ordersWindow->setStyleSheet("QDialog#turnOrdersDialog { background: #0d141d; }");
                    ordersWindow->resize(760, 520);
                    auto* ordersLayout = new QVBoxLayout(ordersWindow);
                    ordersLabel_->setParent(ordersWindow);
                    ordersLabel_->hide();
                    auto* ordersBrowser = new QTextBrowser(ordersWindow);
                    ordersBrowser->setObjectName("turnOrdersSummary");
                    ordersBrowser->setStyleSheet("QTextBrowser { background: #101925; border: 1px solid #2a4056; }");
                    ordersBrowser->setHtml(ordersLabel_->text());
                    ordersBrowser->setProperty("ordersMarkup", ordersLabel_->text());
                    ordersLayout->addWidget(ordersBrowser, 1);
                    auto* closeOrders = new QDialogButtonBox(QDialogButtonBox::Close, ordersWindow);
                    connect(closeOrders, &QDialogButtonBox::rejected, ordersWindow, &QDialog::close);
                    ordersLayout->addWidget(closeOrders);

                    auto* planetGroup = makeGroup("Selected system / planet", "planetGroup", commandPanel);
                    auto* planetLayout = new QVBoxLayout(planetGroup);
                    planetInfo = new QLabel(planetGroup);
                    planetInfo->setObjectName("selectedPlanetDetailsSummary");
                    planetInfo->setWordWrap(true);
                    planetInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
                    planetLayout->addWidget(planetInfo);
                    planetEnvironmentPanel_ = new QWidget(planetGroup);
                    auto* environmentLayout = new QFormLayout(planetEnvironmentPanel_);
                    environmentLayout->setContentsMargins(0, 2, 0, 0);
                    environmentLayout->setVerticalSpacing(4);
                    const auto makeEnvironmentBar = [this](const char* objectName) {
                        auto* bar = new EnvironmentRangeBar(planetEnvironmentPanel_);
                        bar->setObjectName(objectName);
                        bar->setRange(0, 100);
                        bar->setTextVisible(false);
                        bar->setFixedHeight(9);
                        return bar;
                    };
                    planetTemperatureBar_ = makeEnvironmentBar("planetTemperatureBar");
                    planetGravityBar_ = makeEnvironmentBar("planetGravityBar");
                    planetRadiationBar_ = makeEnvironmentBar("planetRadiationBar");
                    environmentLayout->addRow("Temperature", planetTemperatureBar_);
                    environmentLayout->addRow("Gravity", planetGravityBar_);
                    environmentLayout->addRow("Radiation", planetRadiationBar_);
                    auto* terraforming = new QLabel(planetEnvironmentPanel_);
                    terraforming->setObjectName("planetTerraformingPotential");
                    terraforming->setWordWrap(true);
                    environmentLayout->addRow(terraforming);
                    planetLayout->addWidget(planetEnvironmentPanel_);
                    sideLayout->addWidget(planetGroup);

                    fleetPanel = new QWidget(this);
                    auto* fleetPanelLayout = new QVBoxLayout(fleetPanel);
                    fleetPanelLayout->setContentsMargins(5, 5, 5, 5);
                    fleetPanelLayout->setSpacing(5);
                    auto* fleetGroup = makeGroup("Selected fleet", "fleetGroup", fleetPanel);
                    auto* fleetLayout = new QVBoxLayout(fleetGroup);
                    fleetInfo = new QLabel(fleetGroup);
                    fleetInfo->setWordWrap(true);
                    fleetInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
                    fleetLayout->addWidget(fleetInfo);

                    fleetCompositionTree_ = new QTreeWidget(fleetGroup);
                    fleetCompositionTree_->setObjectName("fleetCompositionTree");
                    fleetCompositionTree_->setColumnCount(3);
                    fleetCompositionTree_->setHeaderLabels({"Ship design", "Ships", "Hull"});
                    fleetCompositionTree_->setRootIsDecorated(false);
                    fleetCompositionTree_->setAlternatingRowColors(true);
                    fleetCompositionTree_->setSelectionMode(QAbstractItemView::NoSelection);
                    fleetCompositionTree_->setMinimumHeight(78);
                    fleetCompositionTree_->setMaximumHeight(150);
                    fleetCompositionTree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
                    fleetCompositionTree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
                    fleetCompositionTree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
                    fleetLayout->addWidget(fleetCompositionTree_);

                    auto* colonistForm = new QFormLayout;
                    colonistLoadSpin_->show();
                    colonistForm->addRow("Colonists aboard", colonistLoadSpin_);
                    fleetLayout->addLayout(colonistForm);

                    loadColonistsButton_->hide();
                    colonistLoadSpin_->setToolTip(
                        "Changing this value updates the current-year dockside cargo plan immediately");

                    auto* cargoButton = new QPushButton("Transfer cargo…", fleetGroup);
                    cargoButton->setObjectName("fleetTransferCargoButton");
                    cargoButton->setToolTip(
                        "Transfer colonists and minerals between the planetary surface and friendly fleets at this system");
                    fleetLayout->addWidget(cargoButton);

                    auto* organizationRow = new QHBoxLayout;
                    auto* renameButton = new QPushButton("Rename…", fleetGroup);
                    renameButton->setObjectName("renameFleetButton");
                    renameButton->setToolTip("Give the selected fleet a new name");
                    auto* mergeButton = new QPushButton("Merge fleets…", fleetGroup);
                    mergeButton->setToolTip("Merge another co-located stationary friendly fleet into this FleetId");
                    auto* splitButton = new QPushButton("Split fleet…", fleetGroup);
                    splitButton->setToolTip("Move selected ships into a newly allocated FleetId");
                    organizationRow->addWidget(renameButton);
                    organizationRow->addWidget(mergeButton);
                    organizationRow->addWidget(splitButton);
                    fleetLayout->addLayout(organizationRow);

                    colonizeButton_->show();
                    colonizeButton_->setText("Colonize selected world…");
                    colonizeButton_->setToolTip("Dismantles the entire selected fleet and recovers one third of its construction minerals");
                    fleetLayout->addWidget(colonizeButton_);
                    // The designer is a setup tool, not live fleet telemetry.
                    // Keep its legacy button alive for compatibility, but use
                    // the permanent toolbar/menu entry instead of dock space.
                    designShipButton_->hide();
                    fleetPanelLayout->addWidget(fleetGroup);
                    fleetPanelLayout->addStretch(1);

                    productionPanel = new QWidget(this);
                    auto* productionPanelLayout = new QVBoxLayout(productionPanel);
                    productionPanelLayout->setContentsMargins(5, 5, 5, 5);
                    productionPanelLayout->setSpacing(5);
                    auto* productionGroup = makeGroup("Add to queue", "productionGroup", productionPanel);
                    auto* productionLayout = new QVBoxLayout(productionGroup);
                    auto* productionForm = new QFormLayout;
                    shipDesignCombo_->show();
                    shipDesignCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                    shipDesignCombo_->setMinimumContentsLength(12);
                    shipDesignCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                    productionForm->addRow("Ship design", shipDesignCombo_);
                    productionLayout->addLayout(productionForm);
                    buildShipButton_->show();
                    buildFactoryButton_->show();
                    buildOrbitalDockButton_->show();
                    buildShipButton_->setText("Queue selected ship");
                    productionLayout->addWidget(buildShipButton_);
                    productionLayout->addWidget(buildFactoryButton_);
                    productionLayout->addWidget(buildOrbitalDockButton_);
                    productionPanelLayout->addWidget(productionGroup);

                    sensorRangesCheck_->hide();
                    sideLayout->addStretch(1);

                    // Legacy summary/course widgets remain alive because the
                    // original updateControls implementation still maintains
                    // them, but they are no longer player-facing. This avoids
                    // stale 'planned Warp' text competing with Route Program.
                    selectionLabel_->hide();
                    fleetLabel_->hide();
                    warpSpin_->hide();
                    arrivalReserveSpin_->hide();
                    fleetMoveButton_->hide();
                    fleetLoadAllButton_->hide();
                    seedEdit_->hide();
                    starCountSpin_->hide();
                    newGalaxyButton_->hide();

                    connect(cargoButton, &QPushButton::clicked, this, [this] { openCargoManifestDialog(); });
                    connect(renameButton, &QPushButton::clicked, this, [this] { openRenameFleetDialog(); });
                    connect(mergeButton, &QPushButton::clicked, this, [this] { openMergeFleetsDialog(); });
                    connect(splitButton, &QPushButton::clicked, this, [this] { openSplitFleetDialog(); });
                }

                layout->removeWidget(commandPanel);
                auto* scroll = makeVerticalScrollArea(commandPanel, central, "commandScrollArea");
                auto* overviewDock = new QDockWidget("Overview", this);
                overviewDock->setObjectName("overviewDock");
                overviewDock->setAllowedAreas(Qt::AllDockWidgetAreas);
                overviewDock->setFeatures(QDockWidget::DockWidgetClosable
                    | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
                overviewDock->setWidget(scroll);
                addDockWidget(Qt::LeftDockWidgetArea, overviewDock);

                if (fleetPanel) {
                    auto* fleetDock = new QDockWidget("Fleet — Overview & Logistics", this);
                    fleetDock->setObjectName("fleetDock");
                    fleetDock->setAllowedAreas(Qt::AllDockWidgetAreas);
                    fleetDock->setFeatures(QDockWidget::DockWidgetClosable
                        | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
                    fleetDock->setWidget(makeVerticalScrollArea(fleetPanel, fleetDock, "fleetScrollArea"));
                    addDockWidget(Qt::RightDockWidgetArea, fleetDock);
                }

                if (productionPanel) {
                    auto* productionDock = new QDockWidget("Production", this);
                    productionDock->setObjectName("productionDock");
                    productionDock->setAllowedAreas(Qt::AllDockWidgetAreas);
                    productionDock->setFeatures(QDockWidget::DockWidgetClosable
                        | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
                    productionDock->setWidget(productionPanel);
                    addDockWidget(Qt::LeftDockWidgetArea, productionDock);
                    splitDockWidget(overviewDock, productionDock, Qt::Vertical);
                }
            }
        }
    }

    auto* routeDock = findChild<QDockWidget*>("fleetRouteProgramDock");
    if (routeDock) {
        routeDock->setMinimumWidth(270);
        routeDock->setMaximumWidth(390);
        routeDock->setFeatures(
            QDockWidget::DockWidgetClosable
            | QDockWidget::DockWidgetMovable
            | QDockWidget::DockWidgetFloatable);

        if (auto* routePanel = routeDock->widget(); routePanel && !qobject_cast<QScrollArea*>(routePanel)) {
            routeDock->setWidget(nullptr);
            auto* scroll = makeVerticalScrollArea(routePanel, routeDock, "routeProgramScrollArea");
            routeDock->setWidget(scroll);
        }
        if (auto* fleetDock = findChild<QDockWidget*>("fleetDock")) {
            tabifyDockWidget(fleetDock, routeDock);
            fleetDock->raise();
        }
    }

    setDockOptions(QMainWindow::AnimatedDocks
        | QMainWindow::AllowTabbedDocks
        | QMainWindow::AllowNestedDocks);
    setMinimumSize(900, 600);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);

    QFont compactFont = font();
    if (compactFont.pointSizeF() > 0.0) {
        compactFont.setPointSizeF(std::max(8.5, compactFont.pointSizeF() - 0.5));
        setFont(compactFont);
    }

    for (auto* group : findChildren<QGroupBox*>()) {
        if (auto* layout = group->layout()) {
            layout->setContentsMargins(6, 6, 6, 5);
            layout->setSpacing(4);
        }
    }

    setStyleSheet(R"(
        QMainWindow, QDockWidget {
            background: #0d141d;
            color: #d8e3ef;
        }
        QWidget {
            color: #d8e3ef;
        }
        QScrollArea, QScrollArea > QWidget > QWidget {
            background: #111a25;
        }
        QLabel {
            background: transparent;
            color: #cfdae7;
        }
        QGroupBox {
            margin-top: 8px;
            padding: 3px 4px 3px 4px;
            border: 1px solid #2a4056;
            border-radius: 5px;
            font-weight: 600;
            background: #101925;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 9px;
            padding: 0 5px;
            color: #a9bdd0;
        }
        QGroupBox#empireGroup { border-color: #4d5f82; }
        QGroupBox#planetGroup { border-color: #477660; }
        QGroupBox#fleetGroup { border-color: #43749a; }
        QGroupBox#productionGroup { border-color: #665b86; }
        QGroupBox#ordersGroup {
            border-color: #a37748;
            background: #171a20;
        }
        QGroupBox#ordersGroup::title { color: #e4b77d; }
        QGroupBox#routeSummaryGroup { border-color: #3f6684; }
        QGroupBox#routeWaypointGroup { border-color: #4a7797; }
        QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox {
            min-height: 18px;
            padding: 1px 5px;
            color: #e6eef7;
            background: #0b121b;
            border: 1px solid #2a4056;
            border-radius: 3px;
            selection-background-color: #315f88;
        }
        QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
            border: 1px solid #58a6e7;
        }
        QPushButton {
            min-height: 19px;
            padding: 2px 6px;
            color: #dbe8f4;
            background: #192838;
            border: 1px solid #304a63;
            border-radius: 3px;
        }
        QPushButton:hover {
            background: #20384d;
            border-color: #5ba8e6;
        }
        QPushButton:pressed {
            background: #142333;
        }
        QPushButton:disabled {
            color: #8294a7;
            background: #101821;
            border-color: #202f3d;
        }
        QToolButton#primaryTurnToolButton {
            min-height: 24px;
            padding-left: 12px;
            padding-right: 12px;
            font-weight: 700;
            color: #fff0dc;
            background: #5a3d25;
            border-color: #a8794b;
        }
        QToolButton#primaryTurnToolButton:hover {
            background: #704b2d;
            border-color: #d09b62;
        }
        QPushButton#routeAddButton {
            font-weight: 700;
            background: #183a52;
            border-color: #4f91bd;
        }
        QCheckBox {
            spacing: 6px;
            color: #cbd8e5;
        }
        QMenuBar, QMenu, QToolBar, QStatusBar {
            background: #101925;
            color: #d8e3ef;
        }
        QMenuBar::item:selected, QMenu::item:selected {
            background: #20384d;
        }
        QToolBar {
            spacing: 3px;
            padding: 3px;
            border-bottom: 1px solid #233446;
        }
        QToolButton {
            padding: 2px 6px;
            color: #dce8f4;
            background: #182635;
            border: 1px solid #2d4358;
            border-radius: 3px;
        }
        QToolButton:hover {
            background: #24415a;
            border-color: #5ba8e6;
        }
        QDockWidget::title {
            padding: 3px 6px;
            background: #152231;
            border-bottom: 1px solid #294057;
        }
        QMainWindow QTabBar {
            background: #090f16;
        }
        QMainWindow QTabBar::tab {
            min-width: 95px;
            min-height: 19px;
            padding: 3px 9px;
            margin-right: 2px;
            color: #9fb1c3;
            background: #111c28;
            border: 1px solid #2d4358;
            border-bottom: 2px solid #2d4358;
            border-top-left-radius: 4px;
            border-top-right-radius: 4px;
        }
        QMainWindow QTabBar::tab:hover:!selected {
            color: #e5eff8;
            background: #1b3042;
            border-color: #4f7899;
        }
        QMainWindow QTabBar::tab:selected {
            color: #ffffff;
            font-weight: 700;
            background: #274d69;
            border-color: #70b9e8;
            border-bottom: 3px solid #70b9e8;
        }
        QLabel#selectionDistance {
            padding: 2px 8px;
            color: #f0d59d;
            border-left: 1px solid #45566a;
        }
        QLabel#statusBarComms {
            padding: 2px 8px;
            color: #d5e0ed;
            border-left: 1px solid #45566a;
        }
        QScrollBar:vertical {
            width: 10px;
            margin: 0;
            background: #0c131c;
        }
        QScrollBar::handle:vertical {
            min-height: 28px;
            border-radius: 4px;
            background: #344b61;
        }
        QScrollBar::handle:vertical:hover {
            background: #496b89;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0;
        }
        QToolTip {
            color: #eef6ff;
            background: #182635;
            border: 1px solid #4b789c;
        }
    )");

    if (view_) {
        view_->viewport()->installEventFilter(this);
        connect(view_->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { queueMapLabelRefresh(); });
        connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { queueMapLabelRefresh(); });
        view_->setResizeAnchor(QGraphicsView::AnchorViewCenter);
        view_->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    }

    // Rare galaxy creation controls live in a menu rather than occupying prime
    // command-panel space for the entire game.
    auto* gameMenu = menuBar()->addMenu("&Game");
    auto* endTurnAction = new QAction("End Turn", this);
    endTurnAction->setObjectName("endTurnAction");
    endTurnAction->setToolTip("Resolve all submitted orders and advance to the next year");
    endTurnAction->setShortcuts({
        QKeySequence("Ctrl+Return"),
        QKeySequence("Ctrl+Enter"),
    });
    connect(endTurnAction, &QAction::triggered, this, [this] { endTurn(); });
    gameMenu->addAction(endTurnAction);
    auto* computerDecisionsAction = gameMenu->addAction("Computer decisions…");
    computerDecisionsAction->setObjectName("computerDecisionsAction");
    connect(computerDecisionsAction, &QAction::triggered, this, &MainWindow::openComputerDecisions);
    gameMenu->addSeparator();

    auto* newGalaxyAction = gameMenu->addAction("New galaxy…");
    newGalaxyAction->setObjectName("newGalaxyAction");
    newGalaxyAction->setShortcut(QKeySequence::New);
    connect(newGalaxyAction, &QAction::triggered, this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle("New Galaxy");
        auto* layout = new QVBoxLayout(&dialog);
        auto* form = new QFormLayout;
        auto* seed = new QLineEdit(seedEdit_->text(), &dialog);
        form->addRow("Seed", seed);
        layout->addLayout(form);
        auto* galaxy = new GalaxySetupWidget(galaxyConfig_, &dialog);
        layout->addWidget(galaxy);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(buttons);

        if (dialog.exec() != QDialog::Accepted) return;
        bool seedOk = false;
        seed->text().toULongLong(&seedOk);
        if (!seedOk) {
            statusBar()->showMessage("Galaxy seed must be an unsigned 64-bit integer", 3000);
            return;
        }
        seedEdit_->setText(seed->text());
        if (newGalaxy(galaxy->config(seed->text().toULongLong()))) fitGalaxyView();
    });

    auto* restartAction = gameMenu->addAction("Restart current galaxy");
    connect(restartAction, &QAction::triggered, this, [this] {
        if (newGalaxy()) fitGalaxyView();
    });

    auto* fleetMenu = menuBar()->addMenu("&Fleet");
    auto* summaryAction = fleetMenu->addAction("Fleet summary…");
    summaryAction->setObjectName("fleetSummaryAction");
    summaryAction->setShortcut(QKeySequence("Ctrl+Shift+F"));
    summaryAction->setToolTip("List all your fleets and show a selected fleet on the map");
    connect(summaryAction, &QAction::triggered, this, [this] { openFleetSummaryDialog(); });
    fleetMenu->addSeparator();
    auto* cargoAction = fleetMenu->addAction("Transfer cargo…");
    cargoAction->setObjectName("fleetTransferCargoAction");
    connect(cargoAction, &QAction::triggered, this, [this] { openCargoManifestDialog(); });
    auto* gateAction = fleetMenu->addAction("Transit stargate…");
    gateAction->setObjectName("fleetGateTransitAction");
    gateAction->setToolTip("Transfer a stationary unloaded fleet between two owned, equipped orbital gates.");
    connect(gateAction, &QAction::triggered, this, [this] { openGateTransit(); });
    auto* renameAction = fleetMenu->addAction("Rename fleet…");
    connect(renameAction, &QAction::triggered, this, [this] { openRenameFleetDialog(); });
    auto* mergeAction = fleetMenu->addAction("Merge fleets…");
    connect(mergeAction, &QAction::triggered, this, [this] { openMergeFleetsDialog(); });
    auto* splitAction = fleetMenu->addAction("Split fleet…");
    connect(splitAction, &QAction::triggered, this, [this] { openSplitFleetDialog(); });
    fleetMenu->addSeparator();
    auto* designerAction = fleetMenu->addAction("Ship designer…");
    designerAction->setObjectName("openShipDesignerAction");
    connect(designerAction, &QAction::triggered, this, [this] { openShipDesigner(); });
    auto* catalogAction=fleetMenu->addAction("Hull and equipment catalog…");
    catalogAction->setObjectName("openTechnologyCatalogAction");
    catalogAction->setIcon(toolbarIcon(ToolbarGlyph::Catalog));
    catalogAction->setToolTip("Browse all hulls and equipment, including locked entries and their requirements");
    connect(catalogAction,&QAction::triggered,this,[this]{openTechnologyCatalog();});
    auto* templatesAction = fleetMenu->addAction("Colony development templates…");
    templatesAction->setObjectName("openColonyTemplatesAction");
    connect(templatesAction, &QAction::triggered, this, [this] { openColonyTemplates(); });

    auto* dialogToolbar = addToolBar("Main");
    dialogToolbar->setObjectName("dialogToolbar");
    dialogToolbar->setMovable(false);
    dialogToolbar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    dialogToolbar->addAction(endTurnAction);
    dialogToolbar->addSeparator();
    if (auto* turnButton = qobject_cast<QToolButton*>(dialogToolbar->widgetForAction(endTurnAction))) {
        turnButton->setObjectName("primaryTurnToolButton");
    }

    auto* designerToolAction = dialogToolbar->addAction("Designer");
    designerToolAction->setObjectName("openShipDesignerToolAction");
    designerToolAction->setToolTip("Open the graphical Ship Designer");
    connect(designerToolAction, &QAction::triggered, this, [this] { openShipDesigner(); });
    auto* catalogToolAction=dialogToolbar->addAction(toolbarIcon(ToolbarGlyph::Catalog),"Catalog");
    catalogToolAction->setObjectName("openTechnologyCatalogToolAction");
    catalogToolAction->setToolTip(catalogAction->toolTip());
    connect(catalogToolAction,&QAction::triggered,this,[this]{openTechnologyCatalog();});

    auto* researchToolAction = dialogToolbar->addAction("Research");
    researchToolAction->setObjectName("openResearchToolAction");
    researchToolAction->setToolTip("Open research allocation and the ordered technology plan in a separate window");
    connect(researchToolAction, &QAction::triggered, this, [this] { openResearchDialog(); });
    auto* templatesToolAction = dialogToolbar->addAction("Colony plans");
    templatesToolAction->setObjectName("openColonyTemplatesToolAction");
    connect(templatesToolAction, &QAction::triggered, this, [this] { openColonyTemplates(); });

    auto* historyToolAction = dialogToolbar->addAction("History");
    historyToolAction->setObjectName("openEmpireHistoryToolAction");
    historyToolAction->setToolTip("Open empire history and graphs in a separate window");
    connect(historyToolAction, &QAction::triggered, this, [this] { openEmpireHistory(); });
    auto* ordersAction = dialogToolbar->addAction("Orders");
    ordersAction->setObjectName("openTurnOrdersAction");
    ordersAction->setToolTip("Review all orders queued for this turn across your empire");
    connect(ordersAction, &QAction::triggered, this, [this] {
        if (auto* dialog = findChild<QDialog*>("turnOrdersDialog")) {
            dialog->show();
            dialog->raise();
            dialog->activateWindow();
        }
    });

    dialogToolbar->addSeparator();

    auto* summaryToolAction = dialogToolbar->addAction("Fleets");
    summaryToolAction->setObjectName("fleetSummaryToolAction");
    summaryToolAction->setToolTip(summaryAction->toolTip());
    connect(summaryToolAction, &QAction::triggered, summaryAction, &QAction::trigger);

    auto* cargoToolAction = dialogToolbar->addAction("Cargo");
    cargoToolAction->setObjectName("fleetTransferCargoToolAction");
    refreshCargoTransferControls();
    connect(cargoToolAction, &QAction::triggered, this, [this] { openCargoManifestDialog(); });

    auto* mergeToolAction = dialogToolbar->addAction("Merge");
    mergeToolAction->setToolTip("Merge co-located friendly fleets");
    connect(mergeToolAction, &QAction::triggered, this, [this] { openMergeFleetsDialog(); });

    auto* splitToolAction = dialogToolbar->addAction("Split");
    splitToolAction->setToolTip("Split ships from the selected fleet");
    connect(splitToolAction, &QAction::triggered, this, [this] { openSplitFleetDialog(); });
    dialogToolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    dialogToolbar->setIconSize(QSize(18, 18));
    const std::array tools{endTurnAction, designerToolAction, researchToolAction, templatesToolAction,
        historyToolAction, ordersAction, summaryToolAction, cargoToolAction, mergeToolAction, splitToolAction};
    const std::array glyphs{ToolbarGlyph::EndTurn, ToolbarGlyph::Designer, ToolbarGlyph::Research, ToolbarGlyph::Plans,
        ToolbarGlyph::History, ToolbarGlyph::Orders, ToolbarGlyph::Fleets, ToolbarGlyph::Cargo, ToolbarGlyph::Merge, ToolbarGlyph::Split};
    for (std::size_t i = 0; i < tools.size(); ++i) tools[i]->setIcon(toolbarIcon(glyphs[i]));

    auto* mapToolbar = addToolBar("Map view");
    mapToolbar->setObjectName("mapViewToolbar");
    mapToolbar->setMovable(false);

    auto* zoomOut = mapToolbar->addAction("−");
    zoomOut->setToolTip("Zoom out (mouse wheel also zooms)");
    zoomOut->setShortcut(QKeySequence::ZoomOut);
    connect(zoomOut, &QAction::triggered, this, [this] { zoomMap(1.0 / 1.22); });

    auto* zoomIn = mapToolbar->addAction("+");
    zoomIn->setToolTip("Zoom in (mouse wheel also zooms)");
    zoomIn->setShortcut(QKeySequence::ZoomIn);
    connect(zoomIn, &QAction::triggered, this, [this] { zoomMap(1.22); });

    auto* fit = mapToolbar->addAction("Fit galaxy");
    fit->setToolTip("Fit the whole generated galaxy into the map viewport");
    fit->setShortcut(Qt::Key_Home);
    connect(fit, &QAction::triggered, this, [this] { fitGalaxyView(); });

    mapToolbar->addSeparator();
    auto* sensorRangesAction = mapToolbar->addAction("Sensors");
    sensorRangesAction->setObjectName("showSensorRangesAction");
    sensorRangesAction->setCheckable(true);
    sensorRangesAction->setChecked(sensorRangesCheck_->isChecked());
    sensorRangesAction->setToolTip("Show active ship scanners (blue) and planetary radar (green); use the arrow for passive and emission ranges");
    connect(sensorRangesAction, &QAction::toggled, sensorRangesCheck_, &QCheckBox::setChecked);
    connect(sensorRangesCheck_, &QCheckBox::toggled, sensorRangesAction, &QAction::setChecked);
    mapToolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    mapToolbar->setIconSize(QSize(18, 18));
    zoomOut->setIcon(toolbarIcon(ToolbarGlyph::ZoomOut));
    zoomIn->setIcon(toolbarIcon(ToolbarGlyph::ZoomIn));
    fit->setIcon(toolbarIcon(ToolbarGlyph::Fit));
    sensorRangesAction->setIcon(toolbarIcon(ToolbarGlyph::Sensors));
    auto* sensorRangesMenu = new QMenu(mapToolbar);
    auto* extraRangesAction = sensorRangesMenu->addAction("Passive and emission ranges");
    extraRangesAction->setObjectName("showPassiveEmissionRangesAction");
    extraRangesAction->setCheckable(true);
    extraRangesAction->setToolTip("Also show passive hull detection (gold) and reception of other ships' emissions (violet)");
    connect(extraRangesAction, &QAction::toggled, this, [this] { rebuildScene(false); });
    if (auto* button = qobject_cast<QToolButton*>(mapToolbar->widgetForAction(sensorRangesAction))) {
        button->setMenu(sensorRangesMenu);
        button->setPopupMode(QToolButton::MenuButtonPopup);
    }

    // Stars! style selection range stays in one fixed status-bar location.
    auto* selectionDistance = new QLabel(statusBar());
    selectionDistance->setObjectName("selectionDistance");
    statusBar()->addPermanentWidget(selectionDistance);

    auto updateCommandContext = [this, selectionDistance, planetInfo, fleetInfo, endTurnAction] {
        endTurnAction->setText(endTurnButton_->text());
        endTurnAction->setEnabled(endTurnButton_->isEnabled());
        if (planetInfo) planetInfo->setText(selectedPlanetPanelSummary());
        if (fleetInfo) fleetInfo->setText(selectedFleetPanelSummary());
        refreshFleetCompositionTable();

        static const GameState emptyState;
        const auto& environmentState = find_player(state_, pendingOrders_.player)
            ? receivedPlayerState() : emptyState;
        const auto* environmentStar = selectedStar();
        const auto* environmentPlanet = environmentStar ? find_planet_at_star(environmentState, environmentStar->id) : nullptr;
        const bool environmentKnown = environmentPlanet && environmentStar
            && (environmentPlanet->owner == pendingOrders_.player
                || survey_level(environmentState, pendingOrders_.player, environmentStar->id) >= SurveyLevel::OrbitalSurvey);
        if (planetEnvironmentPanel_) planetEnvironmentPanel_->setVisible(environmentKnown);
        if (environmentKnown) {
            const auto* player = find_player(environmentState, pendingOrders_.player);
            const auto race = player ? player->race : RaceProfile{};
            const auto raceName = player
                ? QString::fromStdString(player->name)
                : QString("Terrans");
            const auto setEnvironmentBar = [&raceName](
                                               QProgressBar* bar,
                                               std::uint8_t value,
                                               RaceEnvironmentRange habitable,
                                               const QString& text) {
                if (!bar) return;
                bar->setValue(value);
                if (auto* ranged = dynamic_cast<EnvironmentRangeBar*>(bar)) {
                    ranged->setHabitableRange(habitable);
                }
                const bool inside = value >= habitable.minimum && value <= habitable.maximum;
                bar->setToolTip(
                    QString("%1: %2 / 100\nNatural range for %3: %4–%5 (%6)")
                        .arg(text)
                        .arg(static_cast<int>(value))
                        .arg(raceName)
                        .arg(static_cast<int>(habitable.minimum))
                        .arg(static_cast<int>(habitable.maximum))
                        .arg(inside ? "inside" : "outside"));
            };
            const auto effectiveEnvironment = engineered_environment(*environmentPlanet);
            setEnvironmentBar(planetTemperatureBar_, effectiveEnvironment.temperature,
                race.habitableTemperature,
                "Temperature (50 is temperate)");
            setEnvironmentBar(planetGravityBar_, effectiveEnvironment.gravity,
                race.habitableGravity,
                "Gravity (50 is Earth-like)");
            setEnvironmentBar(planetRadiationBar_, effectiveEnvironment.radiation,
                race.habitableRadiation,
                "Radiation (higher is more severe)");
            if (auto* label = findChild<QLabel*>("planetTerraformingPotential")) {
                if (native_orbital_race(environmentState, pendingOrders_.player)) {
                    const auto safety = known_planet_habitability(environmentState, pendingOrders_.player, environmentPlanet->id);
                    label->setText(QString("Orbital radiation safety: %1%").arg(safety.value_or(0)));
                    label->setToolTip("Radiation screens protect station residents from stellar radiation. Surface temperature, gravity and terraforming do not affect orbital radiation.");
                    for (auto* bar : {planetTemperatureBar_, planetGravityBar_, planetRadiationBar_})
                        if (bar) bar->setToolTip("Surface environment only; this civilization lives aboard orbital stations.");
                } else if (player && player->race.environmentBased) {
                    const auto limits = terraforming_limits(environmentState, pendingOrders_.player);
                    const auto potential = terraforming_potential(environmentState, pendingOrders_.player, *environmentPlanet);
                    const auto current = player_planet_habitability(environmentState, pendingOrders_.player, *environmentPlanet, state_.turn);
                    const auto maximum = player_planet_habitability(environmentState, pendingOrders_.player, potential, state_.turn);
                    label->setText(maximum > current
                        ? QString("Hab %1% → %2% with terraforming").arg(current).arg(maximum)
                        : QString("Hab %1%").arg(current));
                    if(surface_sheltered(*environmentPlanet))label->setText(QString("Last reported surface transformation: %1 / %2 supported years. Residents sheltered; surface economy and growth suspended.")
                        .arg(environmentPlanet->engineering.transformation.years).arg(kTransformationYears));
                    if(environmentPlanet->engineering.kind!=PlanetaryEngineeringKind::None) label->setText(label->text()
                        + QString(" • %1: %2%, %3").arg(QString::fromStdString(engineering_name(environmentPlanet->engineering.kind)))
                            .arg(environmentPlanet->engineering.work*100/engineering_work(environmentPlanet->engineering.kind))
                            .arg(environmentPlanet->engineering.kind==PlanetaryEngineeringKind::RadicalTransformation && environmentPlanet->engineering.transformation.phase==TransformationPhase::Complete?"permanent result":environmentPlanet->engineering.kind==PlanetaryEngineeringKind::WormholeExperiment && environmentPlanet->engineering.experiment.openedTurn?"spent experiment":environmentPlanet->engineering.operational?"operating":"inactive / under construction"));
                    label->setToolTip(QString("Current technology: T ±%1 / G ±%2 / R ±%3 from natural values.\nEach change costs %4 production. Potential assumes current technology and stellar conditions.")
                        .arg(limits.temperature).arg(limits.gravity).arg(limits.radiation).arg(kTerraformingCost));
                    const auto natural = environmentPlanet->naturalEnvironment.value_or(environmentPlanet->environment);
                    const std::array<QProgressBar*, 3> bars{planetTemperatureBar_, planetGravityBar_, planetRadiationBar_};
                    const std::array<int, 3> original{natural.temperature, natural.gravity, natural.radiation};
                    const auto effectivePotential = engineered_environment(potential);
                    const std::array<int, 3> target{effectivePotential.temperature, effectivePotential.gravity, effectivePotential.radiation};
                    for (std::size_t axis = 0; axis < bars.size(); ++axis)
                        if (bars[axis]) bars[axis]->setToolTip(bars[axis]->toolTip()
                            + QString("\nNatural value: %1 / 100\nPotential value: %2 / 100").arg(original[axis]).arg(target[axis]));
                } else { label->clear(); label->setToolTip({}); }
            }
        }

        auto status = selectedObjectDistanceSummary();
        if (const auto* selected = selectedStar()) {
            const auto age = system_intel_age(environmentState, pendingOrders_.player, selected->id);
            status += age
                ? (*age == 0
                    ? " • Intel: current"
                    : QString(" • Intel: %1 year%2 old")
                          .arg(static_cast<qulonglong>(*age)).arg(*age == 1 ? "" : "s"))
                : " • Intel: never scanned";
        }
        selectionDistance->setText(status);
    };
    updateCommandContext();
    auto* contextTimer = new QTimer(this);
    contextTimer->setSingleShot(true);
    contextTimer->setInterval(0);
    connect(contextTimer, &QTimer::timeout, this, updateCommandContext);
    connect(this, &MainWindow::controlsChanged, contextTimer, [contextTimer] { contextTimer->start(); });
}

void MainWindow::zoomMap(double factor)
{
    if (!view_ || factor <= 0.0) return;

    const double current = std::abs(view_->transform().m11());
    if (current <= 0.000001) return;

    constexpr double kMinScale = 0.18;
    constexpr double kMaxScale = 8.0;
    const double target = std::clamp(current * factor, kMinScale, kMaxScale);
    if (std::abs(target - current) < 0.000001) return;

    view_->scale(target / current, target / current);
    refreshMapLabels();
    statusBar()->showMessage(QString("Map zoom ×%1").arg(target, 0, 'f', 2), 1000);
}

void MainWindow::fitGalaxyView()
{
    if (!view_ || !scene_) return;
    view_->fitInView(scene_->sceneRect().adjusted(-12.0, -12.0, 12.0, 12.0), Qt::KeepAspectRatio);
    refreshMapLabels();
    statusBar()->showMessage("Galaxy fitted to map viewport", 1000);
}

void MainWindow::refreshDockOnContextChange(QDockWidget* dock, std::function<void()> refresh)
{
    connect(this, &MainWindow::routeProgramContextChanged, dock, [dock, refresh] {
        if (!dock->isHidden()) refresh();
    });
    connect(dock, &QDockWidget::visibilityChanged, dock, [refresh](bool visible) {
        if (visible) refresh();
    });
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (!shuttingDown_ && view_ && watched == view_->viewport()
        && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton
            || (mouse->button() == Qt::RightButton && event->type() == QEvent::MouseButtonPress)) {
            if (auto* item = mapObjectAtViewportPosition(mouse->position().toPoint())) {
                auto kind = item->data(1).toInt();
                const auto id = static_cast<std::uint32_t>(item->data(0).toUInt());
                const bool quick = mouse->button() == Qt::RightButton;
                const bool target = quick || routeProgramMapTargetPickActive_;
                const auto fleets = item->data(2).toList();
                if ((kind == kMapItemOrbit && !quick) || (kind == 2 && fleets.size() > 1)) {
                    showMapFleetPicker(fleets, mouse->position().toPoint(), target, quick || routeProgramAppendPickedWaypoint_);
                    return true;
                }
                if (kind == kMapItemOrbit) kind = 1;
                const auto previousRender = renderedPlanningRevision_;
                if (mouse->button() == Qt::RightButton || routeProgramMapTargetPickActive_) {
                    const bool append=quick || routeProgramAppendPickedWaypoint_;
                    if (!selectRouteProgramMapTarget(kind, id)) return true;
                    cancelRouteProgramMapTargetPick();
                    if (append)
                        emit routeProgramQuickTargetRequested(kind, id);
                } else {
                    const bool star = kind == 1;
                    if (!selectWorkspaceObject(kind, id, !star)) return true;
                    if (star) emit routeProgramMapTargetPicked(kind, id);
                }
                // An accepted quick waypoint already shows the selected
                // system and programme. A rejected one still needs highlights.
                if (previousRender == renderedPlanningRevision_)
                    queueMapSelectionRebuild();
                return true;
            }
            if (routeProgramMapTargetPickActive_ && mouse->button() == Qt::LeftButton) {
                const auto position = view_->mapToScene(mouse->position().toPoint());
                const bool append=routeProgramAppendPickedWaypoint_;
                cancelRouteProgramMapTargetPick();
                emit routeProgramMapPositionPicked(position.x(), position.y());
                if(append)emit routeProgramQuickTargetRequested(4,0);
                else statusBar()->showMessage("Waypoint coordinates selected; press Add waypoint to confirm");
                return true;
            }
        }
    }
    if (!shuttingDown_ && view_ && watched == view_->viewport() && event->type() == QEvent::Resize)
        queueMapLabelRefresh();
    if (!shuttingDown_ && view_ && watched == view_->viewport() && event->type() == QEvent::Wheel) {
        const auto* wheel = static_cast<QWheelEvent*>(event);
        const int delta = wheel->angleDelta().y() != 0
            ? wheel->angleDelta().y()
            : wheel->pixelDelta().y();
        if (delta != 0) {
            zoomMap(delta > 0 ? 1.18 : 1.0 / 1.18);
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
#ifdef SUNS_NETWORK_PLAY
    if (!preserveNetworkDraft()) {
        event->ignore();
        return;
    }
#endif
    setMapExpanded(false);
    shuttingDown_ = true;
    mapSelectionRebuildPending_ = false;

    const auto timers = findChildren<QTimer*>();
    for (auto* timer : timers) timer->stop();

    if (scene_) scene_->disconnect(this);
    if (view_) {
        view_->viewport()->removeEventFilter(this);
        view_->setScene(nullptr);
    }

    if (!QCoreApplication::arguments().contains("--smoke-test")) {
        QSettings settings("SunsProject", "Suns");
        settings.setValue("workspace/geometry", saveGeometry());
        settings.setValue("workspace/docks", saveState(workspaceLayoutVersion));
    }

    QMainWindow::closeEvent(event);
}

} // namespace suns
