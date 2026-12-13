# Planetary war damage and paid reconstruction

This is the infrastructure stage of #106, delivered in #209. The following
[contamination and dated-intel stage](planetary-contamination.md) adds a separate
hazard/cleanup axis without changing these reconstruction rules. Bombardment records actual factories
and mines destroyed, cumulative reconstructions and the last bombardment/recovery
years on the physical planet. Unreconstructed ruins are destroyed minus rebuilt.
Repeated bombardment cannot destroy absent installations. Surviving factories,
mines, stocks and damage remain after capture, depopulation and recolonization.
Fresh uncolonized worlds keep their original starting infrastructure.

Destroyed factories already stop contributing production; destroyed mines already
stop contributing extraction. This stage adds no extra percentage penalty and
makes no additional change to natural environment, population growth or capacity.
Existing weapon-specific terraforming reversion remains the existing rule.

The normal Production selector offers **Reconstruct factories** and **Reconstruct
mines** as one-time batches. A factory restoration costs 4 production resources
and 4 kt of germanium. A mine restoration costs 3 production resources. The
completed work restores a basic installation.

Construction 10 and a friendly orbital shipyard enable
[orbital recovery](planetary-contamination.md#orbital-recovery). With that
support, each restoration uses 2 production resources and its unit minerals.

Each completed unit restores one working installation and clears one ruin. Queue
priority, partial progress, research allocation, mineral shortages, cancellation
and forecasts all use the shared production resolver. Minerals are paid only on
completion. Existing queued units reserve ruins; excess orders are rejected and
obsolete surplus work retires without further spending. New construction creates
a new installation rather than clearing a historical ruin. Planet-specific repair
cannot be put in colony-development templates or recurring annual rules.

Owners see exact ruins/history, per-unit costs and queue completion estimates in
Production and colony status. Reconstructed installations immediately contribute
their normal output/mining from the following production/mining phase. Production
completion reports travel over the colony's real connection and add receipt-year
Reconstruction markers to History. Attackers retain delivered bombardment loss
reports; other players' exports do not include current physical damage counters.
Computer empires can queue the same paid reconstruction batches from their own
knowledge, without overriding existing work or bypassing costs.

Save v77 and orders v26 preserve counters, partial/batched repair, received
messages and history milestones. Older saves start with zero reconstruction
history; past losses are not invented. The remainder of #106 is still open:
biosphere damage, special weapons/scorched earth, technology-dependent recovery
beyond orbital shipyards and later balance work. Contamination/cleanup and dated observer estimates are
covered by the subsequent stage linked above.
