# Strategic warfare and field science

[Scrap Fleet and mineral salvage](fleet-recycling.md) add a one-shot final
waypoint action alongside persistent work, with delivered completion reports
and collectible partial mineral recovery.

Fleet work is programmed in **Fleet Route Program → On arrival**. Mining,
mine laying, sweeping, bombardment, field research and wreck recovery are
persistent terminal actions: choose a destination and its work, then the ship
starts locally on arrival without another command from headquarters. They
cannot precede another waypoint or belong to a repeating route. A stationary
fleet uses the same action selector and **Start work here**, including in deep
space; this still queues an ordinary route order. Planning uses received target
knowledge and fitted equipment, with requirements explained in the selector.

**Stop work / route** clears travel and work when delivered. A replacement route
also stops stationary work on delivery. Neither operation changes the fleet's
radio settings. **Fleet emissions** is a separate policy panel with the last
reported activity; the former competing stationary Assign editor is removed.
All commands retain normal propagation/jamming delay. Current targets and
surviving equipment are evaluated locally: a friendly/empty world is never
bombed, spent science cannot be farmed again, and expired debris gives no reward.
Computer bombers carry the same ordinary arrival order on their raid route.

Mine laying/sweeping, bombing and field work run in their existing phase after
movement/combat in the arrival year. Newly laid mines affect later movement;
sweeping does not protect this year's approach. Remote Mining retains its
existing extraction phase and starts extraction the following year. Science
collection still requires active sensors when appropriate; scheduling work does
not wake a passive fleet. Persistent work stays assigned until cancelled or
replaced, even when no remaining objective is currently available. **Current
program** shows the assignment after arrival and gives the report year when
the last received status is older than the current turn.

## Bombardment

`Bombard enemy colony` requires fitted bombs and physical orbit above a foreign
colony. Space battles resolve before bombing, so destroyed ships cannot bomb.
Bombing runs before production and population growth. Bombs do not fire
automatically simply because a ship carries them.

For each bomb rating, combine population survival multiplicatively across fitted
copies and ship counts. Kills are the greater of that result and the combined
minimum-kill rating, capped by the actual population. Ordinary/LBU bombs also
destroy their installation rating, split between factories and mines. Smart bombs
preserve industry; their population percentage is scaled by population coverage
`clamp(population / 2,500,000, 0.1, 1)`. Retro bombs move altered environmental axes
towards the stored natural environment, up to one point per fitted copy each year.

