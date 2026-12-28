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
