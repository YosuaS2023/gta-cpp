# sa-cpp: GTA San Andreas C++ Rewrite & Engine Core

High-performance, clean-room C++20 reimplementation of the Grand Theft Auto: San Andreas game engine core. Designed with zero third-party dependencies (strictly C++20 standard library, Windows Win32 API, and native OpenGL 1.1).

## Ported Components

| Module | Files | Rust Source | Description |
| :--- | :--- | :--- | :--- |
| **Math** | `include/sa/math.hpp` | `world.rs` | 2D/3D/4D vectors, 4x4 matrix transforms, and GTA SA quaternion rotation |
| **RenderWare Stream & DFF** | `include/sa/rw.hpp`, `src/rw.cpp` | `rw.rs` | RenderWare binary chunk reader, Clump/FrameList/GeomList hierarchy, BinMesh strip-to-triangle parsing, and 2D effects |
| **Texture Dictionary (TXD)** | `include/sa/txd.hpp`, `src/txd.cpp` | `txd.rs` | D3D8/D3D9 raster decoder with DXT1/3/5 decompression, paletted 4/8-bit, 16-bit, and 32-bit RGBA decoding |
| **IMG Archives** | `include/sa/img.hpp`, `src/img.cpp` | `img.rs` | High-speed reader for `gta3.img` (IMG VER2 & VER1), entry lookups, and fast streaming |
| **Data & Map Placements** | `include/sa/dat.hpp`, `src/dat.cpp` | `dat.rs` | `gta.dat` parser, Item Definitions (`.ide` objs/tobj/txdp), Item Placements (`.ipl` text and binary `bnry`) |
| **Collision Archives (COL)** | `include/sa/col.hpp`, `src/col.cpp` | `col.rs` | Binary parser for COLL, COL2, COL3, and COL4 archives with spheres, boxes, and triangle collision meshes |
| **Surfaces & Adhesion** | `include/sa/surface.hpp`, `src/surface.cpp` | `surface.rs` | `surface.dat` / `surfinfo.dat` tyre adhesion tables, off-road grip multipliers, and audio footstep banks |
| **Collision & Ground Physics** | `include/sa/phys.hpp`, `src/phys.cpp` | `phys.rs` | 2D spatial grid acceleration, Ericson triangle narrow-phase, ground raycasting, sphere push-out, and on-foot Walker capsule |
| **Animation Package (IFP)** | `include/sa/ifp.hpp`, `src/ifp.cpp` | `ifp.rs` | ANP3 & ANPK animation archive parser, bone track keyframes, slerp quaternion rotation, and translation lerp |
| **Ped & Skinning (HAnim)** | `include/sa/ped.hpp`, `src/ped.cpp` | `ped.rs` | RenderWare HAnim (0x11E) skeleton hierarchies, Skin PLG (0x116), matrix inversion, and Linear Blend Skinning (LBS) |
| **CJ Player Character** | `include/sa/cj.hpp`, `src/cj.cpp` | `cj.rs` | Clothing atlas overlay (`vest`, `head`, `hands`, `jeans`, `sneaker`), locomotion state machine, and animated 3D rendering |
| **Vehicle Data & Handling** | `include/sa/vehdata.hpp`, `src/vehdata.cpp` | `vehdata.rs` | `vehicles.ide`, `handling.cfg` (with stock RCRAIDER float 14 repair), `carcols.dat` (with typo repair), and palette color swaps |
| **4-Wheel Suspension** | `include/sa/suspension.hpp`, `src/suspension.cpp` | `suspension.rs`, `suspension_lines.rs` | Authentic multi-link suspension lines, static road height, planar compression, spring-damper heave, and pitch/roll equilibrium |
| **Vehicle Engine & Physics** | `include/sa/car.hpp`, `src/car.cpp` | `car.rs` | Authentic 4-wheel slip physics, substepping, transmission gearing, dynamic tire states (Normal, Spinning, Skidding, Fixed), wheel animation & offset rendering |
| **Path Resolver** | `include/sa/game_paths.hpp`, `src/game_paths.cpp` | `world.rs` | Cross-platform case-insensitive asset resolver and GTA SA directory locator |
| **World Database** | `include/sa/world.hpp`, `src/world.cpp` | `world.rs` | Aggregates all IDE definitions and IPL placements with LOD hierarchy links |
| **OpenGL Renderer** | `include/sa/gl.hpp`, `src/gl.cpp` | `gl.rs` | Hardware texture uploading with auto-generated mipmaps, display list compiling, sky gradient, fog, and depth rendering |
| **Dynamic Streamer** | `include/sa/stream.hpp`, `src/stream.cpp` | `stream.rs` | Camera view frustum culling, distance checks, LOD group swapping, and budget-limited model streaming |
| **HUD & Radar Mini-map** | `include/sa/hud.hpp`, `src/hud.cpp` | `hud.rs` | 144 Radar map tiles, proportional fonts (`fonts.txd`), weapon icons, health/armor bars, money, and clock |
| **Vehicle Audio Config** | `include/sa/vehaudio.hpp`, `src/vehaudio.cpp` | `vehaudio.rs` | 232 vehicle audio definitions, dummy/player sound banks, engine pitch, and horn sound IDs |
| **Audio Engine & Mixer** | `include/sa/audio.hpp`, `src/audio.cpp` | `audio.rs` | `PakFiles.dat` and `BankLkup.dat` streaming, Win32 `waveOut` 44.1 kHz PCM mixer, dynamic RPM pitch, horn, skid screeches, crash SFX, and footsteps |
| **Weapons & Combat** | `include/sa/combat.hpp`, `src/combat.cpp` | `combat.rs` | `weapon.dat` and `default.ide` weap parser, inventory slots, magazine/ammo reload, hitscan shooting, muzzle flashes, tracers, vehicle damage, and explosions |
| **Paths & Navigation** | `include/sa/paths.hpp`, `src/paths.cpp` | `paths.rs` | 64-area navigation graph (nodes.dat), traffic lanes, zebra crossings, A* waypoints, and police spawn locators |
| **Pedestrian Avoidance** | `include/sa/ped_avoid.hpp`, `src/ped_avoid.cpp` | `ped_avoid.rs` | 3-stage predictive trajectory stepping, vehicle avoidance, and collision deflection |
| **Police & Wanted System** | `include/sa/police.hpp`, `src/police.cpp` | `police.rs` | Authentic GTA SA 6-star wanted levels, pursuit cruiser dispatch, ramming AI, and arrest sequences |
| **Ambient Population & Traffic** | `include/sa/population.hpp`, `src/population.cpp` | `population.rs` | Ambient pedestrians, model cache, walking display lists, cargrp traffic spawner, and carjacking |
| **Procedural Vegetation** | `include/sa/vegetation.hpp`, `src/vegetation.cpp` | `vegetation.rs` | Grove Street landscaping, DFF plant scaling, soil surface checks, ENEX door clearance, and foliage rendering |
| **GXT & Navigation Zones** | `include/sa/gxt.hpp`, `src/gxt.cpp` | `gxt.rs` | `american.gxt` binary text parser, JAMCRC hash, `info.zon`/`map.zon` spatial query, and HUD territory notifications |
| **Breakables & Street Furniture** | `include/sa/breakables.hpp`, `src/breakables.cpp` | `breakables.rs` | `data/object.dat` parser, narrow-phase SAT collision against real `ColModel`, car impact destruction, falling/smashing debris physics, and distance respawn |
| **World Pickups & Drops** | `include/sa/pickups.hpp`, `src/pickups.cpp` | `pickups.rs` | `main.scm` SCM opcode parser (`0213`/`032B`), spinning/bobbing 3D pickups, ped weapon/money drops, and touch collection |
| **Ledge Climbing & Mantling** | `include/sa/climb.hpp`, `src/climb.cpp` | `climb.rs` | Raycast obstacle detection, 7-probe `STAND_PROBES` clearance sweeps, native CJ `ledge_stand`/`climb_pull` animation playback |
| **3D Interactive Viewer** | `include/sa/viewer.hpp`, `src/viewer.cpp` | `win.rs` | Win32 window, OpenGL context, Free-Fly, Walking mode with animated CJ, vehicle driving with chase cam, and landmark teleports |

