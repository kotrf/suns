# Reconnaissance and emission programs

The intelligence layer separates physical fleets, immutable hull observations,
anonymous emission areas and received owner knowledge. **Fleet → Intelligence…**
lists delivered/currently connected observations, with quality, observation age,
position uncertainty, mass estimate, known hulls and the reporting source.

## Hull contacts

Each observation stores its position, observation/delivery years, source and
sensor quality. Detached scouts send these snapshots over the ordinary
communication network. Their reports survive destruction of either fleet.
The player sees the recorded position after delivery, even if the enemy has
moved. A lost track keeps its last-seen position/date in the intelligence list;
it is removed from the tactical map. Loss means no observation, not destruction.
Unrefreshed hull tracks remain dated evidence, with gray map markers and age
labels. They are never extrapolated using hidden enemy routes or speeds.

Initial Suns! quality rules:

| Quality | Acquisition | Disclosed evidence |
| --- | --- | --- |
| Probable | Outer active footprint, or ordinary passive hull detection | Approximate area; owner/count/hulls unknown; mass band ±50% |
| Confirmed | Within 70% of active effective range; alternatively very close passive detection with Electronics 6 and at least 50% tachyon strength | Owner and localized position; mass band ±25%; count/hulls unknown |
| Identified | Within 25% of active effective range, Electronics 3, interference at most 25% | Exact observed position, ship count and hull classes; mass band ±25% |

Probable positions use a 10 ly grid and 7.5 ly uncertainty. Confirmed outer
positions use a 2 ly grid and 1.5 ly uncertainty. Close confirmed contacts can
be localized exactly without disclosing their composition. A confirmed system
association retains that observed star/orbital context. Identification never
reveals enemy project IDs, names, equipment, cargo manifests, fuel or orders.
Mass bounds include carried mass but are rounded outward to 10 kt, preserving
uncertainty even for identified hulls.

A receiver holding a track retains detection to 110% of its acquisition range,
confirmation to 77%, and identification to 27.5% (subject to the same technology
and interference gates). Hysteresis belongs to that receiver; another sensor
does not inherit its private track. The first useful delivery wins; equal-delivery
candidates prefer stronger classification, then position precision and stable source IDs. Observations
from different years remain pending if older evidence can arrive earlier.

Delivery ignores older or duplicate snapshots. Loss/reacquisition cannot be
undone by a late old packet. Detection, loss and quality/interference transitions
produce dated briefing events; unchanged scans only refresh the snapshot.
Duplicate/outdated transition packets do not generate repeated history markers.

Player exports retain received contacts and sanitized fleet placeholders for
localized tracks. Probable hull areas remain separate from fleet icons. Host
observation ledgers, pending snapshots and foreign designs are removed. Map
pickers, names, distance calculations and enemy route targets use this same
knowledge: a route targets the reported position, not today's hidden enemy.
Anonymous fleet placeholders have no ship stack; they cannot create a fictitious
ship through the legacy single-ship fallback or break PBEM loading.

### Ship fitting scans

The Ship Fitting Scanner uses one scanner slot. It unlocks at Electronics 10,
weighs 15 kt and costs 55 resources plus 10/4/20 kt of ironium, boranium and
germanium. Its ordinary range is 50 ly. **Scan once** at a waypoint also
samples the modules on foreign designs within 12 ly. Interference and the
medium reduce that reach. Cloaking is checked per design, so a visible escort
cannot expose a cloaked ship that is beyond its own fitting range.

The host takes the reading at the scan position, before any subsequent gate
transit, and emits the usual active pulse. Report delivery follows the
observer's radio program. Only the receiving empire can open **View fitting**
on the confirmed contact. The dialog lists hulls, occupied slots and the
observation year. Later ordinary scans and foreign refits do not update the
snapshot. A new fitting observation can replace it. Save v141 preserves held,
in-flight and received readings. Orders containing the scanner use v66 for
portable orders or v67 for a network draft.

## Interference and anonymous signals

Fleet and fitted station jammers reduce hostile active/passive hull reception
and emission reception, capped at 75%. Station auras cover 30 ly; fleet auras
cover at least 30 ly or their ordinary scanner range. Strength combines fitted
copies with diminishing returns; the strongest local hostile platform applies.
The same strength adds 1–2 years of communication delay at the source.

