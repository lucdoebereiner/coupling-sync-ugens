# coupling-sync-ugens

Harmonic Coupling and Synchronization UGens for SuperCollider.

Copyright (c) 2026 Luc Doebereiner  
luc.doebereiner@gmail.com

## UGens

**HarmWarp** — Harmonic frequency warping. Bends frequency space so that harmonics become attractive zones, pulling nearby frequencies toward simple ratios (octaves, fifths). Operates in log2 pitch space with configurable attraction curves.

**Coupling** — Adaptive attraction/repulsion dynamics for multi-agent coordination. Computes forces between a value and multiple targets, enabling niche-finding, harmonic snapping, and smooth inertial motion.

**SyncGates** — Coupled gate generator with Kuramoto-style phase synchronization. Multiple gate oscillators that can run independently (polyrhythmic) or lock together, with per-voice rate, width, and coupling control.

## Requirements

- SuperCollider source code (for plugin headers)
- CMake ≥ 3.12
- C++17 compiler

## Building

```bash
git clone https://github.com/lucdoebereiner/coupling-sync-ugens.git
cd coupling-sync-ugens
mkdir build && cd build
cmake -DSC_PATH=/path/to/supercollider ..
make
make install
```

Set `SC_PATH` to your SuperCollider source directory, or set the `SC_PATH` environment variable.


### Install locations

- macOS: `~/Library/Application Support/SuperCollider/Extensions/CouplingSyncUGens`
- Linux: `~/.local/share/SuperCollider/Extensions/CouplingSyncUGens`
- Windows: `%LOCALAPPDATA%/SuperCollider/Extensions/CouplingSyncUGens`

After installation, recompile the class library in SuperCollider.

## License

GPL-3.0-or-later
