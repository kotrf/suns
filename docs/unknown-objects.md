# Unknown objects and scientific expeditions

This implements persistent landmarks and rare moving derelicts/rogue planetoids
for #55, using the field-science chain of #59. Ancient probes and compact remnants
are stationary; the moving bodies follow physical inertial courses. All are separate from
wormholes and planetary artifact sites, rather than pop-up rewards.

## Generation and knowledge

A galaxy of at least 16 stars contains up to `min(4, 1 + stars / 80)` static objects.
Positions and kinds come from an independent seed-derived generator, so stellar
and planetary generation is unchanged. Placement is bounded, at least 30 ly from
stars and 60 ly from another object; crowded maps may contain fewer. Stable IDs,
positions and kinds are saved. Objects persist after every empire has studied them.
Older host/local saves seed the same sparse population once on migration to v79;
player-turn imports never generate hidden objects.

Fresh galaxies with at least64 stars may append one drifting derelict, on one
in five seeds if placement succeeds. The original static generator is unchanged.
The hulk starts with the same30/60 ly clearance and moves1.5 ly/year horizontally
and0.5 ly/year vertically, with seed-derived signs. It can drift beyond the star
field in ordinary unbounded space. Motion runs once per actual turn, including
after study or specimen recovery; older campaigns gain no retroactive hulk.

Fresh galaxies with at least 96 stars may also append one **Rogue planetoid**,
on one in seven seeds when bounded placement succeeds. Its independent stream
preserves all older static objects and derelicts, including their IDs and courses.
The same 30/60 ly clearances apply. This cold free-floating minor body drifts
0.5 ly/year horizontally and 0.25 ly/year vertically, with seeded signs. Existing
campaigns receive no retroactive body. It uses the ordinary expedition journal,
active scanning, dated course and fuel-paid rendezvous rules.

A delivered study gives 32 Biology RP once per empire. One globally finite 5 kt
**Prebiotic ice** specimen can be recovered and physically returned: destructive
analysis yields 80 Biology RP after delivery, or retention supplies +4 Biology
RP/year under the existing populated-colony, received-study and active-focus
conditions. Native stations additionally require Normal support. Lost or consumed
specimens never regenerate; the planetoid continues moving after recovery.
These rewards and rarity are prototype balance.

Two further rare anomalies use independent streams on newly generated maps.
An **Ion vortex** is stationary and reduces local sensor range by 30% within
18 ly. Field research gives 32 Energy RP and a physical specimen of ionized
dust can be recovered after study. A **Rogue comet** drifts 1.25 ly/year on the
horizontal axis and 0.75 ly/year on the vertical axis, with seeded signs and
dated courses. Field research gives 40 Propulsion RP. Its one 5 kt specimen
of cometary condensate gives 80 Propulsion RP on analysis or supplies +4/year
when retained under the standard colony and focus rules.

The vortex starts at 64 stars on one in seven seeds and the comet at 96 stars
on one in nine. Both obey the ordinary placement clearance. Existing campaigns
keep their generated landmarks. On maps and in the expedition journal, their
names and properties become available after the classified report is received.

A **Subspace echo** is a temporary field-research target. In a galaxy with at
least 64 stars, an independent seeded schedule attempts to place one every
48 years, first in year 12–27. An echo lasts 12 years. Classification reports
its position and first absent year. A coarse detection still gives only the
usual uncertain area. The journal keeps expired observations and removes
their markers from the live map.

Study rewards 48 Electronics RP once per empire and follows ordinary
communications. A study completed before dissipation can still arrive later.
An echo has no physical specimen. Route planning and computer expeditions
use the reported deadline. The host checks that the target still exists when
Field research runs. Old campaigns participate at the next scheduled year.
Save v142 adds the deadline only for this new object type.

Active fleet scanners and built colony radars can detect objects within their
ordinary, interference-adjusted sensor range. Orbit-only scanners have a 1 ly local
investigation envelope. Passive/silent scanners do not actively survey objects.
A distant detection gives only a 20 ly cell center and a 15 ly uncertainty radius,
with no kind or scientific value. Within half the receiver range, capped at 40 ly,
the object is classified and localized. Each observation is an immutable packet
using the actual receiver's communications route. Only delivery updates headquarters
knowledge. Classification cannot be downgraded by a later distant observation;
routine same-quality updates refresh the measurement date without a new briefing.
A higher-quality old packet can still add classification of these static landmarks.

For a drifting object, classification and position chronology are independent:
a late study can raise knowledge without replacing a newer received position.
A fresh distant fix may have15 ly uncertainty and no fresh course even after the
object is Studied. Anonymous contacts expose no velocity. Close classification
and study carry a frozen course; routine new positions arrive quietly through
normal communications. Position timestamps describe the measurement, while
study milestones keep their own receipt year.

Raw objects, the generation seed, global allocation counter and pending evidence
are withheld from player exports. The map, object journal, messages, navigation
and computer empires all use received snapshots. Moving/deleted test sources and
changes to unobserved truth do not rewrite a dispatched report or exported packet.

