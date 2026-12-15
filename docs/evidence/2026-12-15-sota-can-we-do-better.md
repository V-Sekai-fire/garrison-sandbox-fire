# Can we do better? The literature says our design is the SOTA composition

Web search of the interest-management / distributed-virtual-environment (DVE)
literature, mapped to Garrison's design. Conclusion: our composition is the
published state of the art for this problem class, and the ideas "beyond" it
either relax consistency (which the challenge's exact-conformance scoring
forbids) or add infrastructure hops (which the one-box rule forbids). The
remaining gains are constant-factor (the per-player cost `c` and the row bytes),
not a better order.

## Our design, named by the literature

| our piece                      | the literature's name                                   |
| ------------------------------ | ------------------------------------------------------- |
| AOI / keep radius              | aura / focus (Benford-Greenhalgh CVE model)             |
| a player's prominence to others| nimbus                                                  |
| the lightcone halo `H`         | **Predicted Area of Influence (PAI)** -- Newcastle "Predictive Interest Management": aura grown by `max_speed * ft`, per object. This is EXACTLY our `AOI_KEEP + max_speed*D`. |
| dead reckoning + IM            | "Combining Interest Management and Dead Reckoning" (DS-RT) -- the published combo |
| gateway/sim + FDB consistency  | the two-level hierarchical architecture with weak consistency among server copies |
| Morton territory               | zonal / region-based interest management                |

So the lightcone-halo correction (H = max player reach over the delay) is not ad
hoc -- it is the PAI, the standard predictive-IM bound.

## What is "beyond" SOTA, and why it does not apply here

- **Dyconits (bounded inconsistency, Donkervliet 2024)** -- tune a consistency
  bound a region to trade accuracy for scale. Forbidden: the challenge scores
  byte-exact visibility; we cannot relax consistency past the one lag the rules
  already allow (the decoherence / phased halo).
- **Servo (serverless FaaS) / MetaPaper (k8s autoscale)** -- scale by adding
  machines / functions. Forbidden: one box, no proxy hop, no new machine.
- **MetaPaper's finding** is the sobering real-world datapoint: tick-based
  modifiable worlds (Minecraft) stall near 800 players because "entity
  processing dominates and cannot be parallelised by horizontal scaling alone."
  Garrison beats that by three orders because its per-entity work is tiny (a
  position + AOI, a 13-byte row), not Minecraft's modifiable chunks -- so the
  leaders reach 15,000-22,000. The wall is per-entity cost, not the IM scheme.

## The honest answer to "can we do better?"

Not in the ORDER, within the rules: territorial IM + dead-reckoning keypoints +
the PAI/lightcone halo + two-level weak consistency is the SOTA composition, and
we have it. "Better" lives entirely in the constants the literature also points
at -- lower the per-player cost `c` (dead reckoning cuts it by not re-encoding
coasting players; shrink the row 192 bytes like the leader; AVX-512 on the box)
and lower `delta` and the bytes. That is the same frontier the O(delta) and
duty-cycle analyses land on: the algorithm is settled; the constant is the game.
