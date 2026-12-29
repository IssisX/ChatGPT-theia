# Exact saved simulation runs (formats 1–3)

Saved runs are compressed gzip streams in the app's private files directory. The v1 header is 32 little-endian 32-bit words, magic TUR1 (0x31525554), then schema version, particle count and unsigned seed. It explicitly stores setup floats, simulation time and base kernel length, contact speed, conservation baseline/current values and validity/scales, camera and view, raw payload size and three zero-reserved words. Float values are IEEE binary32 bit patterns. The payload is the exact 64-byte particle state, not screenshot data.

The format does not save transient trees, sort keys, neighbor lists or stage scratch, which are recreated by the next step. Only the last completed particle state is saved. Opening verifies the header, bounds, particle count/material/total mass, finite values and gzip integrity; a new GPU allocation is prepared before changing the current live run. Temporary files are written in the same directory, flushed, then atomically renamed. Unknown versions and damaged files are refused. New schema versions must read old ones or explicitly migrate them; never reset someone's saved runs to work around a format change.

Each saved run keeps actual setup, camera, time, temperature, velocity and diagnostic reference. A 250k exact initial state compresses from 16 MB to about 4.86 MB; later states may be larger. Save/open, delete with explicit confirmation, and resume are exposed in the app. The recorder now retains a bounded in-memory replay timeline. A saved file is still one exact frame, not the whole timeline. This is not a guarantee of background execution. The same package and original signing key preserve private storage across APK updates.


## The in-memory replay
A 96 MiB compressed ring, at most 512 frames, is filled by one background compressor. It receives one copied exact particle state at a time, at a minimum interval of 0.02 simulated time units (about 16 simulated seconds). When busy it skips a capture, rather than blocking simulation on compression. Each frame has its own CRC and setup/diagnostic/camera state. On reset, late task results from an earlier run are discarded.

Playback does not touch the live particle storage. Graphics binds the two bracketing decompressed frames and interpolates their positions, velocities and visual temperatures on the GPU. It may play in either direction between 0.1x and 4x, where 1x is 0.2 simulation units per second (about 2.7 simulated minutes per real second). Return to live restores the original live graphics binding without rewriting the live simulation. Branching picks the nearest independently recorded frame, restores its exact state and replaces later buffered frames; the control states this consequence. Saving during replay saves that exact nearest frame, not the interpolated picture.

The ring is transient; saved run files survive APK updates. Continuous replay history on disk, automatic impact bookmarks and background execution remain separate milestones.

Format 3 stores the camera’s approach-centered world X target in the previously reserved final header word. Version 1 and 2 load with target zero, preserving their original camera convention and exact particle data. Format 3 uses the same 80-byte particle and diagnostic records as version 2.
