# Independent native Theia
This is a fresh implementation, not a branch or a copy of the other Theia repositories. The Galaxy Z Fold 6 physical device is the acceptance target.

## First runnable increment
- C++20 deterministic initial conditions and independent host reference gravity tests.
- Native Vulkan 1.3 compute and drawing on an Android SurfaceView behind Compose.
- Small-count exact gravity and SPH as a correctness baseline. The pairwise solver is intentionally **not** the final 250k-particle solver. The next solver milestone replaces it with deterministic hierarchical gravity and bounded neighbor search.
- Paused preview, responsive settings, start/pause/reset, orbit camera and thermal/material views. No decorative particles or fabricated physics. The first thermal pressure law is explicitly provisional; measured multi-phase EOS remains a requirement, not a claim.
- Stable private signing identity, version increments, focused native tests and on-device install validation. No unsigned artifact distributed as an update.

## Completion gates
1. GPU baseline compared to host reference; make direct native render work on phone; Vulkan/sync validation.
2. Tree gravity + deterministic sorted-neighbor structure, capped lists with lossless fallback, adaptive time step; 250k measured worst case on physical Fold, temperature status only.
3. Public measured ANEOS/EOS source with unit conversions and pressure/phase tests; shock viscosity, cooling, conservation and orbit/clumps.
4. Preview geometry, free presets, measured classification, aiming and all requested views/effects, with raw particles always available. Spectacle sourced from matter.
5. Compressed exact-state replay, branching, saved runs/migration and resilience; signed in-place update preserves runs and settings.
6. UI fold/cover/half-fold tests, screenshot tour, physical diagnosis and refinement. No untested hardware performance claims.


## 0.2.0 scalable solver milestone
- The stable 18-bit Morton radix index, implicit hierarchical mass tree, exact neighbor occupancy, provisional SPH and adaptive shared KDK step execute on Vulkan. The exact small-run solver remains available.
- Standalone software Vulkan observed 250,000 particles, 130 sampled exact comparisons (0.3159% RMS and 2.5608% worst relative gravity error), an entire adaptive KDK step, and exact preservation of the prior particle state when a concentrated cluster exceeded the 256-neighbor budget.
- GPU dispatch uses sorted neighboring invocations; shared group expansion is not implemented yet. Dense particles may force a smaller shared smoothing radius, and if the cap is still exceeded the step is refused rather than silently losing neighbors. This is a provisional SPH baseline, not a measured multiphase EOS.
- This milestone connects the same tested stage schedule to Android and offers 32k, 100k and 250k modes. Actual Adreno speed, thermal behavior, and long-run energy/momentum conservation still need measurement on the Fold.

## 0.3.0 material solver milestone
The pinned iron/forsterite ANEOS tables and a hydrostatic continuum model replace the provisional pressure law at every particle count. Full GPU 250k material step and short 4097-particle continuity sequence passed on software Vulkan. 24 steps: 0.00091% energy drift from the host exact gravity diagnostic and 0.00065% angular momentum magnitude drift. These are short verification cases, not collision-scale fidelity or Fold performance proof.

## Next batch
Live tree-estimated energy/angular vector drift and exact compressed saved-run state. The replay timeline, long-run stable planets, radiative cooling and phase fractions, clumps/orbits, and richer surface rendering are still outstanding.

## 0.4.0 diagnostics and exact saved runs
Live approximate tree energy and angular vector drift use the same tree gravity potential as the solver, with a guarded zero-reference case. Compressed saved runs preserve exact particle state and camera/settings. The 250k host round-trip and the bit-exact next GPU step after file reopening were verified. Physical phone proof remains outstanding.

## 0.5.0 replay
A bounded compressed ring captures actual complete GPU states; interpolation is purely visual. Branching restores an exact recorded state without importing interpolated particles. Saved files retain exact frames, not full replay history. Software Vulkan and Android compilation passed, but physical Fold testing remains outstanding.

## 0.6.0 surface rendering
A separate high-dynamic-range material buffer and sphere-corrected depth come from the same particles, then a screen-space normal is estimated across a bounded local footprint. No background pixels become matter. Density controls the visible sample size; the Surface and Bare particles views show the same simulation. This is a screen-space surface approximation, not a mesh, physical relief, atmosphere, vapor, or a separate physics model. Actual software Vulkan picture tests on a deterministic 10,000-particle ANEOS setup passed after refining depth normals and framing; the Fold remains untested.

## 0.7.0 approach guide
The guide integrates the inverse-square two-body forecast from the actual mass-weighted particle centers and velocities, using continuum profile radii to mark contact. It displays the two dashed center trajectories and the perpendicular contact offset when paused at zero. This is an explicit point-mass forecast rather than a prediction of deformation or moon formation. The host checked 27 ANEOS starts across 3 mass ratios, 3 angles and 3 speeds.

## 0.8.0 performance milestone
Remove the single-invocation radix prefix bottleneck using all 64 workgroup lanes, four contiguous chunks per digit. It produces the same integer offsets and stable ordering without additional buffers or dispatches. The first 64 solver steps and one in 16 subsequent frames collect hardware timestamps, when the Vulkan queue supports them, by stage. Copy performance report exports observed maxima and averages, simulation progress, actual GPU limits, viewport and thermal status. It never transmits data automatically, invents a GPU timing, or calls sampled timing an exhaustive worst case.

## 0.9.0 candidate: matter phase and radiative energy
Diagnostic matter phase uses original ANEOS coexistence curves, rendered from the actual saved or live density and temperature. Opaque surface cooling reuses the spatial index, with a compensated energy ledger and persistent sub-ULP particle residual. Version-1 saves migrate to the extended state without discarding runs. This is approximate surface emission, not a complete radiative-transfer solver.
