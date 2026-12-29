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

## 0.9.0: matter phase and radiative energy
Diagnostic matter phase uses original ANEOS coexistence curves, rendered from the actual saved or live density and temperature. Opaque surface cooling reuses the spatial index, with a compensated energy ledger and persistent sub-ULP particle residual. Version-1 saves migrate to the extended state without discarding runs. This is approximate surface emission, not a complete radiative-transfer solver.

The native Android build succeeded. The main GPU CI runner was interrupted twice, so we verified the exact released source separately using Mesa llvmpipe 25.0.7 (LLVM 19.1.7), shaderc 2025.2 and Vulkan validation. The 250,000-particle run performed 130 exact force/neighbor comparisons (0.1128% RMS, 0.4897% worst relative gravity error) and one full cooling-enabled adaptive KDK step in 15.0607 s on that software device, 173 neighbors after adaptation. The 4097-particle hot test found 2246 sky-exposed and 1851 shielded particles and conserved the independent cooling request including the persistent residual. This is not a phone benchmark.

## Cutaway and shock-front candidate
Cut open independently of the selected picture mode: clip each actual billboard sphere to a plane through the initial system origin perpendicular to the camera. Particles in front of the plane disappear; intersected spheres have planar cut depths. A shock marker records resolved artificial-viscosity dissipation from the actual two half-kicks, using a float-resolution threshold, not arbitrary heat or a painted ring. Both marker time and specific energy live in the exact particle state; replay selects only markers at or before the displayed time, and ages them in simulated seconds. The glow is a visual interpretation of measured viscosity heating, not a separately validated shock-front tracker.

## Clump analysis candidate
The analysis uses deterministic friends-of-friends components linked at 1.55 mass-resolution spacings (reference rock density 3300 kg/m³), followed by removing mechanically unbound particles and re-linking survivors. It uses a rigorous weak-potential bound for calm particles and the host gravity tree for uncertain members, removing borderline estimates conservatively. See [Genda et al. 2012](https://doi.org/10.1088/0004-637X/744/2/137) and [Emsenhuber et al. 2024](https://doi.org/10.3847/PSJ/ad2178) for related FOF/binding analysis methods; our particular threshold and implementation are explicitly approximate. Minimum resolved clump mass is ten times the largest simulation particle mass; unresolved matter is reported. Two-body osculating eccentricity, semi-major axis, period, and a fluid Roche limit are calculated relative to the largest remnant. A post-mixing small bound group whose pericenter exceeds the Roche estimate is only a moon-seed candidate, not a predicted Moon. There is no claimed thermal or long-term orbital stability.

Clump analysis reuses the existing bounded replay-compressor input once every 0.20 simulation units (about 161 simulated seconds), on its worker instead of blocking the renderer. The memory budget includes analysis membership, and an analysis failure does not lose an otherwise good frame. A visible report names its sample time. Optional labels follow the actual live or interpolated recorded positions of the last classified particle IDs, and disappear after 0.25 simulation units without a newer analysis. Branch/reset clears later results, and reopening an old saved run recalculates analysis rather than storing stale classifications. Host tests identified the actual 250,000-particle initial Earth and Theia as two separate mechanically bound bodies (1.0 and 0.12 Earth masses, no unresolved mass; 1.2–1.8 s in the desktop software environment), removed a fast bridge, and verified circular orbital elements, cut-aware labels, and replay-worker reset. Fold throughput remains unmeasured.

## First actual small-resolution impact sequence
`vulkan_spatial_test ... impact` starts the normal 2048-particle, 45°, 1.08× escape-speed, 0.12 mass-ratio ANEOS scene and runs the production cooling-enabled KDK pipeline. On local software Vulkan it completed 822 steps up to 22.0696 simulated minutes, including the first sampled cross-origin separation less than one smoothing length at 18.0155 minutes and more than four minutes beyond it. Worst corrected energy drift was 0.018792%, angular drift 0.0158569%, and peak temperature 17,221.5 K. The threshold is a measured close SPH encounter, not a sharp solid-contact definition. The initially unrelaxed low-resolution bodies also reached roughly 12,300 K before that encounter, so this proves numerical continuation and ledger behavior, not a physically converged collision outcome. Discrete pre-impact relaxation and resolution convergence are now explicit next priorities. The extended run is opt-in rather than a repeated full CI job.

## Material and vacuum boundaries
The raw mass-kernel average smoothed sharp iron–rock density jumps into intermediate densities and underestimated density at the vacuum surface. This produced erroneous pressure and temperature before contact. The correction follows Ruiz-Bonilla et al. (2022), [Dealing with density discontinuities in planetary SPH simulations](https://arxiv.org/abs/2202.00472), equations 12–15. The signed material imbalance is computed with the existing density pass; an additional bounded neighbor pass estimates pressure and temperature with weights favoring less imbalanced neighbors. The pinned ANEOS pressure inverse is monotone at every tabulated temperature, verified by regression; coexistence plateaus retain the closest density to the raw estimate. Specific internal energy is unchanged. Pressure, sound speed and viscosity limiter are evaluated with the corrected density; invalid inverse estimates fall back to raw density and are counted. KeysA and hydro scratch are reused, without extra buffers. A cubic-spline half-lattice calibration at typical spacing 0.7h gives alpha=5.88, rounded here to 5.8. This correction is an approximation, not evidence of fully converged impact outcomes.

An initial prototype reduced the 2048-particle initial Earth-mantle RMS density error from 18.03% to 4.69%, pressure error from 31.88 to 7.67 GPa and temperature error from 1127 to 216 K. Both particle counts and both body/material groups passed the focused first-step regression; the old shader failed it. The prototype reached 21.26 simulated minutes with measured close encounter at 17.21 minutes, pre-encounter peak roughly 8000 K versus 12300 K originally, worst corrected energy drift 0.013893% and angular drift 0.0176652%. The prototype software GPU step at 250k took 19.9027s. Final regression and the isolated settling test are pending on the refined limiter and fallback instrumentation. Fold performance remains unproven.

The nested stage-selection chain caused both old NDK and current compiler processes to be killed during shader compilation. A flat switch preserved stage bodies and compiled in about 0.15 s with system glslc and 0.19 s with NDK glslc. SPIR-V validation passed; the exact final GPU regression is required before release.