The attacker and defender receive immutable losses, after communication delivery.
Third parties get no bombing result. At zero population the colony becomes
neutral, its queue is cleared and its station is removed. [Paid colony defenses](orbital-stations.md) now reduce population/installation losses; armed stations block bombing until destroyed. Planetary scars (#106) remain separate.

## Minefields

`Lay minefields` creates/replenishes stationary physical fields using the module's
Stars! rate and type. Friendly fields of the same type and center combine; radius
is `sqrt(mine count)` ly. Fields lose 5% of their mines at the beginning of each
year and disappear below one mine. New fields affect subsequent movement years.
Counts are capped at 100 million mines per field.

| Type | Safe Warp | Dangerous crossing |
| --- | --- | --- |
| Standard | 4 | Stops; consumes up to 50 mines; armor damage 4 per consumed mine |
| Heavy | 6 | Stops; consumes up to 100 mines; armor damage 12 per consumed mine |
| Speed trap | 5 | Stops; consumes up to 50 mines; no armor damage |

Owner fleets pass safely. Crossings test the traveled segment, including a
fly-through with both endpoints outside the field. A dangerous passage stops at
the first field boundary and clears the route. Armor damage is averaged over the
fleet like existing overdrive damage; complete destruction removes the fleet.
A delayed owner loss retains its last confirmed fleet contact until the report
arrives. All simultaneous movements use the year's initial field boundaries;
mine consumption resolves by stable FleetId, and field IDs break crossing ties.

`Sweep hostile mines` requires beam weapons and a stationary fleet inside or within
10 ly of the field boundary. Sweep rate is twice summed beam power per year for
standard/speed-trap mines, half beam power for heavy mines. Decay and sweeping can
remove a field. Detonation, mine-specific racial advantages and more detailed
damage allocation are future work.

## Stealth, emissions and electronic warfare

Cloaking combines fitted copies with diminishing returns. Detection of a mixed
fleet is governed by its least cloaked stack, capped at 95% cloak. Tachyon
equipment combines similarly and reduces effective opposing cloak. Active hull
detection range is `scanner range × (1 − effective cloak)`.

| Fleet mode | Active scans/jamming | Outgoing telemetry/reports |
| --- | --- | --- |
| Standard | Enabled | Normal communication delay |
| Passive | Disabled; passive receiver remains | No automatic long-range transmissions |
| Radio silence | Disabled; passive receiver remains | Automatic resume year is mandatory (1–100 years ahead) |

Passive localization starts with 25% of the fitted scanner range, then uses a
stationary signature factor of 0.5, or a moving factor
`min(2, 0.5 + Warp/5)`, and effective cloak. Radio silence does not erase commands
already aboard. All modes receive new commands after normal signal delay;
reception creates no acknowledgement or telemetry. In-flight packets
remain deliverable. A fleet's operation reports follow its emission program;
generic reports use the earliest co-located transmitter, with colony reports
independent of silent orbiting fleets. Combat snapshots retain these delivery
dates even if the reporting fleet is destroyed. Owner positions continue to be projected from confirmed
telemetry, or a newer received friendly radar observation. Silent fleets do not act as communication relays or publish new active
surveys. [Programmable communication/active-scan windows](reconnaissance.md) are now implemented; more conditional doctrines remain under #101.

Passive has no periodic exchange or automatic wake-up. Radio silence adds a
programmable finite duration, optional window
interval, optional active scanning in those windows, and wake on arrival. A window
lasts one game year and does not permanently cancel silence. Without active scan,
it only transmits reports, leaving active scanners/jammers
off. Active scan enables those systems for the window. Wake on arrival instead
returns permanently to Standard at the first reached waypoint, including an
intermediate one. These options are enabled only for Radio silence; active scan
also requires a nonzero window interval.

For example, an order issued in year 10 with a 9-year silence duration and a
3-year window interval opens windows in years 13 and 16, then wakes in year 19.
Active scan adds a scan to each window; without it those windows are radio-only.
Incoming commands never wait for these outgoing windows. Passive receiver
operation is independent of transmission. Reports collected without TX remain
aboard until their source actually transmits; the subsequent signal delay starts
from that source's dispatch position. An owned populated colony in the fleet's
exact orbit receives full status and buffered observations locally in every mode,
even without radar. Its own network forwards them with ordinary delay. This
neither wakes the fleet nor enables its active sensors/long-range relay field;
remote radar sightings elsewhere still disclose only hull evidence.

Active jammers reduce opposing fleet scanners inside an aura of at least 30 ly
(or the jammer fleet's ordinary scanner range). Component strengths combine with
diminishing returns; the strongest local hostile fleet determines the effect,
capped at 75% sensor reduction. Jamming adds 1–2 years to communication at the
source. It retains its separate torpedo-combat effect.

### Area Jammer

Area Jammer is an electrical module for ships and orbital stations. It requires
Energy 10 and Electronics 14, weighs 45 kt, and costs 95 work and 12/8/32 kt of
ironium, boranium and germanium. A standard ship emission programme or an active
scan window powers the module. Operational stations keep their fields active.

Within 90 ly, the module reduces hostile sensor ranges by 40% and
[disables fast radio at hostile receivers and relays](communications.md#area-jamming).
The strongest local interference determines the sensor reduction. Active
modules also produce interceptable signals. Turn Messages reports the dated
interference measured by the affected fleet or colony.

### Interception and deception

[Physical emission pulses](emission-interception.md) from dispatched packets or active scanning/jamming can produce an anonymous contact at up to twice
the receiver's fitted scanner range, even when its hull is cloaked. The contact is
a 20 ly grid cell center with 15 ly uncertainty, never a fleet ID, owner,
composition or exact position. Fast/slow channel and emission/interception/receipt dates describe historical evidence. Slow signals first travel to the receiver at 150 ly/year, before its separate report journey. Received signal markers live for one planning year;
the report remains in Turn Messages. Detached receivers report with delay.
Silence suppresses this self-emission contact, but not reflected-hull detection
by someone else's active radar. Local and Full planetary radars use their actual
30/150 ly fitted ranges for emission reception; a radar-free colony cannot scan
for signals. Receiving or locally uploading data does not enable a fleet's
long-range transmitter signature.

`Broadcast decoy signatures` requires a jammer and Standard mode. It adds a false
ambiguous signal area. A receiver whose combined tachyon strength is at least the
jammer strength rejects it. The player's display does not label an unverified
signal as a fake. This is a first deception model, not full contact confidence,
traffic analysis or autonomous fleet doctrine (#58/#101 remain partial).

## Science from the world

`Field research` requires a scanner and a stationary fleet in Standard mode.
Objectives and rewards are explained in the arrival-action tooltips:

| Observation | Requirement | Reward |
| --- | --- | --- |
| Stellar study | Orbit at a star | 12 Energy points |
| Deep planetary study | Orbit and received geological knowledge | 12 Biology points; 32 at an artifact-bearing site |
| Wormhole study | Within 10 ly of an endpoint | 24 Propulsion points |

Each empire can study each objective once. A host ledger reserves the observation
when collected; multiple ships cannot duplicate a reward. Data is queued at the
physical observer. Technology progress changes only when its packet reaches the
empire. Research can be paused; scientific findings still advance their specified
field, independently of the current research focus. A finding can complete normal
technology levels. Undelivered reservations are stripped from player exports.

Space battles with destroyed ships leave physical wreckage for 20 years. Wreckage
records the highest technology requirements of destroyed fitted equipment.
`Recover wreckage` requires a scanner and cargo capacity, within 10 ly. Recovery
consumes one nearest specimen; stable ID breaks distance ties. Only technology
above the recovering empire's current levels earns science: 12 points per level
of novelty in the most novel field, capped at 96. Obsolete debris earns no science.
Competing recoveries resolve by stable FleetId. Physical mineral recovery from
wrecks remains a possible extension; it is not required to complete #59.
[Physical samples and usable retained artifacts](science-samples.md) were merged
in #220, and the delivered-study Adaptive magnetosphere unlock in #227.
The #59 completion audit adds durable delivery receipts for scientific awards,
including wreck research: replaying a delivered packet cannot grant another
award after save/load. [Requirements and tests](audits/2026-10-22-field-science-completion.md).

## Persistence, evidence and forecasts

The original waypoint-work slice used save **v74** / orders **v24**.
Current completion formats are **save v93 / orders v37**. Arrival actions
persist in active/queued legs, delayed commands, telemetry, player exports and
order files; invalid/nonterminal/repeating work programs and unknown action
values are rejected by readers. Existing earlier readers remain. Fleet task
orders remain readable for older saves and the core API, while new UI and AI
work uses the route program.

Player exports contain delivered object evidence and their own confirmed fleet
state, never physical hidden fields/wrecks or undelivered scientific data. The map
uses received snapshots with their observation date. Rescanning an empty location
removes obsolete object evidence. Route previews use only received minefield
snapshots; hidden hazards and future combat outcomes cannot alter a forecast.

These are Suns! deterministic strategic rules built on Stars! equipment ratings;
the bombing, mines, sensing and science formulas are initial balance policy.

## Operational casualty history (save v64)

Bombardment and mine-strike packets now retain immutable casualty summaries for
receipt-year History graphs. Bombardment separates own and confirmed opposing
colonist/installation losses for the two participants. Each attacking fleet has
a distinct report identity for the defender. Mine strikes count reports and own
ships destroyed; nonfatal damage and speed traps do not count as ship losses.
Unseen enemy mine strikes are not reported to the minefield owner. Totals and
markers wait for normal communication delivery, persist in saves/player exports,
and do not require retained Turn Messages. Orders remain v19.

## Reconnaissance follow-up (save v66/orders v21)

[Reconnaissance](reconnaissance.md) adds delivered hull confidence/mass estimates, stale/lost tracks, sensor-interference reports, station jamming, colony emission reception, coalesced area reports and periodic silent communication/active-scan windows. Enemy route targets use reported positions. #58/#101 remain open for advanced traffic/decoy/doctrine work. Fair computer players #184 and colony plans #201 are complete; #205 now has physical dated interception.

## Persistent infrastructure aftermath

Bombardment records physical factory/mine ruins and cumulative reconstruction history.
[Paid reconstruction](planetary-reconstruction.md) uses ordinary production batches
and minerals, survives capture/recolonization, and reports completion through the
colony connection. Contamination and biosphere damage remain later #106 stages.
