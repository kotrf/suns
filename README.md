# Suns!

**Suns!** is a turn-based space 4X strategy game inspired by the clarity and systemic depth of classic games such as *Stars!*.

The design goal is a relatively small set of deep, interacting systems rather than complexity through sheer feature count.

Start a new conversation or development session with the compact
[project context](docs/PROJECT_CONTEXT.md).
For the current implementation, formats and remaining work, see
[project status](docs/project-status.md).
Historical reasons and conversation coverage live in the
[decision archive](docs/project-memory/README.md).

## Architecture

The simulation is deliberately separated from the desktop UI:

- `src/core` — deterministic, headless game model and turn processing.
- `src/app` — Qt 6 Widgets desktop application.
- `src/network` — the headless `suns-host` process and client turn exchange.
- `tests` — headless simulation tests.
- `docs` — design direction and project notes.

The central model is:

`GameState(N) + Orders(all players) -> TurnProcessor -> GameState(N+1)`

This keeps the core suitable for AI simulation, replays, multiplayer/PBEM and automated testing without requiring a GUI.

## Build

Requirements: C++20 compiler, CMake 3.24+, and Qt 6.4+ with Widgets and Network.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/src/app/suns
```

Windows builds embed the application icon in `suns.exe`. On Linux,
`cmake --install build --prefix "$HOME/.local"` installs the app, desktop launcher
and hicolor icons; the installation's `bin` directory must be on `PATH` for the
launcher. See [platform assets and route estimates](docs/mini-2.md).

For a headless core/test build without Qt:

```sh
cmake -S . -B build -DSUNS_BUILD_APP=OFF
cmake --build build
ctest --test-dir build --output-on-failure
```

Build just the network host with `-DSUNS_BUILD_APP=OFF -DSUNS_BUILD_NETWORK=ON`
in a separate build directory. It uses Qt Core and Network. A desktop build
with a Widgets-only Qt SDK can use `-DSUNS_BUILD_NETWORK=OFF`.

## Network multiplayer

Create a host save in Suns!, initialize `suns-host` with it, and give each
human player their invitation code. Players join through **File → Connect to
host…** and send their orders directly from the client. The host calculates
the next year when all humans have submitted. See the
[local and VPS setup](docs/network-host.md).

## Current playable loop

The desktop app now links exploration, planet quality, economy and expansion:

Campaign setup supports human and [computer empires](docs/computer-players.md).
Computer orders are generated automatically on the host through the ordinary
turn processor; PBEM waits only for humans. The initial controller, civilian
expansion and military phases are implemented. Planning uses each empire's
received knowledge, ordinary resources and communication constraints.

1. star positions are visible, but non-home planetary data starts unknown;
2. an ordinary scanner fly-by records a system contact but leaves planetary data unknown;
3. the later-tech penetrating scanner estimates habitability at range, while arriving confirms it exactly;
4. remain in orbit for a geological survey, then compare habitability, capacity and mineral value;
5. higher-habitability colonies grow faster and support larger populations;
6. population contributes to economic output while factories add infrastructure output;
7. queue a **Colony Ship** or invest first in a **Factory**;
8. local output advances persistent production queues over multiple turns;
9. move a completed colony ship to an orbital-surveyed system and colonize it.

Ending a turn also produces an actionable Turn Messages briefing. Survey discoveries, fleet arrivals, completed routes, fuel stalls, finished production, mineral shortages and new colonies are typed deterministic events. Remote fleet reports obey communication delay instead of exposing authoritative state through the UI.

Rare natural wormholes can appear, drift independently at both mouths and collapse. Spatial anomalies must be detected and classified before deliberate entry; weak signatures need the Electronics-6 Anomaly Detector. The anomaly panel shows last reported coordinates and uncertain exits. Transit risks the whole fleet, and missing-contact reports respect communications delay. See [wormholes](docs/wormholes.md).

Fleets may contain multiple ship designs and counts. Co-located idle fleets can be merged while preserving the chosen FleetId, or split by exact design stack into a new FleetId; movement, sensors, cargo, fuel, colonization and remote mining derive from the complete composition.

Route programs can target another friendly FleetId. Pursuers resolve the target's projected motion every turn and may use **Merge with fleet**. Their relative movement is checked continuously inside the annual turn, so a real crossing can merge the fleets at the intercept point while a closest-approach miss keeps the pursuit active. After merging, the surviving target FleetId continues its route for the unused part of the year at a Warp supported by every ship in the combined fleet. A lost target clears the route and produces a warning.

The galaxy map is the permanent workspace while Overview, Fleet, Production, Research and Turn Messages are dockable panels. Fleet orders and logistics share one panel: fleet selection, fuel, cargo and communications remain pinned above the route editor. Details and logistics expand to show ship composition, dockside loading and organization. Panels may be resized or detached, and the chosen layout is restored on the next launch.

New Galaxy and New Campaign offer Stars!-style map sizes and densities. The default Tiny/Normal map has 32 systems in 400 × 400 ly; other presets reach 1000 systems. Existing saves retain their original map. See [galaxy density](docs/galaxy-density.md).

Colony production is shown as an ordered list with per-item remaining work and a forecast completion turn. Items can be moved earlier or later before End Turn. An empire-wide percentage funds global research before local production, and unused output after each colony's queue also becomes RP. Energy 1 unlocks onboard fuel generation, Propulsion 3 a fuel-collecting safe Warp-9 drive, and Electronics 4 a long-distance penetrating scanner.

Orbital services are explicit infrastructure. The homeworld begins with a basic Orbital Dock containing a shipyard and refueling depot; new colonies must build their own dock through the local production queue before they can construct ships or refuel fleets. Ship orders require an active shipyard; existing queued ships wait without consuming production if their shipyard is lost. A friendly shipyard automatically repairs docked fleets by 20 percentage points of hull damage per year, including immobilized fleets.

Construction 3 unlocks a Field Repair Bay for ship designs, which can repair damaged fleets away from docks. Mixed fleets repair in proportion to the ships carrying the module.

A colony ship may enter an unknown or basically scanned system, but colonization requires a confirmed orbital survey. Planet quality therefore matters before the expansion decision instead of being a decorative statistic.
Successful colonization dismantles the entire fleet, deposits all carried minerals, and recovers 33% of every ship design's Ironium, Boranium and Germanium construction cost, rounded down per mineral. Split escorts or valuable ships away before founding the colony.

The numerical values are still placeholders. The current purpose is to grow a coherent playable loop while keeping the simulation deterministic and independent of the GUI.

Colony production supports one-off batches, annual factory/mine rules and saved empire templates, including an explicitly chosen default for new colonies. Biology and physical sciences unlock paid [terraforming](docs/terraforming.md); the environment panel previews attainable habitability and fully surveyed hostile worlds become yellow in Habitability mode when current technology can make them habitable.

The engine technology catalog follows the 15 normal Stars! models, with their field levels, mass, costs and speed bands. See [Stars! propulsion](docs/stars-propulsion.md) for access rules, legacy compatibility and Suns! fuel/damage adaptations.

Remote mining equipment follows the six Stars! robots, including Construction/Electronics requirements and Advanced/Basic Remote Mining access. Rated output varies by model and concentration, with minerals left on the planet for haulers. See [Stars! mining robots](docs/stars-mining.md).

Ship fitting includes [113 additional Stars! modules](docs/stars-equipment.md),
with original mass, costs, technology and access gates. The designer has search,
category and hull-compatibility filters. Logistics equipment affects gameplay.
Automatic [space combat](docs/space-combat.md) resolves physically meeting
hostile fleets with beams, torpedoes, shields, armor and persistent ship losses.
Battle reports arrive through communications and remain readable after fleet
destruction. Different empires are hostile in this first slice. [Bombardment, minefields, stealth/EW and field science](docs/strategic-operations.md)
use terminal waypoint work orders and separate emission controls. Work begins locally on arrival; Stop cancels it without changing radio mode. Station combat is implemented.

[Deep-space infrastructure](docs/deep-space-infrastructure.md) starts with paid constructor kits: permanently deploy finite fuel depots and 300 ly relays away from planets. **View → Deep-space infrastructure** offers construction coordinates, received stock/condition, fuel-delivery and refueling routes, and an optional map overlay. Each site consumes 1 mg/year; disruption and destruction follow ordinary combat and delayed reports.

Owned colonies offer **Station…** for fitted docks, starbases and fortresses. Stations defend orbit, retain battle damage and lose their services when destroyed. **Energy 1** unlocks paid **Colony defense / Auto defenses** in Production to protect against bombardment. See [stations and colony defense](docs/orbital-stations.md).

**Fleet → Intelligence…** shows dated enemy contact snapshots, quality, mass estimates and hull evidence. Radio silence can carry periodic communication/active-scan windows and wake on arrival. Sensor interference/clearance is reported with communication delay. See [reconnaissance](docs/reconnaissance.md).
