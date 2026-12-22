# Player knowledge and Turn Messages

## Frozen planetary evidence (save v83)

Basic scans retain only their observed rough Hab estimate. Orbital-quality
observations freeze the planetary axes, natural baseline and scalar legacy Hab
in both in-flight reports and received knowledge. Foreign terraforming never
changes a player's view, AI inputs or exported turn before another report arrives.
Characterized stellar cycles can still forecast Hab from those received axes;
contamination continues to use separately received aftermath estimates.

Survey depth is cumulative, while dynamic ownership/environment use the newest
orbital-quality observation. Coalescing requires dominance in observation date
as well as depth and delivery time. Old deep surveys cannot erase newer orbital
facts; a newly delivered exact survey keeps its own date even after a newer rough
scan. Observation order and fleet storage order do not change the result.

v82 and earlier saves remain readable. They contain no reconstructible foreign
environment evidence, so a fresh scan is required for missing Hab/axes; loading
never fills that gap from the current host planet. Existing received player-file
Hab projections remain readable. The order format remains v29.

Suns! keeps simulation truth separate from what an empire has actually learned. The player-knowledge layer currently carries system surveys and operational reports from fleets and colonies.

## Survey reports

A scanner physically observing a system does not directly mutate player knowledge. It creates a `PendingSurveyReport` with a survey level, stable subject IDs, the observation turn, its source fleet (or zero for a colony sensor) and a deterministic delivery turn.

The first staged model separates ordinary detection from planetary penetration:

- `SystemScan`: an ordinary scanner footprint records a system contact, but no planetary parameters;
- Map labels use `[?]` while planetary parameters are unknown, including after `SystemScan`; ordinary scanner contact does not add a separate label suffix.
- `BasicScan`: a penetrating-scanner footprint reveals a deterministic rough habitability estimate;
- `OrbitalSurvey`: arriving at the system confirms exact habitability and snapshots ownership;
- `GeologicalSurvey`: remaining at the system for one additional turn reveals mineral concentrations and surface stocks.

The starting Scout carries an ordinary 50 ly Rhino Scanner, while colonies project a stronger stationary 150 ly field. New campaigns use the [16 reference scanners](stars-scanners.md); prototype scanners remain for legacy empires. Ordinary and penetrating ranges combine independently by the fourth-power rule within each ship, while fleet coverage uses the strongest ship. Penetration remains distinct from ordinary detection, so early exploration still rewards entering systems and spending time in orbit. Bat enables orbital surveys without remote coverage.

Owned colonies have complete local knowledge. A new colony also promotes its system to geological knowledge. Colonization requires at least an orbital survey, so a rough fly-by estimate informs routing without being enough for an irreversible investment.

Per-system knowledge records the observation turn. The status bar and Overview
show the age of the selected system's planetary intelligence. Repeated scans
refresh that age without generating duplicate discovery messages. Ownership is
the value observed at orbital-scan time: a colony founded after the last report
does not appear through host-state leakage, and delayed reports retain the owner
that was seen when the scan happened.

Reports use the same ordinary-scanner components and physical transceiver-to-transceiver subspace-hop calculation as fleet communications, but live outside `FleetTelemetry`. This matters because intelligence can outlive a source fleet and later grow to include combat contacts, intercepted signals and reports shared by allies.

Reports in flight are dominance-coalesced: a higher-quality report does not erase useful lower-quality information that would arrive earlier, while an equal-or-better report arriving no later suppresses the redundant packet. When several levels arrive together, the player receives one event for the best level. Ordinary detection range also supports transient enemy-fleet contacts, separate from permanent planetary knowledge. Detached scouts now deliver immutable dated hull snapshots; see [reconnaissance](reconnaissance.md).

## Remote geological survey

The Deep Geological Scanner needs Electronics 14 and Energy 8. It weighs 60 kt
and costs 100 production and 15/20/40 kt of I/B/G. Its ordinary, penetrating and
geological ranges are 120, 60 and 80 ly. A separate fitting puts the cost of remote
geology on the ships that use it. A Scout with Quick Jump 5 is 58 kt heavier
with this scanner than with a Mole Scanner, raising fuel use at the same Warp.

An active scanner measures during real flight and from the fleet's final
position, with interference and interstellar medium applied at the scan.
On a flyby, each portion of the path uses its own interference and cloud
attenuation, so a clear portion may provide a reading even when the closest
pass is blocked.
It reports ten-point bands of underground I/B/G concentration, with the
source fleet and observation year. Use the concentration display in System
Details or the Exploration filter in Turn Messages. **Show on map** opens the
surveyed system. A geological survey in
orbit gives exact concentrations and the appropriate surface evidence.
Each estimate enters the ordinary report outbox. A fleet that uses **Scan once**
in radio silence keeps its dated measurements aboard until a transmission
window or an orbital upload at an owned colony.
Unchanged estimates refresh the observation year quietly.

