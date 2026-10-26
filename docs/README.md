# Indeks Dokumentasi Arsitektur Engine `sa-cpp`

Dokumentasi resmi arsitektur sistem internal, modul gameplay, dan subsistem mesin game GTA San Andreas C++20 (`sa-cpp`). Proyek ini merupakan reimplementasi performa tinggi dari basis kode eksperimental Rust (`sa-rs`) menjadi C++20 murni tanpa pustaka pihak ketiga (*zero external dependencies*).

---

## 1. Peta Dokumentasi

Sesuai dengan struktur perancangan arsitektur, dokumentasi dibagi menjadi dua kategori utama:
1. **Sistem Internal Game (*Internal Game Systems*)**: Menjelaskan logika gameplay internal, karakter, fisika kendaraan, kolisi, tempur, audio, dan antarmuka.
2. **Subsistem Engine Terpisah (*Engine Subsystems*)**: Menjelaskan pipa grafis rendering OpenGL, pengurai biner RenderWare, pemuatan arsip & streaming aset, serta sistem efek partikel.

Setiap dokumen telah dilengkapi dengan **diagram alur (*flowchart*)**, **formula matematis**, serta **contoh kode implementasi C++20 nyata dan skenario penggunaan (*use cases*)**.

```text
sa-cpp/docs/
├── README.md                                         <- Indeks Utama & Navigasi
│
├── internal-systems/                                 <- Sistem Internal Game
│   ├── 01-vehicle-dynamics-and-physics.md            <- Dinamika Kendaraan, Suspensi & Friksi 4-Roda
│   ├── 02-character-locomotion-and-cj.md             <- Karakter CJ, Animasi IFP & Skinning HAnim
│   ├── 03-collision-spatial-grid-and-surfaces.md     <- Grid Spasial 2D, Triangle Raycast & Kolisi
│   ├── 04-weapons-combat-and-damage.md               <- Senjata, Hitscan, Selongsong & Ledakan
│   ├── 05-audio-engine-and-vehicle-sound.md          <- Software PCM Mixer, Suara RPM & SFX
│   ├── 06-environment-timecycle-weather-water.md     <- Siklus 24 Jam, Cuaca Regional & Air
│   ├── 07-hud-radar-and-ui.md                        <- Radar Minimap 144 Tile & Bar Status
│   └── 08-game-loop-viewer-and-camera.md             <- Win32 Loop, Input & 4 Mode Kamera
│
└── subsystems/                                       <- Subsistem Terpisah (Rendering, RW, Load, FX)
    ├── 01-rendering-pipeline-opengl.md               <- Pipeline Grafis Native OpenGL 1.1 & Mipmap
    ├── 02-renderware-binary-and-formats.md           <- Biner RenderWare DFF, TXD & Paket IFP
    ├── 03-asset-loading-and-streaming.md             <- Pembaca gta3.img, gta.dat & Frustum Streamer
    └── 04-effects-and-particle-systems.md            <- Coronas 2D, Jejak Ban 3D & Asap Partikel
```

---

## 2. Rincian Dokumen Sistem Internal Game

| Modul Dokumen | Berkas Sumber Terkait | Deskripsi Singkat |
| :--- | :--- | :--- |
| [**1. Dinamika Kendaraan & Fisika**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/internal-systems/01-vehicle-dynamics-and-physics.md) | [`car.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/car.hpp), [`car.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/car.cpp), [`suspension.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/suspension.hpp), [`vehdata.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/vehdata.hpp) | Simulasi 4-wheel slip, transmisi otomatis, multi-link raycast suspensi, *support spheres*, dan resolusi benturan bodi pada lereng jalan. |
| [**2. Karakter CJ & Lokomosi**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/internal-systems/02-character-locomotion-and-cj.md) | [`cj.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/cj.hpp), [`cj.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/cj.cpp), [`ped.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/ped.hpp), [`ped.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/ped.cpp) | Atlas pakaian modular (`player.txd`), FSM lokomosi (jalan, lari, sprint, renang, lompat), *cross-fading* animasi, serta *aiming overlay*. |
| [**3. Kolisi, Grid Spasial & Permukaan**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/internal-systems/03-collision-spatial-grid-and-surfaces.md) | [`phys.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/phys.hpp), [`phys.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/phys.cpp), [`col.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/col.hpp), [`surface.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/surface.hpp) | Partisi grid spasial 2D 100m, narrow-phase Möller-Trumbore raycasting, resolusi bola tembus, kapsul Walker, dan tabel adhesi ban `surface.dat`. |
| [**4. Persenjataan, Tempur & Kerusakan**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/internal-systems/04-weapons-combat-and-damage.md) | [`combat.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/combat.hpp), [`combat.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/combat.cpp) | Parser `weapon.dat`, inventaris 13 slot, tembakan hitscan multi-pellet, fisika selongsong terlempar, kerusakan mobil, dan gelombang kejut ledakan. |
| [**5. Audio Engine & Suara Kendaraan**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/internal-systems/05-audio-engine-and-vehicle-sound.md) | [`audio.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/audio.hpp), [`audio.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/audio.cpp), [`vehaudio.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/vehaudio.hpp) | Mixer perangkat lunak native Win32 `waveOut` (44.1 kHz 16-bit stereo), parser `BankLkup.dat`, modulasi nada RPM mesin dinamis, dan fallback synthesizer. |
| [**6. Lingkungan, TimeCycle, Cuaca & Air**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/internal-systems/06-environment-timecycle-weather-water.md) | [`timecyc.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/timecyc.hpp), [`weather.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/weather.hpp), [`water.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/water.hpp) | Siklus pencahayaan 24 jam `timecyc.dat`, cuaca regional otomatis (Los Santos, San Fierro, Las Venturas), dan simulasi gelombang air `water.dat`. |
| [**7. HUD, Radar Minimap & UI**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/internal-systems/07-hud-radar-and-ui.md) | [`hud.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/hud.hpp), [`hud.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/hud.cpp), [`hudfont.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/hudfont.hpp) | Proyeksi ortografis 2D, streaming piringan radar 144 tile (`radar00.txd` .. `radar143.txd`), rotasi blip pemain, bar status darah/rompi, dan glif font. |
| [**8. Game Loop, Viewer & Kamera**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/internal-systems/08-game-loop-viewer-and-camera.md) | [`viewer.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/viewer.hpp), [`viewer.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/viewer.cpp), [`main.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/main.cpp) | Pembuatan jendela native Win32, timing loop delta teredam, 4 mode kamera adaptif, oklusi raycasting anti-tembus tembok, dan tombol teleportasi. |