## Controls

| Key | Action |
| :--- | :--- |
| **W / A / S / D** | Move camera (Fly) / Walk (Walking mode) / Throttle & Steer (Vehicle Driving) |
| **Right Mouse** | Aim weapon (over-the-shoulder camera, reticle crosshair, FOV pull-in) |
| **Left Mouse** | Shoot / Attack with equipped weapon |
| **Q / E / Wheel** | Cycle through weapon inventory slots (Pistol, Shotgun, AK-47, M4, etc.) |
| **R** | Reload active weapon magazine |
| **F / Enter** | Enter / Exit nearest vehicle (within 5 meters) |
| **Space** | Up (Fly) / Jump (Walk) / Handbrake (Vehicle Driving) |
| **H / G / Caps** | Sound Vehicle Horn (while driving) |
| **V** | Toggle between **Free-Fly Mode** and **Walking Mode** (snaps to terrain) |
| **C** | Down in Fly mode / Crouch in Walk mode |
| **Shift** | Fast sprint in Walk mode / fast fly |
| **Mouse** | Look around (first-person in Fly, orbit third-person in Walk & Vehicle) |
| **Tab** | Toggle mouse cursor lock |
| **1 - 6** | Teleport to iconic landmarks (Grove St, LS Airport, San Fierro, LV Strip, Mt Chiliad, Vinewood) |
| **[ / ]** | Adjust Time of Day (Hour - / +) |
| **T** | Toggle dynamic 24-hour day/night time flow |
| **K / L** | Cycle GTA SA weather presets (LA, SF Fog, Rain, Sandstorm, etc.) |
| **U** | Reset to automatic regional weather (LA, SF, LV, Desert, Countryside) |
| **- / =** | Adjust LOD draw distance scaling |

## Build & Run

Requirements:

- CMake 3.20 or newer
- C++20 compiler (Visual Studio 2022/2025 MSVC or GCC)

```bash
# Configure and build
cmake -S . -B build
cmake --build build --config Release

# Run test suite
.\build\Release\sa-tests.exe

# Run interactive 3D map viewer
.\build\Release\sa-cpp.exe "C:\GTA SA\Polos - Copy"
```