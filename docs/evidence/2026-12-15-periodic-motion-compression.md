# Periodic motion compression (WalkTheDog phase manifolds) -- where it fits

WalkTheDog (Li et al., SIGGRAPH 2024) learns a phase manifold with a vector-
quantized periodic autoencoder: a motion is parametrized by a phase `phi`, a
frequency `f`, and an amplitude `A` from a SHARED vq codebook, with
`Psi(A, phi) = A^0 sin(2*pi*phi) + A^1 cos(2*pi*phi)`. So a whole locomotion
sequence compresses to `(phi, f, A-index)` -- a few bytes -- decoded to the full
pose. The question: can we use this to compress player motion?

## The split: periodic pose vs aperiodic root

Motion decomposes into a periodic part (the gait -- legs, arms cycling) and an
aperiodic part (the root trajectory -- where the character wanders). They
compress differently:

- **periodic gait (pose) -> phase manifold.** Walking/running is a closed curve
  on the manifold; transmit `(phi, f, A-index)` and advance `phi` locally. The
  phase is a smooth periodic scalar, so the receiver advances it by `f*dt` and
  decodes the pose -- a per-frame pose stream becomes ONE keyframe a gait, sent
  only when the gait changes (start, stop, turn = a new codebook entry or `f`).
- **root (position) -> conics: one primitive, sections of a cone.** The arc
  generalises to a CONIC -- the quadratic curve -- which covers every natural
  trajectory: a line (degenerate), a circle/arc (strafe, turn), an ellipse (an
  orbit, a patrol loop), a PARABOLA (a jump, a thrown or ballistic object under
  gravity), a hyperbola (a slingshot or escape). All are slices of a cone, so
  one primitive -- a conic in a parameter (focus/eccentricity/phase, or the six
  coefficients of `a x^2 + b xy + c y^2 + d x + e y + f = 0`) -- encodes the
  whole family, the curve parameter advanced by makima and decoded to position.
  A jump is ONE parabola keyframe; an orbit one ellipse; a strafe one arc; a
  run one line -- a whole manoeuvre a keyframe, not a keyframe a tick. Fit the
  lowest- order conic that matches; makima only for the residual.

  The deep tie: a conic is a section of a cone, and the halo `H` IS the
  lightcone (the causal cone -- how far a player reaches in the delay). So the
  motion primitives and the interest bound are the SAME geometry -- conics are
  the spatial sections of the worldline cone, the halo the causal section. One
  cone gives both the compression (conic motion keyframes) and the completeness
  (the lightcone halo reads every neighbour that can matter).

This is the standard locomotion split, and it unifies with our stack: makima is
a local interpolator for the aperiodic root; the phase manifold is the periodic
interpolator for the gait. The phase even ADVANCES by makima (a smooth scalar),
so one mechanism drives both. Together the avatar stream is `O(delta_gait)` tiny
keyframes: a root keyframe on a turn, a pose keyframe on a gait change.

## Where it applies, honestly

- **V-Sekai 3D avatars (the end goal): yes, directly.** Social-VR avatars are
  skeletal and locomote with gaits; the phase manifold compresses the pose
  stream to a phase + a shared-codebook index, a large egress win on top of the
  position-layer dead reckoning. The shared vq codebook also aligns morphologies
  (human, dog, ...), useful for a mixed avatar world.
- **The Garrison 2D challenge: partly, and exactly where it is dense.** The
POSE phase manifold has no target (the challenge has no skeleton). But the ROOT
trajectory is periodic for the hotspot chasers -- the core mechanic orbits a
moving hotspot -- so a periodic/orbit predictor compresses their position
stream (a keyframe a orbit-change, not a tick), and that is the DENSEST part of
the crowd, the CPU and NIC hotspot. So trajectory-periodicity helps the score
for the looping fraction; free-wandering players stay on makima, and the
non-looping row shrink stays quantization / delta (the leader's 192-byte row).

## Net

Player motion is compressible by its PERIODICITY wherever it appears: the gait
by a phase manifold (WalkTheDog), and the root trajectory by a periodic/orbit
model when it loops, falling back to makima for free motion. For V-Sekai that
is the combined pose + root win. For the Garrison score it helps precisely the
hotspot chasers (periodic orbits, the densest crowd), with free-wanderers on
makima and the residual on quantization / delta -- so periodicity is a real
lever on the score for the looping fraction, not only a pose-layer tool as an
earlier draft of this note claimed.

## One object: everything is a phase manifold, differing only in basis

The gait, the conic trajectory, and makima are the SAME object -- a phase
manifold `M(phi)`: a state advanced by a phase `phi` and decoded through basis
coefficients. They differ only in the basis:

| motion                 | manifold / basis                     | keyframe = (phi, params)          |
| ---------------------- | ------------------------------------ | --------------------------------- |
| gait (pose)            | periodic (sin/cos), WalkTheDog VQ-PAE| phase, frequency, vq amplitude    |
| orbit / loop / arc     | conic (quadratic) -- a cone section  | phase, sweep, conic coefficients  |
| free trajectory        | piecewise-cubic Hermite = makima     | phase (= normalised time), tangents|
| recorded clip / loop   | a learned DICTIONARY of loops (WalkTheDog's codebook, each component an ellipse; use robust FSQ, not VQ) | clip/codebook id, phase, blend |

So the codec is one thing for all of them: a keyframe is `(phase, basis
params)`; the receiver advances `phi` and evaluates `M(phi) = sum coeff *
basis(phi)`; a new keyframe is sent only when the MANIFOLD (the params)
changes, not the phase. makima is the general low-order basis (fits anything
locally); the conic and the periodic bases are the structured, far more compact
bases used when the motion has that structure (an arc, an orbit, a gait).
Choosing the most structured basis that fits is the compression; advancing the
phase is the prediction; the manifold change is the keypoint. WalkTheDog itself
uses this last row: its VQ codebook IS a dictionary of animation loops (each a
closed ellipse on the manifold), so a recorded animation loop is a basis ATOM
-- the data-driven counterpart of the analytic sin/cos, conic and Hermite
bases. A keyframe then can be `(clip id, phase, blend)`: pick the loop from the
shared codebook, travel it by phase. So the basis is analytic where the motion
is simple (line, arc, orbit, gait Fourier) and a learned clip-dictionary where
it is rich (a captured animation loop), both in the one phase-manifold codec.
Wherever WalkTheDog (or any such method) uses a VQ codebook (VQ-PAE),
substitute robust Finite Scalar Quantization (FSQ): per-dimension scalar levels
give an implicit product codebook with no codebook collapse and no
commitment-loss tuning, and the code is a small bit-exact integer tuple --
which also suits the challenge's byte-exact conformance. So the clip/loop
atom's id is an FSQ code, the compact deterministic form of the dictionary
basis.

This closes the geometry: the bases are curves (conic sections of a cone, the
periodic ellipse of the phase manifold, the Hermite segment), the phase is the
parameter along them, and the halo is the lightcone -- the causal section of the
same cone. One phase-manifold codec compresses motion; one cone bounds interest.