## Expeditions

Use **View → Unknown objects / expeditions**. Select a fleet and a received row:
**Show area**, **Fly to object**, or **Fly and study**. The last uses an ordinary
coordinate route with **On arrival → Field research**; the same action is available
in the shared route editor. An unclassified area can be targeted without knowing
its contents when its scanner study radius covers the reported uncertainty;
otherwise classify first or fit stronger scanners. Existing command delay, fuel
use, electronics and standing tasks apply.

Recovery orders freeze the chosen object ID from received study/course evidence.
Named route edits remain valid after coarse updates remove a precise course:
Qt and host check received study by ID and equipment, without rematching the old
intercept to the newer reported coordinate.
The final waypoint, standing task, delayed command and telemetry preserve it;
resuming a scanner never changes a static target into a neighbouring derelict.
A named moving source remains the target even when another is closer or the
chosen source is depleted. New ambiguous coordinate-only recovery requests
are rejected; the object journal can choose an explicit ID. Legacy saved
unbound tasks stay at their coordinates and never acquire a moving neighbour.

Known drifting courses offer an **estimated intercept** using only received age,
distance and Warp. It uses three scalar geometry steps, without future-year
simulation; stale course/command delay can make it miss. Map markers remain at
the last received position. Once a Recover specimen programme locally detects
its received-studied moving target within20 ly (also limited by half its actual
scanner range and medium conditions), it can set a rendezvous destination.
The ordinary movement phase spends the real distance and fuel. The5 kt core is
transferred only at actual co-location; explicit routes, radio silence, anchored
installations, probes and visitor programmes are not overridden.

A stationary fleet running Field research with active scanners studies an object
within 20 ly, further limited by its effective sensor range (1 ly for an orbit-only
scanner). It collects a finite objective once per empire: an Ancient probe gives
24 Electronics RP; a Compact remnant gives32 Energy RP; a drifting derelict gives
32 Construction RP; a Rogue planetoid gives32 Biology RP. This extends the existing
field-science ledger with a distinct stable-object key. Repeating work, sending a
second fleet or replaying a delivered study packet cannot farm additional points.
The body stays in the world. Data does not improve headquarters research until its
normal report is delivered, and already dispatched data survives source destruction.

The journal shows Unknown → Classified → Studied, observation/receipt years,
measurement age, uncertainty and known science objectives. Map diamonds/circles
show received coordinates, and Turn Messages → Exploration / Research retain the
reports. Selecting a message centers on its observed object area. History records
object reports and completed expeditions in the receipt year with their stable IDs.

Computer empires compare known unstudied contacts with ordinary stellar scouting,
budget fuel for a depot return, and use the same Move/Field research commands.
Remembered goals prevent repeated orders while acknowledgements travel. They stop
completed study only after receiving both the result and relevant fleet telemetry;
military goal cleanup preserves civilian expedition goals. No controller reads
hidden objects or receives free RP.

Computer expeditions aim using their received course and an estimated command
delay, then fund the actual authored coordinate route and a loaded return.
They use the same local rendezvous and globally finite specimen as humans.

## Persistence and remaining scope

The original save v79 slice preserved raw host objects, delivered/in-flight observations, science
claims, controller goals, messages and object history. Its orders stayed at v27: no new
order type or payload is needed. v78 host and player-turn migrations, earlier v77
reconstruction fixtures, invalid states and byte-identical exports after hidden
object changes are covered by persistence tests.

#59 now also has [physical samples and working artifacts](science-samples.md):
after a delivered completed study, a scanner fleet can recover a finite 5 kt
specimen, return it to a colony and analyze it or retain its observation-gated
scientific capability. Landmarks remain available for other empires' data studies.

Merged [#227](https://github.com/kotrf/suns/pull/227) also makes the delivered
Compact remnant study a prerequisite for Adaptive magnetosphere. Detection,
classification and undelivered research cannot unlock it; the unique specimen is
not required. That completion slice used save v93 / orders v37; the
[completion audit](audits/2026-10-22-field-science-completion.md) records #59's
coverage, corrections and review status.

#55 remains open for transient phenomena, further rogue varieties, hazards, unusual resources and
richer discovery outcomes. The drifting hulk adds one globally finite architectural
core: analyze for80 Construction RP or retain its+4 Construction RP/year capability
after physical delivery. The received object journal acts as its learned reference;
it never exposes the current stock or hidden course. Current formats are save134/orders60/race3. Save134 adds the vortex and comet. Save130 added the planetoid kind to physical, observed and
specimen records. Both moving kinds carry their existing velocity payload shape;
older static/derelict layouts and IDs remain unchanged. Version129 rejects the
new kind; older campaigns load without generating planetoids. Recovery orders
already carry source IDs and need no new payload. Current wreck novelty and other
finite science objectives are unchanged. Further artifact varieties and
observation-gated technology families can extend this path.