---

## 3. Rincian Dokumen Subsistem Terpisah (Rendering, RW, Load, FX)

| Subsistem Dokumen | Berkas Sumber Terkait | Deskripsi Singkat |
| :--- | :--- | :--- |
| [**1. Pipeline Grafis Native OpenGL**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/subsystems/01-rendering-pipeline-opengl.md) | [`gl.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/gl.hpp), [`gl.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/gl.cpp) | Arsitektur zero-dependency OpenGL 1.1, kompilasi Display List GPU, pencegahan artefak *dark alpha bleeding* (`bleed_texture`), dan generasi mipmap. |
| [**2. Biner RenderWare & Format Data**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/subsystems/02-renderware-binary-and-formats.md) | [`rw.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/rw.hpp), [`txd.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/txd.hpp), [`ifp.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/ifp.hpp) | Struktur chunk 12-byte RenderWare, hierarki Clump/FrameList, dekompresi tekstur (DXT1/3/5, palet 4/8-bit, 16/32-bit), dan slerp animasi IFP ANP3/ANPK. |
| [**3. Pemuatan Aset & Streaming Dinamis**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/subsystems/03-asset-loading-and-streaming.md) | [`img.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/img.hpp), [`dat.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/dat.hpp), [`stream.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/stream.hpp), [`world.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/world.hpp) | Pemuatan sektor biner 2048-byte `gta3.img`, parser file peta `gta.dat` (IDE/IPL ASCII & binary `bnry`), frustum culling cepat, dan kuota budget streaming. |
| [**4. Efek Visual, Coronas & Tire FX**](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/docs/subsystems/04-effects-and-particle-systems.md) | [`fx.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/fx.hpp), [`tire_fx.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/tire_fx.hpp) | Titik pendaran cahaya 2D coronas dari `particle.txd`, pembentukan pita poligon jejak ban 3D anti-z-fighting, dan sistem partikel asap ban saat drifting. |

---

## 4. Gambaran Alur Data Antar-Komponen

```mermaid
flowchart TB
    Disk["File Game GTA SA (models/gta3.img, data/gta.dat)"] --> AssetLoad["Subsystem: Asset Loading & Streaming\n(img.cpp, dat.cpp, stream.cpp)"]
    AssetLoad --> RWParse["Subsystem: RenderWare Binary\n(rw.cpp, txd.cpp, ifp.cpp)"]
    
    RWParse --> WorldDB["World Database & Definitions\n(world.cpp)"]
    RWParse --> CollisionSys["Internal System: Collision & Surfaces\n(phys.cpp, surface.cpp, col.cpp)"]
    
    WorldDB --> PhysEngine["Internal System: Vehicle Dynamics\n(car.cpp, suspension.cpp)"]
    WorldDB --> Locomotion["Internal System: Character & CJ\n(cj.cpp, ped.cpp)"]
    
    CollisionSys --> PhysEngine
    CollisionSys --> Locomotion
    
    Locomotion --> CombatSys["Internal System: Weapons & Combat\n(combat.cpp)"]
    PhysEngine --> AudioSys["Internal System: Audio Engine & Mixer\n(audio.cpp, vehaudio.cpp)"]
    CombatSys --> AudioSys
    
    PhysEngine --> VisualFX["Subsystem: Visual Effects & Tire FX\n(fx.cpp, tire_fx.cpp)"]
    
    WorldDB --> RenderEngine["Subsystem: Rendering Pipeline\n(gl.cpp - OpenGL 1.1)"]
    PhysEngine --> RenderEngine
    Locomotion --> RenderEngine
    VisualFX --> RenderEngine
    
    RenderEngine --> UISys["Internal System: HUD & Radar Minimap\n(hud.cpp, hudfont.cpp)"]
    UISys --> ViewerApp["Internal System: Game Loop & Viewer\n(viewer.cpp, main.cpp)"]
```
