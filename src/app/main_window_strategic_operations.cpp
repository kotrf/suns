#include "main_window.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/communications.hpp"
#include "suns/reconnaissance.hpp"

#include <QComboBox>
#include <QCheckBox>
#include <QGraphicsScene>
#include <QGraphicsEllipseItem>
#include <QGraphicsTextItem>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionButton>
#include <QTimer>
#include <QVBoxLayout>
#include <memory>

namespace suns {
namespace {
// Retain native checkbox interaction and focus, but make the indicator legible
// on the dark fleet panel in both enabled and disabled states.
class FleetCheckBox : public QCheckBox {
public:
    using QCheckBox::QCheckBox;
protected:
    void paintEvent(QPaintEvent* event) override
    {
        QCheckBox::paintEvent(event);
        QStyleOptionButton option;
        initStyleOption(&option);
        const QRectF box=style()->subElementRect(QStyle::SE_CheckBoxIndicator,&option,this);
        const bool enabled=isEnabled(), checked=isChecked();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(enabled ? "#89b6d5" : "#607b90"),1.0));
        painter.setBrush(QColor(checked ? (enabled ? "#286b9a" : "#314d65") : "#0b121b"));
        painter.drawRoundedRect(box.adjusted(0.5,0.5,-0.5,-0.5),2,2);
        if(checked) {
            QPainterPath tick;
            tick.moveTo(box.left()+box.width()*0.22,box.top()+box.height()*0.52);
            tick.lineTo(box.left()+box.width()*0.43,box.top()+box.height()*0.73);
            tick.lineTo(box.left()+box.width()*0.79,box.top()+box.height()*0.29);
            painter.setPen(QPen(QColor(enabled ? "#ffffff" : "#d3e3f0"),2.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            painter.drawPath(tick);
        }
    }
};
}

void MainWindow::installStrategicOperations()
{
    auto* scroll = findChild<QScrollArea*>("fleetOrdersScrollArea");
    auto* root = scroll ? scroll->widget() : nullptr;
    auto* layout = root ? qobject_cast<QVBoxLayout*>(root->layout()) : nullptr;
    if (!layout || findChild<QGroupBox*>("strategicOperationsGroup")) return;
    auto* group = new QGroupBox("Fleet emissions", root);
    group->setObjectName("strategicOperationsGroup");
    auto* body = new QVBoxLayout(group); body->setContentsMargins(5,5,5,5); body->setSpacing(3);
    auto* row = new QHBoxLayout;
    auto* mode = new QComboBox(group); mode->setObjectName("fleetEmissionModeCombo");
    mode->addItems({"Standard", "Passive", "Radio silence"});
    auto* years = new QSpinBox(group); years->setObjectName("radioSilenceYears");
    years->setRange(1,100); years->setValue(5); years->setSuffix(" yr");
    years->setToolTip("Radio silence ends automatically after this many years. Incoming commands can arrive while the transmitter is off; outgoing reports wait for a permitted transmission or local exchange with a friendly orbital colony.");
    auto* interval=new QSpinBox(group); interval->setObjectName("emissionBurstInterval"); interval->setRange(0,100);
    interval->setSpecialValueText("No bursts"); interval->setSuffix(" yr"); interval->setToolTip("One-year communication window every N years, beginning N years after this order. Finite wake-up remains the failsafe.");
    auto* scan=new FleetCheckBox("Active scan in window",group); scan->setObjectName("activeEmissionBurst");
    scan->setToolTip("Radio silence: enable active sensors and jamming during each scheduled one-year communication window. Requires a window interval above zero. Between windows the fleet listens passively.");
    auto* arrival=new FleetCheckBox("Wake on arrival",group); arrival->setObjectName("emissionWakeOnArrival");
    arrival->setToolTip("Radio silence: return to Standard on arrival at any route waypoint, including intermediate waypoints. The return is permanent until another emission order.");
    auto* encounter = new FleetCheckBox("Wake on contact or combat", group);
    encounter->setObjectName("emissionWakeOnContactOrCombat");
    encounter->setToolTip("Return to Standard when this fleet's own sensors detect a foreign hull or the fleet survives a space battle.");
    auto* setMode = new QPushButton("Set", group); setMode->setObjectName("setFleetEmissionMode");
    row->addWidget(mode,1); row->addWidget(years); row->addWidget(setMode); body->addLayout(row);
    row = new QHBoxLayout;
    row->addWidget(new QLabel("Communication window", group));
    row->addWidget(interval);
    body->addLayout(row);
    body->addWidget(scan);
    body->addWidget(arrival);
    body->addWidget(encounter);
    auto* contacts=new QPushButton("Intelligence…",group); contacts->setObjectName("openReconnaissance"); body->addWidget(contacts);
    connect(contacts,&QPushButton::clicked,this,&MainWindow::openReconnaissance);
    auto* deception = new FleetCheckBox("Broadcast decoy signatures (jammer)",group);
    deception->setObjectName("fleetDeceptionCheck"); body->addWidget(deception);
    deception->setToolTip("Requires a jammer and Standard mode. Creates an ambiguous false signal area. Tachyon receivers can reject it; broadcasting may also expose your real emission area.");
    auto* summary = new QLabel(group); summary->setObjectName("strategicMissionSummary");
    summary->setWordWrap(true); summary->setTextFormat(Qt::PlainText); body->addWidget(summary);

    mode->setToolTip("Choose a mode, then press Set to queue an emission order. Standard: active scans, jamming and transmissions. Passive: receive commands and listen, with no automatic long-range transmissions. Radio silence: the same listening posture with scheduled transmission/scan windows and wake-up. All modes receive commands with normal propagation delay and share full status locally with a friendly populated colony in orbit; the colony forwards it over its own link. Other radars can still detect silent hulls.");
    layout->insertWidget(layout->count() - 1, group);
    connect(setMode,&QPushButton::clicked,this,[this,mode,years,deception,interval,scan,arrival,encounter] {
        const auto* fleet = selectedFleet(); if (!fleet || fleet->owner != pendingOrders_.player) return;
        ElectronicsProgram e{EmissionMode(mode->currentIndex()), mode->currentIndex() == 2 ? state_.turn + years->value() : 0};
        e.deception = mode->currentIndex() == 0 && deception->isChecked();
        if(e.mode==EmissionMode::RadioSilence) {
            e.burstInterval=std::uint8_t(interval->value()); e.firstBurstTurn=e.burstInterval?state_.turn+e.burstInterval:0;
            e.activeBurst=e.burstInterval && scan->isChecked(); e.wakeOnArrival=arrival->isChecked();
            e.wakeOnContactOrCombat = encounter->isChecked();
        }
        if(!electronics_program_valid(e)) return;
        appendPendingOrder(SetFleetElectronicsOrder{fleet->id,e},QString("%1: %2").arg(QString::fromStdString(fleet->name),mode->currentText()));
    });
    auto selected = std::make_shared<FleetId>(0);
    auto selectedTurn = std::make_shared<std::uint64_t>(0);
    auto refresh = [this,mode,years,setMode,summary,selected,selectedTurn,deception,interval,scan,arrival,encounter] {
        if (shuttingDown_) return;
        const auto* fleet = selectedFleet();
        const bool owned = fleet && fleet->owner == pendingOrders_.player;
        mode->setEnabled(owned); setMode->setEnabled(owned);
        years->setEnabled(owned && mode->currentIndex() == 2);
        interval->setEnabled(owned && mode->currentIndex()==2); arrival->setEnabled(owned && mode->currentIndex()==2);
        encounter->setEnabled(owned && mode->currentIndex() == 2);
        scan->setEnabled(owned && mode->currentIndex()==2 && interval->value()>0);
        if(owned && mode->currentIndex()==2 && interval->value()>years->value()) setMode->setEnabled(false);
        if (!owned) { deception->setEnabled(false); summary->setText("Select your fleet."); return; }
        const auto known = fleet_player_view(state_, *fleet);
        bool jammer = false;
        for (const auto& stack : fleet_ship_stacks(known)) if (const auto* design = find_ship_design(state_,stack.design))
            for (auto component : design->components) jammer |= component_spec(component).jammingPercent > 0;
        deception->setEnabled(jammer && mode->currentIndex() == 0);
        if (*selected != fleet->id || *selectedTurn != state_.turn) {
            *selected = fleet->id;
            *selectedTurn = state_.turn;
            mode->setCurrentIndex(int(known.electronics.mode));
            deception->setChecked(known.electronics.deception);
            interval->setValue(known.electronics.burstInterval); scan->setChecked(known.electronics.activeBurst);
            arrival->setChecked(known.electronics.wakeOnArrival);
            encounter->setChecked(known.electronics.wakeOnContactOrCombat);
        }
        const auto emissionName=[](EmissionMode m) { return m==EmissionMode::RadioSilence ? "Radio silence" : m==EmissionMode::Passive ? "Passive" : "Standard"; };
        QString text = QString("Last onboard report, year %1: Activity: %2 • Emissions: %3 • Cloak %4% • %5")
            .arg(qulonglong(confirmed_fleet_telemetry(state_,*fleet).observedTurn))
            .arg(QString::fromStdString(fleet_task_name(known.task)), emissionName(known.electronics.mode))
            .arg(fleet_cloak_fraction(state_,known)*100,0,'f',0)
            .arg(fleet_active_sensors(known,state_.turn) ? "Active scan window" : "Passive listening");
        if (fleet_has_area_jammer(state_, known))
            text += QString("\nArea Jammer %1 at last onboard report. Radius %2 ly. Hostile detection range −%3%.")
                .arg(fleet_area_jammer_active(state_, known, confirmed_fleet_telemetry(state_, *fleet).observedTurn) ? "active" : "inactive")
                .arg(kAreaJammerRangeLy).arg(kAreaJammerSensorReduction * 100);
        if (fleet_sensor_interference_factor(receivedPlayerState(), known) < 1)
            text += "\nCountermeasure Array halves the fleet's sensor interference.";
        if (known.electronics.resumeTurn) text += QString(" • wake year %1").arg(qulonglong(known.electronics.resumeTurn));
        if(known.electronics.burstInterval) text+=QString(" • window every %1 yr, first %2%3").arg(known.electronics.burstInterval)
            .arg(qulonglong(known.electronics.firstBurstTurn)).arg(known.electronics.activeBurst?" (active scan)":" (comms only)");
        if(known.electronics.wakeOnArrival) text+=" • wake on arrival";
        if (known.electronics.wakeOnContactOrCombat) text += " • wake on contact or combat";
        const SetFleetElectronicsOrder* pendingEmission=nullptr;
        for(const auto& order:pendingOrders_.orders)
            if(const auto* e=std::get_if<SetFleetElectronicsOrder>(&order); e && e->fleet==fleet->id) pendingEmission=e;
        if(pendingEmission) text+=QString("\nQueued emission order: %1. Applies after End Turn and command delivery.")
            .arg(emissionName(pendingEmission->program.mode));
        else if(mode->currentIndex()!=int(known.electronics.mode))
            text+="\nEmission selection is a draft. Press Set to queue it.";
        text+="\nProgram work with Route → On arrival. Stop cancels work and travel; emissions use Set. Command reception stays on while silent; reports wait for transmission or friendly orbital exchange.";
        const auto& statuses = receivedPlayerState().players.front().sensorStatus;
        const auto status=std::find_if(statuses.begin(),statuses.end(),[&](const auto& s){return s.fleet==known.id;});
        if(status!=statuses.end()) text+=QString("\nReceived sensor status, year %1: interference %2%; active %3 / passive baseline %4 / emission reception %5 ly.")
            .arg(qulonglong(status->observedTurn)).arg(status->interferencePercent).arg(status->activeRange,0,'f',0)
            .arg(status->passiveRange,0,'f',0).arg(status->emissionRange,0,'f',0);
        else text+="\nNo received sensor-quality measurement yet. Nominal fitted ranges remain estimates.";
        if (status != statuses.end() && status->fastLinkJammed) text += "\nFast radio was jammed at the reported position.";

        summary->setText(text);
    };
    auto* timer = new QTimer(this); timer->setSingleShot(true);
    connect(timer,&QTimer::timeout,this,refresh);
    connect(mode,&QComboBox::currentIndexChanged,this,[timer] { timer->start(0); });
    connect(interval,qOverload<int>(&QSpinBox::valueChanged),this,[timer]{timer->start(0);});
    connect(years,qOverload<int>(&QSpinBox::valueChanged),this,[timer]{timer->start(0);});
    connect(this,&MainWindow::routeProgramContextChanged,this,[timer,selected](bool reset) {
        if(reset) *selected=0; // A loaded/new session can reuse both fleet ID and year.
        timer->start(0);
    });
    refresh();
}

void MainWindow::renderStrategicObjects()
{
    const auto* player = find_player(state_,pendingOrders_.player); if (!player) return;
    for (const auto& c : receivedPlayerState().players.front().enemyContacts) if (!c.lost) {
        const auto age=state_.turn>c.lastSeenTurn?state_.turn-c.lastSeenTurn:0;
        if(c.uncertainty<=0 && !age) continue;
        const double radius=std::max(2.0,c.uncertainty);
        QPen pen(QColor(age?"#8b9eae":"#d2a963")); pen.setCosmetic(true); pen.setStyle(Qt::DotLine);
        auto* area=scene_->addEllipse(c.position.x-radius,c.position.y-radius,radius*2,radius*2,pen);
        area->setZValue(-10); area->setAcceptedMouseButtons(Qt::NoButton);
        area->setToolTip(QString("%1 contact %2 • last seen year %3 • age %4 • uncertainty %5 ly. Current position unknown.")
            .arg(contact_quality_name(c.quality)).arg(c.fleet).arg(qulonglong(c.lastSeenTurn)).arg(qulonglong(age)).arg(c.uncertainty));
        if(c.quality==ContactQuality::Probable) {
            auto* label=scene_->addText(QString("? contact %1").arg(c.fleet)); label->setDefaultTextColor(QColor("#d2a963"));
            label->setFlag(QGraphicsItem::ItemIgnoresTransformations); label->setPos(c.position.x+radius,c.position.y);
            label->setAcceptedMouseButtons(Qt::NoButton); label->setToolTip(area->toolTip());
        }
    }
    for (const auto& intel : player->strategicIntel) {
        if (intel.type == StrategicObjectKind::Emission && intel.deliveryTurn != state_.turn) continue;
        if (intel.type == StrategicObjectKind::Wreck && intel.quantity <= state_.turn) continue;
        QColor color = intel.type == StrategicObjectKind::Emission ? QColor("#d2a963")
            : intel.type == StrategicObjectKind::Wreck ? QColor("#b38de0")
            : intel.owner == player->id ? QColor("#74c795") : QColor("#d97979");
        QPen pen(color); pen.setCosmetic(true); pen.setStyle(Qt::DashLine); pen.setWidthF(0.8);
        const double radius = std::max(2.0,intel.radius);
        auto* circle = scene_->addEllipse(intel.position.x-radius,intel.position.y-radius,radius*2,radius*2,pen);
        circle->setZValue(-12); circle->setAcceptedMouseButtons(Qt::NoButton);
        circle->setToolTip(intel.type == StrategicObjectKind::Emission ? QString("Unidentified %1 emission area, uncertainty %2 ly; emitted year %3; intercepted year %4; received year %5. Emission-time position; current source unknown.%6%7")
            .arg(intel.emission ? (intel.emission->channel==SignalChannel::Slow?"slow-channel":"fast-channel") : "legacy")
            .arg(intel.radius).arg(qulonglong(intel.emission?intel.emission->emittedTurn:intel.observedTurn))
            .arg(qulonglong(intel.observedTurn)).arg(qulonglong(intel.deliveryTurn))
            .arg(intel.emission && intel.emission->activity != SignalActivity::Unclassified
                ? QString("\nObserved pattern — %1.").arg(signal_activity_name(intel.emission->activity)) : QString{})
            .arg(intel.radius == kLocalizedEmissionRadiusLy ? "\nReceiver bearings combined." : "")
            : intel.type == StrategicObjectKind::Wreck ? QString("%1 wreck %2 — recover within 10 ly; expires year %3; observed year %4")
                .arg(intel.kind == 1 ? "Mineral" : "Scientific").arg(intel.id).arg(intel.quantity,0,'f',0).arg(qulonglong(intel.observedTurn))
            : QString("%1 minefield %2 — %3 mines, safe Warp %4; observed year %5").arg(intel.kind == 1 ? "Heavy" : intel.kind == 2 ? "Speed trap" : "Standard")
                .arg(intel.id).arg(intel.quantity,0,'f',0).arg(minefield_safe_warp(intel.kind)).arg(qulonglong(intel.observedTurn)));
    }
}
}
