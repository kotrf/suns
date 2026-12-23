# Orbital Civilization (#50): Alternate Reality-inspired design

Orbital Civilization is playable for human and computer empires. Its
`HabitatCivilization` trait follows the station-dwelling design inspired by
Stars! Alternate Reality, selected on 7 November 2026. [Design PR #282](https://github.com/kotrf/suns/pull/282)

## Implementation stage 1: station residents and cargo (merged #283)

The first implementation supplies `NativeOrbitalPopulation`, separate from the
ordinary late-game habitat, with a physical station ID and real people. Battle
destruction clears native residents/ownership exactly once; already evacuated
transport cargo is unaffected. Station refits preserve the ID/residents and
reject a smaller hull that cannot house them. Prototype housing for the existing
Dock / Starbase / Fortress is 100,000 / 500,000 / 2,000,000; these are initial
kernel limits, not a completed native hull/technology balance.

Shared `UnloadAll` handles partial native station unloading and independent
mineral delivery. Explicit station transfers/evacuation conserve residents;
surface exact/final-manifest orders and ordinary surface founding/invasion cannot
bypass the native housing requirement. Received and pending owner snapshots carry
native population separately. Delivered destruction is retained by station ID
and observation time independently of any cached fit, so a later pre-battle
snapshot cannot resurrect a station HQ had never seen. Native colony rows in
History use the same received view as the planet panel. Fleet holds and missing
contacts also come from that view, with missing contacts counted once. These
received observations can still have different dates: a returning transport can
report its empty hold before the destination reports the unloaded residents.
History retains the observation-year range. If dates differ or are missing,
empire population and mineral-stock graphs show a gap and explain that no
synchronized total is available. The stored sum remains a received subtotal,
not an exact empire total; individual colony/fleet records remain available.
This check uses only received evidence, never pending packets or physical truth.
Native freight is credited from the delivered manifest
in its receiving year, including reports already due when a host save resumes.
Earlier observation years are not rewritten, and refreshing the boundary retains
its already measured freight.

Save v115 introduced bounded native population and observation records; v116
adds the delivered destruction ledger. Real v114 files migrate with no native
population, and real v115 files preserve population/queued evidence and migrate
already received native tombstones. Save v117 adds bounded History date metadata;
native rows from older versions have unavailable date provenance and are not
retroactively certified as synchronized. Genuine v116 migration is covered too.
Orders v49 and portable race v3 are
unchanged. Core/save/PBEM tests use deliberately constructed native states;
this does **not** satisfy the later new-campaign/Computer acceptance below.

Campaign setup and race files still reject this identity for both controllers.
Stages 3–4 below supply paid startup, replacement manufacture and orbital founding.
Next stages must deliver native growth and support,
advanced hull progression and actual Computer startup/expansion.
The full first-playable acceptance remains the gate for enabling the trait.

## Implementation stage 2: owned-orbit mining and received manifests (merged #284)

One site rule permits neutral worlds for ordinary miners and additionally an
owned world with a live native inhabited station for this civilization. Work-here,
waypoint authoring, delayed task delivery, arrival and actual extraction use the
same eligibility rule; authoring and rate estimates use received knowledge while
execution rechecks physical ownership. Hostile worlds, ordinary owned surface
colonies and independent habitats do not acquire this mining permission.

Output goes once into the world's existing mineral stock, not the miner's hold.
The native orbital cargo endpoint can collect or return these minerals under the
usual ownership, co-location and cargo-capacity checks. Ordinary independent
habitats retain resident-only orbital endpoints. Native surface/innate extraction
is zero, including malformed states containing surface population or mines.
No initial ship, technology level or free output is granted by this kernel.

Native output combines a miner's stacks into one `RemoteMiningOutput` manifest
per mining fleet, world and year through normal communications. Its source fleet
ID is retained: a transmitting bystander at a neutral world cannot release a
silent miner's outbox. A friendly colony still forwards a local upload. It is queued at the mining phase,
before movement/combat can remove its real source. Mining precedes combat: a
miner destroyed later that year has already worked, but cannot work next year.
History credits only delivered manifests in their receipt year; refreshing a
boundary does not count them again or rewrite the observation year. Fleet/planet
panels identify rate estimates as based on last reported tasks.
Mining report map navigation uses the recorded world/position rather than the
source fleet's later location. Local History site selectors, including comparison
and Follow map, use only recorded extraction rows; retaining a legacy host amount
does not expose its unconfirmed site.

Save v118 accepts the new report/event kinds without changing the base payload,
orders v49 or portable race v3. Pre-v118 native extraction amounts are retained
but marked unrecorded because they lack receipt provenance. PlayerView/PBEM omit
those unrecorded amounts and site details; the host retains its archived values.
A genuine v117 file,
written with the merged #283 writer before this format change, verifies migration
and continued received accounting. Constructed core/UI/host/PBEM fixtures do not
replace the full paid new-campaign/Computer acceptance below.

## Implementation stage 3: paid startup and replacement manufacture (merged #285)

`initialize_native_orbital_start` constructs an empty native empire's capital on
the authoritative first-turn host state. It takes an explicit endowment and
returns the actual asset bill. Insufficient work, minerals or population, an
occupied world, an already initialized empire or a player-view call rejects
without changing state. This is a construction kernel for the later campaign
integration; it does not bypass the still-closed setup/import/restart whitelist.
It neither provides paid founding nor demonstrates a playable Computer campaign.
Orbit occupancy includes both ordinary orbital stations and deployed independent
shipyards stored as fleets. A neutral surface does not make an occupied orbit
available; startup rejects before changing either installation, stocks or IDs.

The prototype grant covers 25,000 real residents in an Orbital Dock (100,000
capacity), a basic radiation screen, Shipyard and Refueling Depot services, a full planetary receiver and
one working MiniMiner with Quick Jump 5 and one Robo-Mini-Miner. Its 210 mg tank
starts full, and its reported task is Remote Mining at the capital. Surface
population/factories/mines and ordinary habitats start empty. Its initial home
snapshot, fleet telemetry and History agree; other players' observations are not
refreshed by this construction operation.

An accepted custom startup must have nonzero gross orbital output at its current
Energy level. With Energy 0, 1–9 residents reject atomically; 10 can produce one
resource. Higher Energy uses the same output function rather than an unrelated
population minimum. Stage 6 can devote a tiny start's entire initial output to
support; supported growth must then create a manufacturing surplus. The positive
initial gross-output requirement remains part of the startup contract.

| Asset | Work | Ironium / Boranium / Germanium (kt) |
| --- | --- | --- |
| Orbital Dock, including its two standard services | 24 | 12 / 6 / 8 |
| Bulk Radiation Screen (stage 5) | 50 | 40 / 10 / 10 |
| Full planetary receiver | 16 | 2 / 3 / 4 |
| MiniMiner hull + Quick Jump 5 + Robo-Mini-Miner | 153 | 58 / 0 / 14 |
| Total initial asset bill | 243 | 112 / 19 / 36 |
| Liquid stock after paying the bill | — | 100 / 100 / 100 |

The default mineral endowment is therefore 212 / 119 / 136 kt, with 243 work
reserved for initial assets. Costs are calculated from the ordinary station,
radar and ship price functions; the receipt records what was consumed. Setup
work is an initial construction allowance, not a recurring income or a stored
production bank. Population and a full initial fuel tank are explicit separate
setup grants, as in ordinary campaign starts. This is a larger declared asset
endowment than an ordinary scout start, not a claim of final comparative balance.

Native residents produce `floor(sqrt(min(residents, hull capacity) *
(min(Energy, 26) + 1) / 10))` work per year, using integer arithmetic. At 25,000
residents this gives 50 at Energy 0 and 100 at Energy 3. The `+1` prevents an
Energy-zero research/manufacturing deadlock. Only residents linked to an owned,
surviving station contribute; surface assets do not. Temperature and gravity do
not change this output. Stage 5 applies annual radiation casualties to real
residents, reducing the following year's output. Stage 6 adds paid support,
reserves and growth below; this gross-output formula remains a prototype.

The existing generalist start still yields 29 resources (25 population + four
operating factories). Native early access grants MiniMiner,
Robo-Mini-Miner and the stage-5 Bulk Radiation Screen through shared availability checks; Quick Jump 5 is already
legal at level zero. No Construction/Electronics level, Advanced Remote Mining
flag, advanced miner or unrelated hull is granted. Conflicting Basic Remote
Mining, a radiation-immune profile and a profile without environment rules reject
explicitly at startup instead of being silently changed.

Native surface factories/mines, their advanced forms, upgrades and reconstruction
are structurally inapplicable. Host single/batch orders and planning reject them;
templates containing such rows reject atomically, including defaults. Stale
partially built, fully paid or automated rows retire before spending or completion.
Production hides/disables these choices; ordinary empires keep their installations.

Ship Designer, Production choices, availability and queue resolution share the
received design projection. Pending choices retain their owner-scoped name,
including when a temporary projected ID collides with another empire's project.
Loading a native host preserves its actual primary trait in restart setup;
Restart explicitly refuses a reserved trait instead of rebuilding it as Generalist.

That refusal applies to reusing the current empire setup. File → New campaign
supplies explicit new empire settings and validates them independently of the
loaded civilization. Only successful generation commits those settings, detaches
the old file and permits menu viewport fitting; refusal preserves the save path,
title and explanatory status. The native trait itself is still unavailable.

The cheap queue estimate applies the same racial applicability test as the host.
An old native surface row is shown as skipped and reserves no work or minerals,
even when it was an annual rule. It does not obscure the following miner's fixed
estimate. Rows retain their original positions for cancel/reorder commands;
free skips never restore an already uncertain prefix or simulate future years.

In stage 3's pre-upkeep acceptance, with the default zero research allocation, a newly designed replacement miner
costs 153 work and 58 / 0 / 14 kt through ordinary design/production orders. It
completes after four years of 50 work while the original extracts 4 / 2 / 1 kt
per year at concentrations 100 / 50 / 25. The ending stock is 58 / 108 / 90 kt;
the new hull needs its own mining task. Stage 6 keeps those prices but deducts
actual support bills and grows residents each year. Removing the original stops its actual
extraction. Tests use real host turns, decoded PBEM orders, save/reload and
received-state output after an unseen station loss. Formats stay v118/v49/v3;
no new serialized startup allowance is introduced. These prepared-host fixtures
do not substitute for the actual Human/Computer campaign acceptance below.

With the Mini-5 Orbital Dock mass limit, the original 324 kt fit requires an
upgraded yard. Orbital civilizations can fit the existing Robo-Midget Miner
from the start and build a 164 kt replacement with the same hull and engine.
The light fit costs 103 work and 42 / 0 / 11 kt.

## Implementation stage 4: paid orbital founding (merged #286)

The existing `OrbitalConstructionModule` now provides native orbital founding
through ordinary `ColonizePlanetOrder` and the terminal Colonize waypoint. Only
`HabitatCivilization` gains its racial access; an ordinary Colonization Module
still cannot create a native colony, and other empires cannot use the orbital
module to bypass their surface rules. Both startup #285 and founding #286 are
merged in main `24994bc`; their exact reviewed source tree is retained. Founding kits keep their existing unshielded assets and prices; station
protection is installed through a separate paid refit.

The reference module retains its catalog base of 20 work, I/B/G 20/15/15 and
50 kt. Suns! adds a prepaid deployment bill at manufacture:

| Included deployment asset | Work | Ironium / Boranium / Germanium (kt) |
| --- | --- | --- |
| Dock with Shipyard and Refueling Depot | 24 | 12 / 6 / 8 |
| Full planetary receiver | 16 | 2 / 3 / 4 |
| Finite initial mineral stock | — | 10 / 10 / 10 |
| Added deployment bill | 40 | 24 / 19 / 22 |
| Complete operational module, including reference base | 60 | 44 / 34 / 37 |
| Colony Ship hull + Quick Jump 5 + complete module | 83 | 57 / 34 / 53 |

Prices derive from the ordinary station/receiver functions and are charged by
normal ship production. A new kit-bearing Colony Ship takes two years at the
50-resource capital. The initial stock is real finite I/B/G, carried inside the
prepaid kit rather than generated each year. Stage 6 consumes this finite stock
for actual life support; it grants no assembled reserve kits or recurring income.

Founding consumes the entire fleet, transfers exactly its transported residents
into one Dock (maximum 100,000), and deploys its paid services and receiver. It
creates no surface or ordinary-habitat population, free Starbase/Fortress, research
level, miner or selected colony build program. Explicit ordinary colony-plan
copies still work. The native operation does not claim surface precursor research.
The target must be unowned, without another station, a deployed independent
shipyard, residents or an independent engineering project. Cargo limits, orbit, hostile armed encounters and station
control are rechecked physically; zero residents, excess residents, exhausted or
colliding station IDs and invalid plans reject before consuming the fleet.
Carried plans must be both structurally valid and applicable to the owner's race
before either manual or waypoint founding changes anything. Both plan pickers
omit incompatible saved templates; a legacy incompatible order copy remains
visible and disabled until the user explicitly replaces it or chooses None.
An impossible arrival keeps its terminal Colonize task retryable. Shared unload
and exact cargo transfer still require an existing station and cannot found one.

Waypoint authoring checks received ownership, including in a host document:
an unseen founding cannot reveal itself by rejecting a destination earlier than
the same player's PBEM turn. Receipt of ownership makes both editors refuse it.
Current residents are a preview for scheduled founding. An over-capacity manifest
warns that the excess must be unloaded or split before arrival, allowing a route
that first unloads into existing housing. Direct founding and actual arrival
still enforce the Dock limit of 100,000; no future cargo simulation runs in the UI.

Cargo minerals are deposited in full. One kit contributes its prepaid 10/10/10
stock; its deployed assets and stock are excluded from the fleet's one-third
mineral salvage. This exclusion applies to every carried orbital module, so
extra kits dismantled with the terminal fleet cannot refund prepaid assets.
Only the remaining ordinary hull/module material enters that salvage formula.
One unloaded Colony Ship therefore adds I/B/G 21/15/20, including its seed stock;
with cargo 3/2/1 it adds 24/17/21. Replaying its consumed FleetId cannot deploy or
credit a second kit. The confirmation shows station residents, housing, paid
assets, seed stock and the adjusted salvage; it does not warn about surface Hab.

The new colony supplies its dated survey/founding reports through normal
communications. Before received station evidence, native station lookup cannot
fall back to the new physical hull. The old fleet remains the sole received
representation of its cargo/population until founding evidence arrives. If a
restored mesh delivers the new native station snapshot before ColonyFounded,
that same knowledge boundary durably retires the specific source fleet linked
by the pending founding report and its observation date. Unrelated missing
contacts at the same site remain. The operational message keeps its original
delivery date, and a later outage cannot resurrect the consumed source. Both
the pending contact and colony snapshots use existing save v118 records;
orders v49 and race v3 remain unchanged. Host reload,
real decoded manual/waypoint PBEM orders and export before/after receipt exercise
this boundary. No annual simulation is added to authoring or confirmation.

This remains a prepared-host founding slice. Campaign setup/import/restart stay
closed to Human and Computer pending native support/growth,
paid advanced hull progression and actual Computer startup → replacement → paid
second-colony acceptance. A test driving ordinary orders is not that AI acceptance.

## Implementation stage 5: radiation and paid station protection

Native residents now receive one annual stellar dose after cargo, combat and
completed station projects, before the final colony snapshot is published. The
existing independent-orbit model supplies the prototype balance: Blue-white /
White / Yellow-white / Yellow / Orange / Red stars have background radiation
90 / 75 / 60 / 45 / 30 / 20. Surface temperature, gravity, surface radiation,
magnetospheres, Biology adaptation and stellar luminosity cycles do not change
orbital exposure. This is a maximum tolerated dose model, not the surface comfort
range: the race's radiation **maximum** is its orbital tolerance; its minimum
is not a requirement to irradiate residents.

`exposure = max(0, background - screen protection)`

`annual losses = ceil(residents * min(max(exposure - tolerance, 0), 100) / 500)`

Losses are whole people, at most 20% per year, with overflow-safe integer
arithmetic. Safe doses cause no radiation casualties. The UI safety score is
100 for a safe dose, otherwise `-min(100, 5 * excess)`; the explicit dose and
resident loss estimate accompany it. There is no separate radiation output
penalty or native growth/support system in this slice: fewer actual residents
reduce next year's existing output. An emptied surviving station keeps its hull
and ownership; actual combat destruction retains the catastrophic-loss rule.

Stations of this civilization may fit **one** existing screen in a defense slot:
Bulk / Composite / Advanced give 20 / 40 / 60 protection. Screens do not stack;
armor/shields compete for the remaining defense slots. Bulk has narrow native
early access without research levels. Composite still requires Construction 18
and Biology 10; Advanced requires Energy 16, Construction 22 and Biology 14.
Their catalog work/mineral prices are unchanged. Ordinary stations do not acquire
screen slots/access; independent habitats and fleet-based shipyards retain their
own rules and fitted protection.

The default paid startup includes Bulk (50 work, I/B/G 40/10/10). Yellow
background 45 becomes dose 25, safe for the default radiation maximum 40. The
updated stage-3 table includes this real screen bill. An explicitly unshielded
custom starter pays only for installed assets and must actually be safe at its
normalized Yellow capital; unsafe or unaffordable starts reject atomically,
without changing the race or granting hardware. Advanced starter screens require
their normal tech. Population, starting stock and miner/replacement costs remain
unchanged by this protection purchase.

Existing Orbital Construction kits retain their unshielded Dock and their old
60 work / I44 B34 G37 module price (83 / I57 B34 G53 for a Quick Jump 5 Colony
Ship). No serialized payment marker distinguishes old and new kit manufacture,
so adding a screen to deployment would grant unpaid hardware to legacy fleets.
Founding therefore installs no screen. Choose a quiet star or fund a subsequent
station refit; unsafe founding can lose residents in its first year, and the
confirmation previews that dose. Candidate suitability uses this actual bare
founding fit, while an owned capital uses its received fitted screen. Kit salvage
and finite seed stocks keep their existing rules and values.

A refit pays the full resulting fit (a Bulk-fitted Dock is 74 work and I/B/G
52/16/18). The old fit continues operating until completion. Completion preserves
station identity/residents and supplies the new protection before that year's
dose; an unfinished or mineral-blocked refit does not. Actual evacuation before
the dose reduces the exposed resident base. There is no free screen retrofit for
old saves or existing founding kits.

`NativeOrbitalRadiationLoss` uses the existing delayed colony report channel,
64-bit resident-loss payload and observation/receipt dates. Physical changes
stay hidden until their normal colony snapshots/reports arrive, including host
reload and PBEM export. Received suitability uses the received own station fit;
settlement candidates use the paid founding kit. Station Details, System Details,
the station designer and founding confirmation show received exposure/protection
and a scalar current-condition casualty estimate. They never advance a future
year; pending refits are previews, not installed protection. Surface Hab and
terraforming are not advertised as native orbital protection.

Manual Terraform, Min Terraform and Max Terraform are structurally inapplicable
to native station residents. The common production applicability guard rejects
single/batch orders and templates, hides the choices and freely retires old
partial, fully paid, autogenerated and persistent rows before spending. Cheap
queue estimates skip those same rows. A legacy Yellow Dock with Energy 2 has
86 work: its 74-work Bulk refit must complete before the annual dose rather than
lose 36 work to surface improvement and then lose 250 residents. Ordinary empires
retain surface terraforming and the surface-based Min Terraform stopping rule.

Native PlayerView preserves the safety already calculated from received station
evidence while reconstructing colony snapshots. It must not overwrite that score
before stations/native residents are copied: otherwise a received Bulk-protected
capital would keep screen 20 and queried safety 100 but serialize -25 in its
habitability/observedHabitability fields. PBEM round trips preserve consistent
fields before a hidden protection loss and update them only on receipt.

Native template creation/editing enforces the same applicability rule before an
order is queued and on the host. Terraform-only drafts cannot be saved into an
unusable library entry. Inapplicable choices are disabled and old steps are
marked unavailable; existing programs can still be deleted or repaired by
removing/replacing those steps. Pending edits keep the owner's actual race,
and rejected edits cannot replace a legacy entry or clear another default.

The archive reader restores templates by structural validation rather than
executing SetProductionTemplateOrder. Structurally valid native Terraform/industry
programs from old v119 files remain loadable, while malformed steps, duplicate
names, multiple defaults and oversized libraries are rejected. Existing host and
PBEM archives reopen for repair/deletion; new inapplicable edits still reject.

Pending renames explicitly mark the source half of an adjacent delete/save pair.
A shared helper applies only that marked pair atomically: if the replacement is
inapplicable, the original library/default flags remain intact. An independent
Delete followed by a rejected Save still deletes its source. Host execution,
planned production and the actual Qt preview agree, including genuine v119/v49
drafts/packets whose editor-generated descriptions restore intent. Modern
save120/orders50 persist the flag even in host inboxes without descriptions.
Valid renames, standalone deletion and later orders remain available without
copying world history or simulating years.

Save v119 appended the report/event kinds without new serialized fields.
Save **v120** / orders **v50** add the explicit template-rename intent; race v3
remains unchanged. The genuine
`tests/fixtures/native-orbital-v118-radiation.suns` was produced by the unmodified
v118 writer at main `24994bc` before this change. It loads as an unprotected Dock
with 25,000 residents, loses 250 on the next Yellow year, and survives a real paid
refit/order-file round trip without gifting hardware. Its source generator is
kept beside the fixture and must be rebuilt against that old revision.

Prepared-host, arithmetic, real queue/refit, old-file, delayed report and Qt
received-fit regressions cover this stage. Human/Computer campaign creation,
import and restart remain gated. Stage 6 below adds life support/growth; next are paid
advanced hull progression, then actual Human/Computer startup → replacement →
second-colony acceptance and comparative balance. #50 stays open; #53/#63 frozen.

## Implementation stage 6: paid life support and native growth

This prepared-host slice follows merged #287 at main `99b47de`. It does not
enable Human/Computer setup, import or restart. Prices and growth are prototype
balance; paid hull progression and actual Computer expansion acceptance follow.

### Annual support and finite kits

One support unit covers **up to 25,000 residents for one annual bill**. Each unit
uses **1 kt each of I/B/G** and up to **2 work**. Annual basic support may consume
all available gross work in a tiny colony, while paid supplies still allow births;
this avoids a permanent one-work startup deadlock. Work cannot become negative.
The gross Energy/resident formula from stage 3 is unchanged.

The same priced consumables can be assembled into reserve kits. Assembly costs
the full 2 work and 1/1/1 kt per kit. After buying the current bill, automatic
assembly may buy up to one further annual bill, within remaining work/materials,
until the reserve reaches three current bills. These expenses precede research
allocation and discretionary construction. Larger previously paid inventories
survive evacuation/refits; they are not discarded when the target shrinks.

Reserve is stored as **paid kit units**, never a population-independent year
count. Three kits can cover 25,000 people for three bills or 75,000 for one bill;
immigration cannot multiply that coverage. Kits remain local to the inhabited
station. Battle destruction loses its remaining residents/kits; a paid refit
preserves the entire resident/service record. Empty surviving stations consume
nothing and retain their finite unused inventory, without creating residents.

| Current condition | Result |
| --- | --- |
| All current units can be bought | Normal service; net work and growth available; spare work/materials can assemble reserves |
| Purchases plus reserve cover the bill | Reserve service; everyone survives support, with no native production or growth |
| Only some residents are covered | Buy affordable units and consume finite kits; lose `ceil(uncovered residents / 10)`, no native production or growth |
| No residents | No bill, no births and no reserve assembly |

Partial purchasing matters: one newly bought unit plus one stored kit supports
50,000 people. With only one kit and no stock, 25,000 of those 50,000 are covered
and 2,500 are lost. This is 10% of the unsupported part, not an all-or-nothing
penalty for a nearly affordable bill. The same resolver can recover next year
after real supplies arrive; its potential-output calculation ignores the prior
failure state. Atomic annual guards prevent duplicate billing/loss/growth.

Applicable queue items also require Normal service to finish. Reserve, Failing
and empty native stations retain already paid work without consuming project
materials, materializing ships or reporting completion. Restoring Normal service
allows that same project to finish, including when its remaining work is zero.
This is a service gate, not a zero-work gate: a supplied colony may complete paid
work while allocating all new output to research. Queue origin indices remain
intact for forecasts and cancellation; the other civilizations' rules are unchanged.

At 25,000 residents and Energy 0, gross work is 50. The first normal bill plus
one reserve kit uses **4 work and 2/2/2 kt**, leaving 46 work before research and
construction. At 100,000 residents, four units plus four reserve kits cost
16 work and 8/8/8 kt from gross 100. Actual growing populations change later
bills and reserve targets. The original capital endowment and founding-kit
material prices remain unchanged: leftover 100/100/100 and founding stock
10/10/10 are real raw supplies, not free assembled reserve kits.

### Growth, phases and observations

Support resolves after actual mining, movement, normal arrivals, combat and
bombardment, before research/manufacture. Completed refits and deferred mobile
cargo then precede the existing annual radiation dose. Positive growth follows
radiation and uses the race's 1–20% growth rate (current default 15%), with the
actual surviving hull's capacity. Full rate applies through 25% capacity, then
the Stars!-style quadratic crowding factor `16*(capacity-population)^2 /
(9*capacity^2)` applies. Whole-person growth has a minimum of one while there
is supported eligible population and free capacity; it never exceeds housing.

Only Normal service and a safe orbital dose permit births. Unsafe radiation
still removes actual residents separately, after support losses, without double
counting deaths. Surface temperature/gravity/radiation and factories/mines do
not determine native growth. Deferred arrivals after the support boundary cannot
enlarge the already paid growth allowance; ordinary arrivals before it pay in
the current bill. Refits do not create people or erase purchased support.

One final owner observation captures the paid stock, service and newborn people
through the ordinary dated survey/outbox path. HQ sees it on receipt; hidden
remote shortages, reserve use and births do not refresh panels or History early.
Its completed economic record takes precedence over earlier scans of the same
year as one packet, so old stock cannot be combined with newborn residents.
Fresh scans from the following year remain eligible for delivery.
Status-change/reserve/loss reports retain their observation date through reload.
History uses the received annual net-work record while the station is known to
survive, preserving its mixed-year asset provenance and destruction rules.

UI support costs and population change are current-condition scalar estimates.
They use only received stocks/fits and accepted local cargo, without predicted
mining, arrivals, future refits or a future-year simulation. The legacy queue-only
forecast never converts a native population estimate into surface residents.

Production uses one current support quote for both net work and the mineral
budget, after accepted local cargo. It subtracts that quote's current bill and
reserve assembly exactly once before the bounded queue estimate. A paid-work
project has no completion date if this remaining stock cannot cover its recipe.
The row's waiting flag, shortfall tooltip and detailed stock summary use the
same received budget, including when hidden host stocks differ. No future
mining or delivery is added to make the estimate affordable.

Save **v121** persists kit counts, service, paid work/material units, the annual
net-work record and growth guards in physical/received/pending native records.
It appends the three support report kinds. Orders **v50** and race **v3** remain
unchanged. Older native files load with no prepaid kits or invented annual
receipts; the first real year pays from their real stock. Genuine v120 host/player
fixtures from unmodified `99b47de` verify this migration and continuation.

## Implementation stage 7: paid native station hulls

This slice starts from merged #288 at main `3115091`. Native Human/Computer
setup, portable import and restart remain gated until the actual campaign
startup/expansion acceptance. These are initial Suns! balance values, not Stars!
station statistics. Existing generic hulls and prices stay valid.

| Native-only hull | Construction | Weapons / defense / electronics | Armor | Work | I / B / G | Residents |
| --- | --- | --- | --- | --- | --- | --- |
| Orbital Citadel | 6 | 8 / 8 / 6 | 2400 | 240 | 100 / 60 / 80 | 500,000 |
| Orbital Bastion | 14 | 16 / 16 / 8 | 9000 | 750 | 300 / 240 / 270 | 2,000,000 |

Research unlocks a choice, never a free station. The normal queue pays the full
hull and every fitted component: with Bulk screen, Citadel costs **290 work,
140/70/90 kt** and Bastion **800 work, 340/250/280 kt**. Shipyard/refueling are
ordinary fit services; screens, weapons and electronics retain their access
rules. The technology catalog lists the racial/research requirements and housing,
and the station designer shows the received residents against the draft capacity.

Citadel is structurally Starbase class; Bastion is Fortress class. Support and
gate slot requirements use that explicit class, not appended enum values. This
does not give the civilization Network or Infinity Gate access belonging to the
Stargate Specialist. Native stations still die through the shared combat rules;
more armor and slots improve defense without weakening total resident loss on
destruction. Ordinary races cannot order either native hull at any research level.

Refit completion retains station identity, every resident and the whole support
record, including already paid kits. The old hull remains operational and its
housing applies until all work and minerals are paid. Subsequent normal annual
support, radiation and growth use the completed fit. Generic Dock / Starbase /
Fortress housing remains 100,000 / 500,000 / 2,000,000 for existing assets.

A smaller hull cannot be queued above its housing limit. Authoring uses received
residents plus accepted cargo transfers, so evacuation can precede the refit in
one turn without consulting hidden host changes. Execution rechecks physical
housing. If residents outgrow an admitted shrink before completion, the queue
pauses and retains its work/origins until evacuation makes space. Cheap UI
estimates show the housing wait and withhold following completion dates; there
is no future-year simulation or polling.

The production preview replays local cargo and queue edits in submission order.
Cargo before a refit changes admission; later accepted unloading preserves the
already admitted refit and its queue index, while the final housing estimate
shows the wait. Cancel/reorder therefore target the same row as the host. The
shared order-boundary replay uses one state copy and does not calculate a year.

Save **v122** / orders **v51** append the two hull identities without changing
the native population/service record; race v3 is unchanged. All station channels
use the same validity rules, including Bastion's 40-component fit. Genuine
synthetic host/player v121 and orders v50 were written against unmodified
`3115091` before implementation. Their actually paid generic Starbase, residents,
reserve and queued generic Fortress survive migration with no conversion gift.
Tests exercise paid upgrades, research access, housing waits/evacuation, all fit
channels, delayed completion reports, PBEM round trips and the actual Qt designer.

Next: actual Human/Computer campaign startup → replacement miner → paid second
orbital colony, then enable the trait only after the full first-playable checks.
#50 stays open; #53/#63 remain frozen.

## Direction supplied by the user

- Population lives on orbital stations. Destruction of its inhabited station in
  battle kills every native resident still aboard: this is the central vulnerability.
- Its strength is developed orbital technology and stronger station hulls. Exact
  hull statistics, prices and research prerequisites are still balance work.
- Mining is exclusively remote, available from the start. The starting economy
  must include working mining ships and equipment, not a late research promise.
- Surface gravity and temperature do not constrain this civilization's orbital
  population; radiation must affect it. This follows the previously discussed
  orbital direction, not an assumption that living in orbit makes radiation safe.

On 7 November the user explicitly accepted the total-loss rule for residents
remaining on a destroyed station. Residents physically evacuated beforehand
remain on their surviving transports; an evacuation order alone is not a rescue.

## Checked Stars! reference and deliberate Suns! differences

The original [Stars! Player's Guide, chapter 22](https://www.bestoldgames.net/download/games/stars/stars-win-manual.pdf#page=213)
describes station-bound population, hull-based capacity and loss of the residents
when the base is destroyed. It also retains environmental suitability, allows
limited innate mining alongside mining ships, and ties production to Energy.
Thus radiation-only suitability and strictly ship-based extraction are our chosen
adaptations. Its other bonuses and penalties are not automatically adopted.

The [Technical Reference Guide, starbase hulls](https://www.bestoldgames.net/download/games/stars/stars-win-guide.pdf#page=25)
identifies Death Star as AR-exclusive; Ultra Station requires Improved Starbases.
A stronger native hull line is the Suns! direction, not a claim that every larger
Stars! station was exclusive to AR.

## First playable slice

### Population belongs to the inhabited hull

Native residents and capacity must be tied to the actual inhabited station.
Larger researched, paid hulls provide room for more residents and stronger
orbital fittings. The initial station is affordable and usable from the start;
ordinary late-game habitat technologies cannot be its hidden prerequisite.

This differs from current `Planet::habitat`: that is a separate permanent
installation which can survive station loss using emergency reserves. Ordinary
empires' existing habitats keep that behavior. Their residents must not acquire
native station-destruction casualties merely because both live in orbit.

Actual battle destruction triggers the native loss once, in physical resolution.
A paid hull upgrade/refit, temporary damage, exhausted supplies or loss of a
shipyard module is not a battle destruction. Upgrades preserve real residents;
refits to insufficient housing require an explicit capacity/evacuation rule.
Already evacuated colonists aboard surviving transports are not station residents.

There is no post-explosion survivor pool, escape-pod fleet, surface resettlement
or automatic rescue. Physical station loss removes its remaining native population
exactly once; colony-loss/ownership cleanup must not leave a productive empty
native colony. Battle evidence and population loss reach HQ through ordinary
delivered reports.
Hidden combat must not refresh population panels or forecasts early.

### Exclusively remote mining, including owned orbital colonies

No native surface mines, population-powered innate extraction or free mineral
income. Remote mining ships work both unowned planets and their owner's orbital
colonies. Hostile ownership remains a real restriction. Ordinary races retain
their existing mining rules; the new capability is not a global permission.

Start with an operable basic mining fit and the ability to manufacture replacements
from year one. This means hull, mining component and legal engine availability,
a real initial miner and fuel, enough initial I/B/G and a viable production
budget. Early access is scoped to this race; it does not grant high research
levels or all advanced mining equipment to every empire.

Deposits, concentration, extraction, stocks and cargo remain physical. Current
remote mining deposits output in the planet's mineral stock, shared with the
native station and counted exactly once. Stage 2 supplies its orbital cargo access.
A destroyed miner stops extraction even when HQ still holds its older telemetry.
Work-here orders and arrival waypoint tasks must share the same eligibility rule.
Race design/import must handle conflicting mining restrictions explicitly.

### Radiation, with no surface temperature/gravity penalty

The native population's suitability/growth and supported output must be
independent of surface temperature and gravity. Radiation remains relevant.
The existing independent-orbit model uses stellar orbital exposure and paid
radiation screens; stage 5 reuses this baseline. Display
orbital exposure separately from surface radiation and never imply that a surface
magnetosphere shields the entire orbital station.

Exact native radiation/growth/output curves and early protection are still
prototype balance. Compatible race presets must be explicit; an imported
radiation-immune preset must not quietly erase the remaining environmental
constraint or be silently rewritten. Starter conditions and legal protection
must be budgeted so the capital can sustain itself.

### Orbital industry and founding

Proposed AR-style economic identity: orbital output depends on real supported
residents and Energy progress, with no native surface factory economy. The user
has not selected a resource formula, efficiency coefficient or factory policy;
these are implementation proposals rather than accepted numerical rules.

Keep the normal 25,000-person total as the proposed comparison baseline. A native
capital, initial mining ship, stocks, fuel, support and research/manufacture must
form one playable budget. A second settlement needs transported real colonists
and a paid orbital founding capability, including finite initial support.
An ordinary colony module must not create a free late-game Starbase.

Larger native hulls and orbital facilities require actual research and payment.
Their advantage should be capacity, fittings/protection and a distinct research
path, not free ships or an across-the-board technology grant. Costs, capacities,
slots, startup output, growth and upkeep are recorded together in the first
implementation PR. Existing habitat values are references, not automatic native
starting endowments.

### Cargo, landing and ownership

For this first slice, native colonists can occupy their own inhabited station or
their own transports, never `Planet::population` or an ordinary independent
habitat. On 7 November the user chose to retain the shared `UnloadAll` command
with `Colonists` / `All`: the receiving population depends on the unloading
empire's race. Ordinary empires unload onto the surface; native orbital empires
unload into their own inhabited station. The UI should identify that receiver
without requiring a separate unloading command. This supersedes the earlier
proposal to reject those shared unloading policies for natives.
The following are implementation requirements, not changes enabled by this PR:

| Existing path | Required native behavior |
| --- | --- |
| `SetFleetColonistsOrder` (`Colonists aboard` final manifest) | Reject for natives before changing fleet cargo, surface population or freight records, for both loading and unloading targets. This order names a surface colony and must not be reinterpreted as a station transfer; use an explicit orbital endpoint instead |
| `TransferCargoOrder` with colonists and a surface planet endpoint | Reject in either direction, including an owned planet; no surface-to-orbit fallback. Reject the whole exact manifest before moving minerals or people |
| `TransferCargoOrder` with an explicit orbital population endpoint | Use the actual native resident pool only at an owned, surviving inhabited station; require co-location, real available residents and hull capacity. Native stations also access the world's shared mineral stock; ordinary independent habitats remain population-only. Keep the exact manifest atomic; reject an absent, destroyed, hostile or full receiver |
| `UnloadAll` with `Colonists` or `All` | Resolve native colonists to that owner's surviving inhabited station, up to free hull capacity; excess remains aboard. Ordinary empires retain surface unloading. `All` processes minerals by the ordinary stock/ownership rules, independently of how many residents fit |
| `UnloadAll` with `OrbitalColonists` | For natives, use the same station receiver and capacity checks as shared unloading; this policy is optional, not required for unloading. Ordinary empires retain their independent-habitat receiver |
| `LoadAllAvailable` with `Colonists` / `OrbitalColonists` | Reject the surface policy for natives; the explicit orbital policy loads real native residents, subject to its reserve and transport capacity |
| Fleet-to-fleet transfers | Keep ordinary ownership, co-location, cargo capacity and physical conservation checks; they do not establish ownership of a planet |

For native shared unloading, an absent, destroyed or hostile station accepts no
colonists; they stay aboard. A full station also leaves them aboard, and partial
capacity transfers only the number that fits. `All` may still unload minerals
where ordinary mineral unloading is legal; a blocked population leg does not
discard minerals or make a legal mineral transfer fail. Hostile ownership and
orbital-control restrictions continue to block transfers that are not legal.
Neither a successful population transfer nor a mineral-only delivery constructs
a station or changes ownership. Resolve the native receiver once in shared core
logic used by authoring/preview, arrival execution and decoded PBEM commands.
Physical execution rechecks ownership, station survival and capacity on arrival;
an old waypoint must not fall back to surface population after station loss.

Native fleets cannot conduct ground invasion in this first slice. Both explicit
hostile `TransferCargoOrder` and the population leg of arrival unloading must
reject before calling `invade_colony`, consuming attackers or changing ownership.
Add the same guard inside invasion resolution so imported/delayed commands cannot
bypass it. There
is no station boarding, conversion of a captured surface colony to native housing,
or free founding by unloading colonists. A native empire can settle a genuinely
unowned world only through its paid orbital founding operation with real settlers.

Conversely, a surviving hostile native station continues to block enemy landing.
Its actual battle destruction kills its remaining residents and clears the native
colony's `Planet::owner` to unowned, with ordinary colony-loss cleanup. It does
not award the attacker a station or a populated colony. A later settlement uses
the attacker's normal paid founding rules. Ordinary surface-versus-surface
invasion and ordinary independent habitats keep their existing behavior.
Authoring, physical execution, delayed commands and PBEM validation must agree;
rejection reports reach HQ through ordinary delivery, not hidden-state UI checks.
The native UI must not offer the surface-only `Colonists aboard` field as a way
to load or unload residents. Its ordinary cargo planning preview must enforce
the same rejection as `apply_cargo_order` and host execution. Receiving a validly
encoded old `SetFleetColonistsOrder` in a PBEM packet does not authorize it for
this race. Check every population-writing path against the native-housing rule;
the table is not permission for another route to write native surface residents.

### Computer-player availability is part of the first slice

Support for `PlayerController::Computer` is included. Do not enable the trait for
either controller until both Human and Computer acceptance below passes; a shared
trait whitelist in `generate_campaign` alone is not sufficient. Apply that gate
consistently in setup, imported race validation, campaign creation and restart.

The computer planner must source settlers from received native station residents,
evaluate known orbital radiation/protection rather than surface Hab, and budget
remote miners, replacements, paid founding and support instead of surface mines.
It must issue ordinary design/build, cargo, movement, mining and founding orders
from its received `PlayerView`, with the same costs and communication delays.
No pre-scripted free colony, direct host mutation or omniscient target choice can
stand in for a working native computer economy.

## Implementation map and acceptance

| Area | Existing support / required addition |
| --- | --- |
| Identity, setup, race files | Enable the reserved identity only with a working start; preserve other traits and explicit compatibility validation |
| Housing and combat | Native station-resident identity/capacity; battle loss once; paid refit without casualties; ordinary habitats retain their rules |
| Mining | Extend task authoring, waypoint arrival and extraction beyond the current unowned-only guard for this race's own orbit; basic miner available from the start |
| Environment | Exclude surface temperature/gravity; explicit radiation and protection model in core and received UI |
| Economy/founding | A complete paid capital-to-second-colony loop; explicit orbital output, material stocks and founding payload |
| Ownership and cargo | Shared unloading resolves native residents to their own station; exact station transfers use orbital endpoints; no native surface population, invasion or unpaid founding |
| Computer availability | Enable only with the Human and actual Computer startup/expansion acceptance; native population, suitability and mining planning through ordinary received orders |
| Knowledge and persistence | Ordinary PlayerView/commands/reports, versioned native state, restart, independent race files, host/PBEM round trips and deterministic continuation |

Acceptance must exercise an actual new campaign through first replacement miner
and second colony, no-miner extraction stopping, owned-orbit mining, identical
results across temperature/gravity changes, radiation exposure/protection, and
station destruction versus ordinary refit. Assert total loss of the residents
still aboard, survival of already evacuated colonists on surviving transports,
and no rescue from an evacuation command still in transit. Delayed battle reports
must preserve old HQ knowledge until receipt; physical loss occurs in the battle
year exactly once. Paid hull replacement preserves the actual residents.
Compare starter output/stocks and native hull upgrades against generalist and
gate-specialist campaigns. Human and computer players pay the same costs and
use the same received evidence; no new omniscient planning is introduced.

Cargo/ownership acceptance must cover `SetFleetColonistsOrder`, explicit
`TransferCargoOrder` and arrival
`UnloadAll` with `Colonists`, `All` and `OrbitalColonists` at owned, unowned and
hostile worlds, including absent/destroyed/full stations, mixed minerals/colonists,
load-back/evacuation and delayed/PBEM packets. Assert exact conservation or an
unchanged rejected manifest, no native surface/ordinary-habitat population, no
unpaid station or ownership change, and no invasion casualties on rejection.
Exercise `SetFleetColonistsOrder` with final cargo targets both below and above
the actual aboard count at an owned live station. Assert rejection and unchanged
ship colonists/minerals, surface and station populations and freight records in
the current-year planning preview, local execution and a real decoded PBEM
packet. Verify that explicit orbital transfers still allow unloading and
evacuation; disabling a surface shortcut must not disable station cargo.
For the shared `UnloadAll` command, compare ordinary surface settlement with
native station unloading for both `Colonists` and `All`. Cover partial/full hull
capacity and a station destroyed or ownership changed after the waypoint was
authored. Assert exact population conservation, excess/blocked residents aboard,
zero native surface residents and no founding or invasion side effects. With
mixed cargo, check that legal mineral unloading still occurs when all or some
colonists remain aboard, while hostile/blocked mineral transfers do not occur.
Run these cases through preview, real arrival execution and decoded PBEM commands;
expose their actual results to HQ only through ordinary received evidence.
After destroying a native station, assert unowned status and require a separate
paid founding operation before either attacker or former owner can settle again.

Run a real new campaign with a Computer-controlled native empire through working
starting-miner extraction, construction of a replacement miner, station-to-ship
settler loading and paid founding of a second working native station. Drive every
turn through the normal computer planner and turn processor; a manually injected
order sequence is not this acceptance test. Assert real production/mineral/fuel/
support spending, zero surface population/mines, no extraction without a miner, and
expansion using received orbital suitability despite adverse surface temperature/
gravity. Include delayed/stale reports and deterministic save/reload continuation;
the planner may not spend missing physical stocks or act on hidden changes.

Current game formats are save v128 / orders v55 / portable race v3. The complete
first stationary campaign is enabled by stage 8 below. Mobile residential arks, transport-network
#53 and exotic-material #63 work remain outside this first stationary slice.
#50 remains open for implementation and later comparative balance/other traits.

## Implementation stage 8: playable native campaigns

New campaign, independent race files and Restart now offer Orbital Civilization
for Human and Computer together. Radiotroph and BRM combinations reject explicitly.
The existing paid starting kernel supplies 25,000 residents, a protected Dock,
full receiver, fueled MiniMiner and 100/100/100 kt remaining stock. Additional
surveyor/settler blueprints are free designs, not additional physical ships.
Other civilizations retain their existing starts and technologies.

The native computer policy uses only its PlayerView and ordinary research,
blueprint, ship queue, exact orbital cargo, movement, mining and Colonize orders.
It budgets support from received minerals and weakest mineral concentration;
prioritizes real miners before further expansion; sends a surplus miner to a
received new colony; and chooses unshielded founding sites by received orbital
radiation rather than surface temperature/gravity. Public unvisited stars are
valid survey targets even before a planet snapshot exists. Fleet mission memory
uses existing persisted goals and waits for acknowledgement. Production without
a fresh received closing queue waits rather than repeating an in-flight build.

Campaign acceptance includes imported Human/Computer starts among surface
empires, no-miner extraction stopping, ordinary paid replacement, actual PBEM
station-to-ship loading and paid second-colony arrival. Real Computer campaigns
on seeds17/42/123 run the ordinary planner/processor, including host reload and
an independently supplied second colony. Hidden physical stock/environment
changes cannot alter authored orders, while received economic changes can.
Prior radiation, battle loss, full cargo and paid hull/refit suites remain part
of the first-slice acceptance. Native Qt creation/restart and surface replacement
are covered. Formats remain122/51/race3; no migration gives free assets.

The first-build budget now protects early exploration on a mineral-poor start.
It reserves current support, a scalar construction-interval deficit and, when
the proposed miners cannot support a full habitat, the surveyor's price.
A single-module miner is the affordable fallback; richer self-sustaining starts
keep the pair. The unmodified Medium / Sparse seed2 regression exercises an
actual early scout departure and deterministic in-progress reload. The existing
seeds17/42/123 still verify a paid, independently supplied second colony.

This completes the first playable stationary Native loop, not all of #50.
Automatic native station decisions follow in stage 9 below. Mobile homes,
other asymmetric traits, native military fleets and comparative long-game
balance remain later work. #53/#63 stay frozen.

## Implementation stage 9: paid computer station defense and housing

The native computer policy now authors ordinary `QueueStationOrder` refits.
An inhabited hull at 80% housing targets the next larger native hull: Dock →
Citadel → Bastion, with the existing Construction 6/14 unlocks. Once the original
Energy 4 / Construction 6 / Propulsion 3 startup targets are met, a crowded
station whose next hull is locked prioritizes Construction research. Research
does not grant a hull or free fitted equipment.

An unarmed station can add at most two available ordinary hull-damaging beams
and one available shield, respecting slot limits. Existing components, radiation
screens, shipyard/refueling services and station ID are preserved. The ordinary
queue pays the full chosen hull and every fitted module, including the existing
components, under the current refit rules. Paid completion preserves residents
and finite life-support kits; battle destruction keeps its existing consequences.

The current closing economic receipt, an empty queue and a live inhabited
shipyard are required before authoring a project. Mining shortages, pending miner
construction and the first scout/settler keep economic priority. An unaffordable
first settler for a known safe target retains its savings rather than buying a
discretionary defense fit. Emergency support cannot fund a station project.

The received mineral budget must cover the complete refit after the immediate
support bill, one full annual bill for the target housing capacity and the
construction-interval deficit of the existing housing at today's production and
locally active mining rates. Unknown concentrations contribute no assumed income;
assigned miners still travelling to the colony, miners dispatched elsewhere
this boundary and miners with pending commands contribute none. This bounded
arithmetic walks no future years and runs only during actual computer planning.

Acceptance covers the real paid Citadel/armed-station completion against a
no-refit mineral control, preserved ID/residents/screens, Construction/Bastion
progression, an existing queue, stale economic reports, scarce supply and a
funded construction bill lacking survival reserves. Hidden physical changes and
collection storage order preserve the received plan. Host save/load and an ordinary
order-file round trip preserve both the authored plan and the resolved queue,
population, fitted station and mineral stocks. Existing actual Human/Computer
startup/replacement/second-colony campaigns remain acceptance coverage.

Complete GCC 14.2 / Qt 6.12 Debug build; focused2/2 in2.34s and full141/141 CTest in146.09s passed. All178 local documentation targets in seven related documents were checked.
Save128 / orders55 / race3 remain unchanged. This implements baseline station
arming and housing decisions. The first fleet policy is described below.
Replacement of obsolete weapons, other traits and comparative long-game balance remain open under #50;
#53/#63 stay frozen.

## Paid guard fleets for native computer empires

The native computer defends inhabited orbital colonies when a received fleet
contact is at most six years old and its uncertainty region is within 100
light-years of the colony. Lost contacts and identified scout-only fleets do
not require a guard. Once the startup research is complete, a threat can
prioritize Weapons 3 for the X-Ray Laser, after any locked housing upgrade.

An idle armed fleet without settlers, mining equipment or a native founding
module can hold a threatened orbit. One confirmed defender remains on orbit.
Other guards with current telemetry and no more than
40% damage can move to the nearest uncovered threatened orbit within their
fuel range. A guard assignment reserves the destination until the normal fleet
goal is resolved. Guard scanners remain available during defense. All movement
and fighting use ordinary fleet orders, delivery and battle plans.

An uncovered threatened colony can commission one guard in its local shipyard
with an empty, current received queue. Miners, the first surveyor and settler,
and station upgrades have priority. The ordinary military design policy fits
researched hull-damaging beams with positive range within the yard's mass limit.
The mineral budget includes current support, the construction-interval deficit
at local mining rates and a full bill for the inhabited hull's capacity after
completion.
The colony pays the actual hull and component costs through its production queue.

Coverage includes stale and undelivered threat reports, station support
reserves, actual paid construction, confirmed and incoming defense assignments,
reserve transfers and guard fire in open-space battles.

## Paid weapon modernization and mining handoffs

After startup, a delivered threat can direct research toward a substantially
stronger beam that the race can unlock with Weapons alone. The policy considers
unlock levels up to two above current Energy. A locked housing upgrade still
has research priority.

At a threatened colony, an available beam can replace an installed beam when
the defensive score (power × (1 + 0.2 × range)) improves by at least 25%.
The replacement preserves range and multi-target fire where present. A station
refit preserves the other components and services and can share a paid housing
upgrade. A guard refit preserves the hull and component placements, and uses
the ordinary shipyard job to upgrade one ship. The planner keeps a refitting
guard available at its current orbit until the job completes.

Fresh colony queues, a working shipyard, mining and expansion priorities, and
the life-support reserve apply to both upgrades. Stations pay their ordinary
full refit cost. Guards pay for the installed parts and their installation,
with the existing salvage credit for removed parts. A miner can leave a
working orbit only when the remaining miners are confirmed working there and
can meet its supply target. An incoming replacement counts toward the future
allocation until it begins mining.

### Campaign comparison

Run `generate_campaign` with Tiny / Normal, the Terran preset for all three
computer empires, and the Generalist, Stargate Specialist and Orbital
Civilization traits. Rotate that order left by 0, 1 and 2 places for seeds 17,
42 and 123 respectively. Advance each campaign with 120 ordinary controlled
turns. The table gives final population in thousands and the first year the
second orbital colony had normal support and a working miner.

| Seed | Generalist | Stargate Specialist | Orbital population before → after | Supplied second orbit |
| --- | ---: | ---: | ---: | ---: |
| 17 | 3,695 | 2,459 | 185 → 185 | 70 |
| 42 | 1,672 | 3,592 | 179 → 174 | 33 |
| 123 | 2,201 | 1,600 | 191 → 191 | 30 |

The orbital empire held two to three colonies in each run and finished with
one armed fleet in seed 17. The fleet refit is exercised by the funded
regression fixture. In seed 42 the confirmed handoff reduced homeworld years
below normal support from two to zero. The second orbit spent 39 years below
normal support, up from 26. The samples show a substantial gap in expansion
and population for the orbital computer. Wider balance tuning and additional
trait designs remain open under [#50](https://github.com/kotrf/suns/issues/50).

### Orbital expansion and population balance

The starting Dock had room for a single mining robot on the available
Mini-Miner fit. A colony could technically cover upkeep and still earn too
little ironium to buy another miner or a larger habitat. The planner waited
for shortages, and its expansion queue could consume the funds for housing.

Orbital Civilization can now build the Midget Miner hull. It carries two
Robo-Midgets with a Quick Jump 5 at 174 kt, within the starting Dock's 200 kt
limit. Both controllers use the same catalog and pay the ordinary mineral
and production costs. The paid starting fleet and the life-support rates
are the same.

The computer budgets mining for up to four years of population growth and a
surplus of up to 2 kt per mineral each year. It protects that income when it
hands off a working miner and resumes mining on a fresh idle report at the
assigned orbit. Settlers can take up to 2,500 residents, with actual cargo
space and a shared quarter-population budget at the source. After the first
expansion, the largest colony saves for housing when it nears capacity and
has the research for its next hull. The existing construction budget still
covers life support through the refit.

The comparison uses `84450ce` as the baseline. Use the same three Terran
computer empires and ordinary controlled turns as above. Rotate Generalist,
Stargate Specialist and Orbital Civilization left by the indicated number of
seats. Use Normal density and complete 120 turns, ending at boundary 121.
Population counts residents in colonies. A supplied second colony has normal
service and a working miner. A dash indicates that the milestone was absent
at boundary 121.

| Size | Seed | Rotation | Orbital population before → after | Orbital colonies before → after | Supplied second colony before → after | First Citadel after |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Tiny | 17 | 0 | 185,171 → 624,660 | 3 → 3 | 71 → 31 | 67 |
| Tiny | 42 | 1 | 173,661 → 454,991 | 2 → 3 | 34 → 16 | 99 |
| Tiny | 123 | 2 | 190,529 → 523,550 | 2 → 3 | 31 → 30 | 94 |
| Tiny | 256 | 0 | 220,266 → 996,083 | 4 → 8 | 21 → 14 | 80 |
| Small | 867 | 0 | 365,779 → 1,802,210 | 5 → 7 | 41 → 25 | 48 |
| Small | 2048 | 1 | 454,880 → 1,726,143 | 6 → 8 | 20 → 19 | 52 |
| Small | 529 | 2 | 75,304 → 618,020 | 1 → 4 | — → 29 | 88 |
| Tiny | 29 | 1 | 267,202 → 717,251 | 4 → 5 | 44 → 22 | 49 |
| Small | 101 | 2 | 379,060 → 1,185,565 | 5 → 8 | 22 → 21 | 65 |
| Small | 616 | 0 | 75,923 → 464,626 | 1 → 4 | — → 28 | 102 |
| Tiny | 1771 | 2 | 173,608 → 946,631 | 2 → 6 | 32 → 18 | 53 |

The baseline built zero Citadels. Median orbital population rose from
190,529 to 717,251, and median colony count rose from three to five.
Life-support casualties across these runs fell from 163,483 to 57,051.
Seed 867 still suffered 10,624 casualties, up from 1,452. The orbital
empire still trailed both rivals in total population in nine runs.
