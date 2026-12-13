# Residual contamination, cleanup and dated aftermath

This continues #106 after the infrastructure/reconstruction stage in #209.

## Physical hazard

Neutron Bombs add 4 contamination per fitted bomb/year; Enriched Neutron Bombs
add 8. This is an explicit Suns! extension to their reference equipment ratings,
shown in the designer/research equipment description. Colony defense coverage
attenuates the dose by `(1 - coverage)`, rounded up. The physical level is capped
at 100. Other current bombs add none; conventional bombardment does not acquire
a new environmental punishment. Armed hostile orbital stations still block
bombardment under the existing combat rule.

Contamination is independent from natural and terraformed temperature, gravity
and radiation. It survives conquest, abandonment and recolonization. Each annual
resolution removes 2 points everywhere, including unowned worlds, before movement,
new bombardment and production. Newly deposited contamination therefore does not
immediately decay in the same year. Without another attack, even a saturated
world clears naturally within 50 years.

For non-immune races the temporary Hab penalty is `ceil(contamination / 5)`, at
most 20 points. Capacity and growth use that derived Hab normally; there is no
second direct population-loss roll. Radiation-immune races ignore this penalty.
Physical environment/natural baselines remain distinguishable and ordinary
terraforming does not erase the hazard.

## Paid cleanup

Production offers **Clean contamination**, a one-time batch only. Each unit costs
6 production and B/G 1/1 kt, removing up to 10 points. Normal priority, research
allocation, partial work, mineral shortages and completion-time mineral spending
apply. A final smaller cleanup still has the same unit cost. Queued units reserve
current work, preventing duplicate overbooking. Unneeded work retires without
further charge if natural decay or an earlier project has already cleared it;
previously spent partial production is not refunded. Cleanup is planet-specific,
so annual rules and colony-development templates cannot create it.

The shared forecast includes annual decay, the same cleanup resolver and resulting
population growth, assuming no new attacks. Work that will become unnecessary is
labelled **Unneeded** with its retirement year. Owner colony/Production panels show
level, Hab penalty, decay, natural clearing time and project costs. Computer
empires choose the same ordinary paid orders when their queue is empty; they do
not bypass cost or overwrite existing work. Delivered completion reports add
receipt-year cleanup milestones to History.

## Orbital recovery

With Construction 10, an owned orbital shipyard helps the colony perform two
recovery work points per production resource. A new cleanup unit costs
3 production resources and B/G 1/1 kt. Restoring a ruined factory or mine costs
2 production resources and the minerals for that installation. The last work
point of a unit still costs a whole resource.

Queues store remaining work. The shipyard rate applies when the colony spends
production, so losing or building a shipyard preserves work already paid for.
A shipyard completed earlier in the queue can help subsequent recovery in
the same turn. The Production panel shows costs based on received shipyard
information and uses the current budget for the displayed remaining resources.

## Observer knowledge

Bombardment reports carry a frozen aftermath snapshot: exact for the owner at
observation time, estimated for the attacker. Other active scanner fleets can
measure aftermath while in orbit; passive, off-orbit and heavily jammed
(interference at least 50%) observers cannot. Only planets with actual bombardment
history produce these measurements. When receivers make the same estimate in a
given year, the earliest delivery takes precedence, with fleet IDs breaking
ties. A connected scanner can deliver the estimate even after a silent ship
recorded it.

Foreign ruins use 5-installation intervals and contamination uses 10-point
intervals, bounded at 100; zero is reported as zero. These are deterministic
estimates, not current host counters. Every snapshot records observation and
receipt years. Packets use the observer's actual transmission/communications
route, and a bombardment report can wait aboard a passive bomber until it
transmits or exchanges reports locally. Source movement/destruction, later cleanup
or attacks do not rewrite an in-flight snapshot. Only delivery updates the
observer's knowledge; older packets cannot roll it back. Unchanged orbital
estimates refresh their dates without producing a briefing every year.

Turn Messages classifies aftermath reports as Combat and selects their planet.
The colony panel shows last-known ranges, observation/receipt years and age.
Player exports keep only delivered evidence and withhold current foreign physical
counters and pending reports. Hab calculations likewise use delivered contamination
estimates rather than current hidden contamination. A foreign-projection marker
prevents stale ownership intel from turning an old estimate into local truth.
History records newly delivered aftermath/cleanup milestones in the receipt year.

Save v78 / orders v27 preserve physical state, partial cleanup, delivered and
in-flight evidence, messages and milestones. v77 saves retain their reconstruction
state and start with no contamination or invented observations. Earlier save/order
formats remain readable through their existing migrations.

## Remaining #106 scope

Biosphere damage, biological/ecological weapons, explicit scorched-earth choices,
specialized recovery fleets and campaign balance remain later stages.