## Delivery and events

At a planning boundary, due reports:

1. promote the recipient's permanent per-system survey level;
2. emit a typed `GameEvent::SystemSurveyed` containing the delivered level, stable star, planet and source-fleet IDs;
3. preserve both observation and delivery turns, so the UI can state how stale the report is.

Event IDs are derived deterministically from the event payload. PBEM resolution, replays and headless tests therefore produce the same event identity without putting UI-only unread state into `GameState`.

`TurnProcessor::process_with_events()` returns a `TurnResult` containing the new authoritative state and the player-specific event list. The original `process()` remains as a state-only compatibility path for forecasts, AI simulations and tests that deliberately discard messages.

## Operational reports

Fleet arrival, route completion and insufficient-fuel facts become `PendingPlayerReport` packets at the physical source. Their delivery turn uses the source position and the same relay model as commands and telemetry. This prevents the message list from becoming a side channel that exposes remote simulation truth.

Fuel warnings are transition-based: a fleet emits one report when it first becomes unable to move, not another copy every turn while it remains stalled. A resumed fleet may produce a new warning if it later stalls again.

Production completion and mineral-shortage reports originate at the owning colony. Since colonies are the current relay nodes, factory, mine and ship results are normally available at the next planning boundary with no extra communication delay. The payload preserves the colony, design and completed fleet IDs plus the resulting factory/mine count where applicable.

A blocked production item emits `ProductionWaitingForMinerals` only when it first enters the waiting state. The colony remembers that transition, suppresses annual repeats, and becomes eligible for another warning only after production resumes or the blocked item changes.

Successful colonization emits `ColonyFounded` from the new colony. Both direct colonization orders and programmed arrival actions pass through the same core operation, so they cannot diverge in event behavior.

Save v35 persists intelligence age and observed ownership in both permanent and
in-flight survey reports. The save format also persists pending operational
reports, fleet fuel-stall transitions and colony mineral-wait transitions.

Save v36 adds delayed ground-invasion and colony-loss report kinds. Combat
results use the same communication-delay pipeline as movement, production and
research reports; a remote invasion therefore does not appear instantly in the
empire briefing.

## Turn Messages

The age of an owned colony follows its last delivered observation. The queue,
quick build buttons and station designer all use that received colony, even if
the host has already processed an unreported loss. The host keeps its own
flags for suppressing repeated production warnings. Only the delivered warning
conveys the shortage. On other worlds a deep survey can indicate structures
without revealing whether a rival has excavated them or what it received.

Each ordinary terraforming step records habitability at its own completion
boundary. The report uses that percentage and year after delivery. Historical
reports without a recorded percentage keep their original text.

Message rows retain an archive offset and event ID, checked together before
display. Filters age even in a year without new reports. Message names and
map navigation follow received contacts until a loss report arrives.
**Clear messages** clears the personal list across filters. A host save keeps
the campaign archive for all players and restores the list on reload.

The existing save layout supports up to 1,000,000 strategic events and
1,000,000 read markers. The trailing reconnaissance evidence section remains
limited to 64 MiB and may fill sooner. Both the writer and reader enforce these
limits. Other collections retain their own limits.


The desktop app presents delivered survey and operational reports in a dedicated Turn Messages dock after End Turn. Survey text distinguishes basic, orbital and geological results. Planet panels, tooltips and the habitability map use only the delivered knowledge level: estimated values are marked and dimmed, exact habitability waits for orbit, and geology remains hidden until the deep survey. New items are unread; Next unread and Previous unread step through visible reports relative to the current selection and wrap around. Selecting a report updates the unread count immediately. Clicking a report with a map location centers its referenced object or recorded position; keyboard users can use Show on map. Moving through unread reports or restoring a filtered list does not pan the map. Warning severity is visually distinct.

Enemy contact detection/loss, research completions, wormhole reports and
[space-battle results](space-combat.md) now use the typed Turn Messages channel.
Battle payloads retain observed names, counts and volley results even after
participants disappear. Save v61 also retains knowledge-only contacts for remote
battle losses until report delivery; player exports omit the host loss ledger
and undelivered payloads. These additions preserve the separation between
authoritative truth, delivered knowledge and UI-only unread state.

[Reconnaissance and emission programs](reconnaissance.md) add confidence, last-seen positions, received interference measurements and programmable silent communication/scan windows. UI enemy names/route targets and PBEM use the same snapshots.
