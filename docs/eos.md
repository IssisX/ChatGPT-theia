# Material model: measured-data ANEOS reference

Source: Jingyao Dou, University of Bristol, *Equation of state tables used in the paper: Exploring the Catastrophic Regime: Thermodynamics and Disintegration in Head-On Planetary Collisions*, 2024, [Zenodo 12732259](https://doi.org/10.5281/zenodo.12732259). [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Forsterite S19 and iron S20 are the supplied ANEOS material models, not raw experimental measurements. We convert the tabulated quantities to Earth radius/mass/G=1 code units and omit the entropy column, which the current density-energy model does not use. Attribution applies to generated data too.

## Reproducible preparation

```sh
python3 tools/pack_eos.py --sources /tmp/aneos-cache --output /tmp/aneos.bin
g++ -std=c++20 -O2 -Iapp/src/main/cpp native-tests/eos_test.cpp -o /tmp/eos-test
/tmp/eos-test /tmp/aneos.bin
g++ -std=c++20 -O2 -Iapp/src/main/cpp native-tests/planet_profile_test.cpp app/src/main/cpp/planet_profile.cpp -o /tmp/planet-test
/tmp/planet-test /tmp/aneos.bin
```

The source URLs, sizes and SHA-256 hashes are pinned in the generator. The resulting v1 file occupies 64,783,316 bytes, below the 128 MiB storage-buffer guarantee. Its SHA-256 is `dfe59b9c2545123aed903edac7bdd12ec8f7c27de1041276877c871347a72a5a`. An attempted smaller resampled grid produced material errors near phase boundaries (including pressure changes of hundreds of MPa at nominally zero pressure). We keep the exact source axes and U, P, sound-speed nodes instead of concealing that error.

All words little-endian, 16-word header: magic AEO1 (0x314f4541), version, header size, total words; six words per material: density count, temperature count, density offset, temperature offset, state offset, state word count. Material 0 rock, 1 iron. Axes and state are IEEE float32. State is temperature-major, density-minor, U/P/sound triplets. No integer metadata is interpreted as a float. Lookup uses linear interpolation on the tabulated axes, then monotone inversion of U for a requested density. A flat U interval has nonunique temperature; implementation chooses the upper end. Out-of-range results are explicitly flagged, never advertised as valid. The phase boundaries are in the EOS behavior, but these source files do **not** provide a phase label or phase fraction.

Earth-radius unit 6,371,000 m; Earth-mass unit 5.972e24 kg; G = 6.67430e-11 SI, 1 code unit. Density M/R³, specific energy GM/R, pressure density × specific energy, sound speed sqrt(GM/R).

## Hydrostatic starting profiles

The continuum reference solves dV/dm = 1/rho and dP/dm = -m/(4πr⁴), at specified mass and core mass fraction, with a 1-bar surface pressure. It calculates density by inverting the supplied EOS on a chosen condensed-matter bracket. The initial temperature profile is a documented model assumption: iron 5000→3500 K and mantle 3500→300 K. It is not a derived isentrope. Hydrostatic central pressure is found by shooting, explicitly splitting at the core boundary. Initial nonspinning Earth at 31% iron gives 1.0228 Earth radii and 381.84 GPa; 0.12 Earth mass gives 0.54899 Earth radii and 52.48 GPa. At 256 versus 512 shells these radii change less than 0.003%.

These are continuum initial conditions, not evidence of a relaxed discrete SPH planet. Actual GPU pressure, adiabatic heating/cooling, particle placement and discrete equilibrium must still be integrated and checked together before replacing the provisional solver. No claim of phone performance or accurate phase labeling is made by this milestone.

The differentiated particle initializer uses an FCC lattice warped to the mass profile, not two uniform-density spheres. Particle masses preserve both body masses and requested iron fractions. Contact speed and angular momentum are preserved in the analytic two-body approach; the initial separation is shortened for otherwise unreachable low-speed impacts. A 250,000-particle deterministic placement and eight smaller angle/speed cases pass host checks. This does not yet prove discrete SPH equilibrium or on-device rendering.

## Candidate Android integration

The material solver includes this same GLSL lookup in the actual spatial compute pipeline. Pressure work and limited artificial viscosity transfer mechanical energy to internal energy; sound speed enters the adaptive step bound. No guessed radiative-loss term is used. Invalid material states refuse the entire step rather than extrapolate or erase particles. All particle-count settings use the same model. Physical validation of relaxed planets, sustained impact runs, radiative cooling and device performance remains outstanding.

For local Android builds, generate the same data asset: `python3 tools/pack_eos.py --sources /tmp/aneos-cache --output app/src/main/assets/aneos.bin`. The release workflow checks its published digest and packages it; never distribute a build without this asset.

## Phase view (equilibrium estimate)

The packed Dou data does not carry phase flags. Forsterite and iron coexistence temperatures and densities instead come from Sarah Stewart et al., Forsterite-ANEOS-SLVTv1.0G1 ([doi:10.5281/zenodo.3478631](https://doi.org/10.5281/zenodo.3478631)), and Sarah Stewart, Iron-ANEOS-SLVTv0.2G1 ([doi:10.5281/zenodo.3866507](https://doi.org/10.5281/zenodo.3866507)). `tools/pack_phase.py` pins the original numerical ANEOS.OUTPUT files by commit and SHA-256 and extracts only their coexistence coordinates, in code density units. We compared sampled curve points with the packed S19/S20 table; for example the S19 6043.58 K critical state is about 0.1593 GPa and 16.75 MJ/kg in the packed table versus 16.91 MJ/kg in the curve output. Interpolated pressures near the dilute boundaries can differ substantially, so the classifier uses density at temperature there rather than testing exact vapor pressure. No interpolated state is asserted as experimentally measured.

Phase colors distinguish solid, melting, liquid, condensed-vapor mixture, gas-like/vapor, supercritical, and unknown. At coexistence, the volume lever rule estimates mass fraction rather than interpolating integer phase labels. Unconverged vapor pressure rows (over 5% difference between the two branches) and negative-pressure melt rows are excluded; unsupported dilute low-temperature or above-curve high-temperature states show unknown. At temperature above critical, high-pressure material is called supercritical only after checking the solid/melting boundary; lower-pressure gas-like fluid is not a separate phase transition. Phase is calculated only for the diagnostic view, including replay, without changing solver data or saved particle layout. This is not a kinetic phase-transition model, and separate clump phase fractions and radiative cooling are not yet verified.

## Opaque-surface radiation approximation

The solver estimates cooling from the exposed outer surface after each accepted KDK step. Each of the six axis directions finds the first occupied voxel in every projected line of the already-built 64-cubed spatial index. A covered interior voxel emits no direct radiation. The six projected areas are multiplied by 2/3 (isotropic average for a sphere); each occupied voxel distributes its exposed area by particle mass, capped by the volume-equivalent sphere area. This is a coarse directional quadrature: changing the domain, resolution, or orientation can change estimated area. It models an opaque radiating surface, not frequency-dependent silicate/iron vapor opacity, diffusion, irradiation, or resolved photospheres. The source for the SI Stefan-Boltzmann constant is [NIST](https://physics.nist.gov/cgi-bin/cuu/Value?sigma). The loss in code specific-energy units is sigma * R^2 * sqrt(R^3/GM) / (M * GM/R) * T^4 * area * dt / particle mass. The coefficient is 4.961784251929006e-24. The modeled sink is limited to 5% of the energy above the EOS floor per split step; the number of limited particles is exported in performance reports. The temperature and pressure are recalculated from the same ANEOS lookup.

The particle retains fractional sub-float loss between steps; only representable energy actually removed is added to the compensated escaped-energy ledger. `energy drift` includes that ledger; it is not the uncorrected energy lost through radiation. Old version-1 files (64-byte particles) migrate by defaulting the new fields and ledger to zero; version-2 files and exact replay frames preserve 80-byte particle state and the compensated escaped energy. Shock timestamp and impulse are populated by the viscous-heating tracker. Clump membership is stored per analyzed recording rather than pretending a stale label is fresh solver state. Physical Fold throughput and converged long-duration radiative transfer are not proven.
