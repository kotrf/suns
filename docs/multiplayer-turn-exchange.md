# Multiplayer turn exchange

For a persistent network game with automatic turn generation, see the
[`suns-host` setup](network-host.md). The server and client exchange the same
player snapshots and order packets described here.

Save128 / orders55 / race3 adds the trailing PQID extension: stable per-colony
production-row IDs and physical allocators, plus the same IDs in received/in-flight
owner reports. This lets Cancel/Reorder identify a surviving job despite signal
latency without confusing a completed job with a new identical batch. Historical
production/order records keep their layouts. Older reports retain zero IDs; the
editor explains an unsafe legacy edit until a real newer report arrives. Player
exports derive allocator values from received rows, without leaking hidden work.

Save127 / orders55 add [Mini-3](mini-3.md) design deletion and one-ship dock refit
orders. The new refit production kind carries its fleet/source/target IDs; all older
production kinds keep their record layout. Archive flags are gated by save127,
and new order tags38/39 require orders55. Older formats remain readable under
their existing version-specific guards; no new binary fixtures are required.

The previous save126 / orders54 change follows.

Save126 / orders54 add the Climate stabilizer kind and its conditional normalized
temperature target. Physical projects, received/in-flight surveys, drafts and
host inboxes keep that setting independently. Other engineering records keep
their previous layout; older files default target50. Race files stayv3.

Save v125 / orders v53 freeze the selected specimen source ID in recovery
arrival actions, standing tasks, delayed commands and dated fleet telemetry.
New commands bind an explicit source or unique received study/course before
transmission; they never select a new nearby object on arrival or wake-up.
Older saved tasks have target0: a fixed-coordinate attempt without pursuit.
Only RecoverSample records carry the added field; other layouts and race v3
remain unchanged. Invalid IDs or IDs on unrelated actions/tasks reject.

Save v124 adds the drifting-derelict kind, its physical velocity and classified
received/pending course. Only the new tagged kind carries extra payload; old
static and anonymous records keep their layouts. The architectural core uses
the existing globally finite specimen ledger and real5 kt cargo. Player files
omit physical motion, depletion and undelivered reports. A late study upgrades
knowledge while retaining a newer received fix. Orders remain v52, race v3.

Save v123 / orders v52 append the paid Sensor Array Kit and anchored sensor-array
identities. Physical, received, in-flight and delayed-loss deployment flags use
the existing bounded records. Old identities/layouts and native migration rules
are preserved; undelivered deployment, scans and stock remain host-only.

Save v122 preserves the native station-population/mining kernel, its received/pending
evidence and independently received station destruction. Native colony history
uses delivered colony state and fleet holds, so loss cannot leak through graphs
or PBEM exports before its report. Native freight totals are credited in the
manifest's receiving year. Population/mineral sums from observations made in
different years are marked unsynchronized, persisted through host reload and
player-turn export, and shown as gaps in the empire graphs. Inspect individual
colony/fleet history for its received values. v114/v115/v116 files migrate without
losing known populations; older native History lacks date provenance and does
not gain an invented exact total during migration. Native remote extraction is
credited from delivered mining manifests in their receipt year, including reports
already due at a resumed boundary. Pending manifests stay host-only; actual ore
remains in the world's one shared stock. Pre-v118 native extraction amounts lack
receipt provenance and remain unrecorded, including the genuine v117 fixture.
The host keeps those archived amounts, while PlayerView and player-turn files
clear unrecorded extraction amounts and site details. Received mining rows remain.
Source-bound mining outboxes also survive host reload without being transmitted
by a co-located unrelated fleet or exported before receipt.
Save v121 adds paid native support, kit counts and growth to physical/received
records, with ordinary dated delivery. Genuine v120 files migrate without free
kits or retrospective annual debits. Save v120 / orders v50 preserve explicit
colony-template Rename intent. Old
pending drafts and packets recover it from their original Rename/Save
descriptions; an ordinary Delete and following Save execute independently.
The flag survives importing, saving and reopening the host inbox, which retains
typed orders without display descriptions. Genuine v119/v49 fixtures cover both
actions. Portable race files remain v3. Orbital Civilization is now available in
Human/Computer campaign setup, race files and restart following real campaign
acceptance. Shared format122/orders51 are unchanged; native colony transfers
still require explicit orbital endpoints and ordinary command delivery.

Save v122 / orders v51 add the researched native Citadel/Bastion hull identities
to physical stations, received/pending fits, queue projects and exchanged orders.
The full 40-slot Bastion fit survives every channel. Genuine v121 host/player
files and v50 packets keep their old generic hulls, paid work, residents and
support kits; no free hull conversion is performed. Housing checks at authoring
use received residents and accepted cargo, while execution uses real residents.
Paid completion remains unknown until its normal report arrives. Portable race
files stay v3; all PBEM participants must use the same build.

## Prepare each player's race

Each participant can choose **File → Race designer…** before a campaign exists.
Choose an empire name, environment preset, primary trait, propulsion access,
hull family, remote mining and the two population operation rates. **Save race…**
writes a portable `.sunsrace`; **Load race…** reopens it for editing. The editor
does not change the current game. Send your race file to the host.