An [Area Jammer](strategic-operations.md#area-jammer) adds a 90 ly field with
40% sensor reduction and fast-radio interference. Ships and colonies can
measure the radio state even with no detection equipment fitted. A report
records the receiver and its location at observation.

The ship-mounted **Countermeasure Array** uses an electrical slot and unlocks at
Electronics 16. It weighs 20 kt and costs 90 resources plus 8/12/26 kt of
ironium, boranium and germanium. A working array halves interference applied
to its fleet's survey, fitting, active/passive detection and emission reception,
including scanner passes in flight. Multiple arrays in a fleet provide the
same protection as one. A 40% field leaves a protected fleet with a 20% sensor
penalty. Jamming still blocks fast radio and affects slow delivery under the
ordinary communications rules. Save v143 and component orders v68/v69 carry
the array.

Observers report measured nominal/effective active range, passive baseline and
emission reception range through the same delivery policy. Sensor interference
and clearance events are transition-based. A remote UI uses received measurements,
not current hidden jammer components. By default the Sensors overlay combines
active ship scanners and planetary radar into one faint blue coverage layer.
Penetrating ship scanners add a stronger blue layer for planetary survey. Each
layer has a uniform fill: overlapping sources do not accumulate opacity or make
holes, and there are no individual circle outlines. Received emission settings
and reported interference apply to both ship scanner radii. Rendering uses one
winding-fill path per layer, without repeated geometric unions or turn forecasts.
The arrow beside Sensors
opens the optional **Passive and emission ranges** overlay: gold is the passive
hull baseline, violet is reception of other ships' emissions, not the distance
at which the displayed ship broadcasts. Switching Sensors off hides all ranges.
Passive hull reach is a baseline. Target hull mass, fitted equipment and cargo
contribute with diminishing returns. The signature uses the Warp flown in the
observed year. Flight at or below an engine's free Warp produces a weaker signal.
Cloaking still reduces detection range. Layer tooltips identify each coverage type.

Set **Wake on contact or combat** in Radio silence to return to Standard
when the fleet's own sensors detect a foreign hull or it survives a space
battle. The fleet's report of the wake-up follows ordinary delivery. A fleet
can instead use **Scan once** at a named waypoint and set an ordinary
waypoint for its withdrawal. The scan creates a single physical emission and
uses active sensors at arrival. The fleet retains its emission policy and
uploads its observations when that policy next permits it or at a friendly
colony. If an Expedition Stargate jump follows in the same year, the
signal and scan readings come from the waypoint at the entrance.
Save v138 and orders v64 carry the wake option and scan waypoint.

Colonies and scanner ships can intercept transmitting enemies beyond reflected
hull range. Emissions remain unidentified 20 ly cells with 15 ly uncertainty:
no fleet ID, owner, composition or truth/decoy label. Decoy signals use the same
presentation; sufficiently strong tachyon receivers reject them. Multiple
receivers coalesce an area's report onto its earliest delivery. A received
emission marker lives for one planning year; its dated briefing remains.

From Electronics 12, [direction finding](emission-interception.md#direction-finding)
can narrow a report using independent receivers.

## Programmable silence

Standard transmits normally. Passive listens and receives commands without any
automatic transmissions. Radio silence still requires
a finite wake-up 1–100 years ahead. It can additionally carry:

- a one-year communication window every N years (N 1–100), beginning N years
  after the order is issued in the UI;
- an optional active scan during each window;
- wake-up to Standard at arrival at a waypoint.

The interval must fit before the failsafe wake-up. A communication-only window
publishes telemetry and queued reports while keeping active scanners off.
An active-scan window also performs surveys/contact observations and emits a
signature. After the window the fleet remains silent automatically. A late
program follows its original absolute schedule; an already expired program
falls back safely to Standard. All modes accept incoming commands after normal
propagation delay, independently of those outgoing windows. Reports collected
while silent wait aboard for an actual allowed transmission. Unsent reports
cannot be delivered posthumously by a destroyed source; packets already emitted
remain deliverable.

The same observation year is used for active scanning, relay membership,
telemetry, jamming, survey/field/anonymous-signal reports and battle packets.
Burst windows do not silently turn into permanent Standard mode. The owner's
route continues to use confirmed telemetry and its known onboard plan. Position
can also come from a newer received friendly radar measurement: silence stops
the target's transmissions, not its reflected hull signature. Friendly radar
reports have their own observation date, delivery delay and uncertainty. Remote
hull detection never refreshes the target's onboard telemetry or command link.
At an owned populated colony, a separate local ship/surface exchange shares the
full status in every emission mode, without requiring a planetary radar. The
colony forwards it with its own normal network delay; see [communications](communications.md).

Silence already prevents anonymous contacts from the fleet's own long-range
transmissions. It grants no arbitrary reduction in active reflected-hull range.
Between programmed windows, Passive and Radio silence have the same listening
posture; their distinction is the transmission/wake schedule. Planetary emission
reception uses the built radar's range (None/Local/Full), not an implicit Full radar.

## Persistence and current limits

Save **v66** and orders **v21** add these snapshots, sensor measurements and
program fields. Bounded trailing metadata preserves older record layouts;
existing readers remain. All PBEM participants use the same build.

Traffic-direction analysis, expendable physical decoy probes, full forged hull
tracks and conditional combat/contact doctrines remain follow-ups under
#58/#101. They are not extra prerequisites before computer players #184.
The AI stage must consume PlayerView and issue ordinary legal PlayerOrders.