In **New campaign**, the host selects the intended player under **Race files
for:** and clicks **Load player race…** for each received file. The chosen row
receives that race's settings and switches to **Human**. Player 1 plays locally;
other human slots receive turn files. The host may explicitly change a loaded
slot to Computer. **Edit race…** edits one slot with the same form; **Save race…**
exports its settings for reuse. Cancel and failed loads leave the slot unchanged.

Race files contain only pre-game settings. Player IDs, control mode, galaxy
settings, technologies and turn credentials are assigned by the host. See the
[race file format](race-profile.md#portable-race-files).

## Playing a campaign

1. The host chooses **File → New campaign (races / multiplayer)**, sets the seed,
   galaxy size, and 1–8 empires. Load each participant's race file into its slot,
   or configure the row directly with names, race presets and Human/Computer control.
   Player 1 is human and plays locally; each remote human receives its own turn
   file. Computers submit ordinary orders automatically on the host. Homeworlds are chosen
   far apart and start with equal population, industry, minerals, orbital services
   and two basic ship designs with globally unique IDs.
2. Choose **File → Export player turns**. The app first saves the host `.suns`
   campaign, including its human turn identities, then writes one `.sunsturn` file per
   remote human into the selected folder. Send each participant only their file.
3. Participants open their file with **File → Open game**, plan normally, and
   choose **Export orders** (also the main turn button). They can save an unfinished
   draft as `.suns`; its player-turn mode survives saving and reopening. A player
   view cannot resolve the authoritative turn.
4. The host imports the returned `.sunsorders` files. The inbox retains one
   accepted submission per remote empire. Reimport prompts before replacing it;
   imported orders and tokens are saved with the host campaign. Empty orders are
   an explicit pass.
5. Once every human has submitted, the host generates computer orders from their
   own PlayerView projections and resolves the turn. Resolution
   sorts submissions by player ID, applies ownership/technology validation in the
   core, rotates all player tokens, clears the inbox and saves the new boundary.
   Export and distribute the next player turns.

This is asynchronous file multiplayer with a trusted host. There is no deployed
server, matchmaking, network login or signature verification yet. Ground invasions
and [automatic fleet combat](space-combat.md) resolve on the host through the
ordinary turn processor; participants receive only their delivered reports.
Copying a token gives its holder the ability to submit for that player that turn;
use a private channel for each participant's files. Keep the host save private.

## Envelopes and persistence

`.sunsorders` includes campaign ID, turn, a random player-specific token, issuing
player ID, typed orders and display descriptions. It contains no game state.
The host rejects another campaign/turn/player or an incorrect/expired token.
All players resolve together, and missing human submissions never silently become passes.
Computer empires have no PBEM identities; their imported order files are rejected.
The order stream rejects nonfinite coordinates and negative/nonfinite minerals.

Save v31 introduced session mode, host inbox, player tokens, racial environment
rules and projected observations; controller integration arrived in v67/orders
v21. Earlier saves retain their legacy defaults. Current saves/orders are
v124/v52; portable race files use their own v3 schema.
Multiplayer clients should use the same build.
Reopening and restarting a new-style host campaign preserves its preset choices;
a restart creates a new campaign identity.

## Player view boundary

`make_player_view` constructs a separate `PlayerView` for serialization into a
`.sunsturn`. The renderer reuses `GameState` containers for known entities; these
are a projection, not simulation authority:

- Only the recipient's race, technology, history and ship designs are included.
- The galaxy seed is omitted. Public stellar positions/names/classes remain.
- Unknown planets are absent. A basic scan delivers an estimated habitability;
  orbital survey adds physical environment and ownership, but never foreign
  population, industry, production, cargo stocks or artifact-site internals.
- Known mineral concentrations and habitability are materialized observations,
  so clients do not need the generation seed to reproduce the displayed values.
  Unowned surface stocks are current only with an immediately connected fleet
  on site; otherwise the projection does not expose their changing host value.
- Own fleets use delivered telemetry/projection, with physical pending command
  and telemetry queues removed. Undelivered survey/operational reports are absent.
- Delivered battle reports preserve observed participants and losses. A destroyed
  remote fleet's last confirmed contact remains until its result arrives; the
  host's loss ledger, delivery times and undelivered battle payloads are stripped.
- Enemy contacts use received or connected snapshots, including observation age,
  confidence, position uncertainty and gated hull/count evidence. Their equipment,
  fuel, cargo, destination and route are omitted. Route targets use the last
  reported position; detached/dead scouts' delivered observations remain available.
- Only own orbital station internals and own delivered messages are exported.

Static orbital/geological observations follow the existing survey-level model.
Ownership is the last observed owner. Host
UI uses authoritative state because the host is trusted. No claim is made that
an untrusted host cannot inspect or alter a campaign.

## Remaining layers

- Append-only resolution ledger with accepted envelopes, result hashes and host
  version, for audit/replay and recovery after crashes.
- A transport interface and authenticated network exchange.
- Advanced traffic analysis and conditional emission/combat doctrines.
- Independent computer exploration, colonization, economy and military behavior;
  [controller integration](computer-players.md) is implemented.
- Diplomacy and retreat/battle doctrines beyond the current combat rules.
- Genuinely asymmetric primary racial traits.
