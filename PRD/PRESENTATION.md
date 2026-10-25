# Presentasi Rekayasa Engine: Migrasi & Arsitektur GTA San Andreas ke C++20 (`sa-cpp`)

> **Dokumentasi & Panduan Presentasi Teknis**  
> *Proyek Rekonstruksi Engine Grand Theft Auto: San Andreas Berbasis C++20 Tanpa Dependensi Eksternal (Zero Third-Party Dependency)*

---

## Slide 1: Judul & Ringkasan Eksekutif

# `sa-cpp`: High-Performance GTA San Andreas Engine Core
### *Reimplementasi Arsitektur Engine Game ke C++20 Modern*

* **Tujuan Proyek**: Membangun kembali core engine GTA: San Andreas dari implementasi eksperimental Rust (`sa-rs`) ke dalam **C++20** modern dengan performa tinggi, struktur modular, dan nol pustaka pihak ketiga (*zero external dependencies*).
* **Target Platform**: Windows 64-bit (Win32 API + Native OpenGL 1.1 / Siap Vulkan).
* **Prinsip Utama**:
  1. **Strict Data-Driven**: Membaca langsung aset asli dari instalasi game GTA SA pengguna di runtime (`models/gta3.img`, `data/gta.dat`, arsip `.col`, dll).
  2. **Zero Dependencies**: Hanya menggunakan C++20 Standard Library dan Windows SDK bawaan (`opengl32.lib`, `user32.lib`, `gdi32.lib`).
  3. **High Efficiency**: Waktu loading seluruh dunia San Andreas (50.000+ objek dan puluhan ribu collision mesh) di bawah **0.35 detik**.

---

## Slide 2: Latar Belakang & Mengapa Porting ke C++?

### Mengapa berpindah dari Rust (`sa-rs`) ke C++ (`sa-cpp`)?

| Aspek | Rust (`sa-rs`) | C++20 (`sa-cpp`) | Keuntungan Migrasi |
| :--- | :--- | :--- | :--- |
| **Kesesuaian Asal** | Bahasa modern, aman dari data-race | Bahasa asli game GTA SA & RenderWare | Kode lebih intuitif dan selaras dengan dokumentasi asli game. |
| **Ekosistem Modding** | Belum banyak tools modding | Basis dari *Plugin-SDK*, *SilentPatch*, *re3* | Kemudahan interoperabilitas dengan mod dan tool reverse-engineering. |
| **Upgrade Grafis Modern** | Memerlukan bindings / crates FFI | Integrasi native ke **Vulkan / DirectX 12** | Jalur langsung untuk mengganti backend renderer tanpa wrapper layer. |
| **Manajemen Memori** | Ketat via borrow-checker | Fleksibel dengan `std::span`, move semantics | Nol overhead abstraksi saat slicing buffer biner bervolume gigabyte. |

---

## Slide 3: Diagram Arsitektur Sistem

```mermaid
flowchart TB
    subgraph Storage [" Penyimpanan File Game (Asset Storage) "]
        GTA["data/gta.dat"]
        IMG["models/gta3.img\nmodels/gta_int.img"]
        IDE["*.ide (Definitions)"]
        IPL["*.ipl (Placements & Streamed)"]
        COL["*.col / models/coll/*.col"]
        SURF["surface.dat / surfinfo.dat"]
    end

    subgraph CoreEngine [" Core Parsers & Engine (sa_core) "]
        IMG_R["ImgArchive Reader\n(Sector Seek 2048-byte)"]
        DAT_R["Data Parser\n(IDE, IPL, GtaDat)"]
        RW_R["RenderWare DFF Reader\n(Clump, Frames, BinMesh)"]
        TXD_R["TXD Raster Decoder\n(DXT1/3/5, Paletted, 16/32b)"]
        COL_R["ColModel Parser\n(COLL/COL2/COL3/COL4)"]
        SURF_R["Surfaces Database\n(Tyre Grip & Footsteps)"]
        WORLD["World Database\n(14k Defs, 50k Placements, LOD Links)"]
        PHYS["Collision & Ground Physics\n(Spatial Grid 100m, Ground Raycast, Push Sphere)"]
    end

    subgraph Runtime [" Real-time Runtime & Rendering "]
        STREAM["Dynamic Streamer\n(Frustum Culling, Budget 15ms)"]
        WALKER["Walker Controller\n(Gravity, Jump, Crouch, Snapping)"]
        GL["OpenGL 1.1 Renderer\n(Mipmap Bleed, Display Lists, Fog)"]
        VIEWER["Win32 Interactive Viewer\n(Fly & Walk Mode, Camera Occlusion)"]
    end

    GTA --> DAT_R
    IMG --> IMG_R
    IMG_R --> RW_R
    IMG_R --> TXD_R
    IMG_R --> COL_R
    COL --> COL_R
    SURF --> SURF_R
    DAT_R --> WORLD
    IMG_R --> WORLD
    WORLD --> PHYS
    COL_R --> PHYS
    SURF_R --> PHYS
    WORLD --> STREAM
    STREAM --> GL
    PHYS --> WALKER
    WALKER --> VIEWER
    PHYS --> VIEWER
    GL --> VIEWER
```

---

## Slide 4: Metrik & Hasil Benchmark Nyata

Data riil diuji langsung terhadap direktori instalasi GTA: San Andreas di PC pengembang:

```text
===========================================
   sa-cpp: GTA San Andreas C++ Engine Core 
===========================================

[1/2] Locating GTA: San Andreas installation...
[+] Found GTA SA root: C:\GTA SA\Polos - Copy

[2/2] Loading map, definitions, and placements...
[+] World loaded in 0.34182s:
    - Object definitions: 14,259 items
    - Map placements:     50,769 placements
    - IMG archives:       5 archives
    - Indexed gta3.img:   16,316 files

[PHYS] Initializing collision and spatial partition...
[+] Collision loaded in 0.089s (3,412 models, 48,920/50,769 instances covered)

[START] Launching 3D Interactive Map Viewer...
[+] OpenGL context initialized successfully!
    Framerate: 60+ FPS (VSync Stable)
```

### Sorotan Performa
* **Waktu Inisialisasi Peta Dunia**: Hanya **341 milidetik** untuk memetakan seluruh San Andreas (Los Santos, San Fierro, Las Venturas, Pedesaan, dan Interior).
* **Inisialisasi Fisika Tabrakan**: Di bawah **90 milidetik** untuk memetakan spatial grid sel 100m seluruh kepulauan San Andreas.
* **Penggunaan Memori Rendah**: Menggunakan teknik *streaming on-demand*, hanya memuat model dan tekstur yang berada di sekitar kamera.

---

## Slide 5: Rincian Modul Core yang Telah Selesai

### 1. RenderWare Binary Stream (`rw.hpp` / `rw.cpp`)
* Menangani parsing hierarki chunk RenderWare (Chunk Type `0x10` CLUMP, `0x0E` FRAMELIST, `0x0F` GEOMETRY, `0x14` ATOMIC).
* Mengonversi **BinMesh triangle strips** menjadi list segitiga siap render.
* Membaca properti material (ambience, diffuse, specular) dan efek lampu 2D (*2D Effects coronas*).

### 2. Texture Dictionary & DXT Decoder (`txd.hpp` / `txd.cpp`)
* Dekompresi tekstur terkompresi **DXT1, DXT3, dan DXT5** langsung di CPU.
* Mendukung format uncompressed 32-bit RGBA, 16-bit (RGB565, RGBA5551, RGBA4444), serta 4-bit/8-bit Paletted (*Color Look-Up Table*).
* Dilengkapi algoritma **Texture Bleeding** pada alpha channel untuk mencegah artifak garis hitam saat filtering mipmap.

### 3. Collision Archives & Physics Engine (`col.hpp`, `surface.hpp`, `phys.hpp`)
* **Multi-Version COL Parser**: Mendukung seluruh versi collision RenderWare: `COLL` (GTA III/VC), `COL2`, `COL3`, dan `COL4` (San Andreas).
* **Spatial Partitioning (2D Grid)**: Mempartisi seluruh map koordinat [-3000, 3000] ke dalam sel berukuran 100m untuk query tabrakan berkecepatan mikrodetik.
* **Narrow-Phase Geometry**: Algoritma Ericson untuk closest point pada segitiga, Möller-Trumbore raycasting, dan AABB box slab testing.
* **Ground & Surface Detection**: Menghitung ketinggian tanah persis (*ground Z*), normal permukaan, dan material lantai (`TARMAC`, `GRASS`, `SAND`, dll).
* **Walker Kinematics**: Kontroler karakter kapsul CJ (dua bola bertumpuk) dengan gravitasi, lompat, jongkok (*crouch*), pendeteksi jatuh (*fall damage*), dan dorongan keluar dinding (*push sphere*).

---

## Slide 6: Fitur & Kontrol 3D Map Viewer

Jendela viewer 3D native Win32 telah terintegrasi dengan mode Free-Fly dan Walking:

```text
 ┌────────────────────────────────────────────────────────────────────────┐
 │ sa-cpp [WALK] | 60 FPS | Mat: TARMAC (G: 12.3m) | Pos: 2495 -1685 40   │
 ├────────────────────────────────────────────────────────────────────────┤
 │                                                                        │
 │                      [ Real-time 3D Viewport ]                         │
 │                                                                        │
 │   • Grove Street Cul-de-sac & CJ Walking Physics                       │
 │   • Real-time Terrain Snapping, Ground Raycast & Wall Push-out         │
 │   • Third-Person Orbit Camera with Dynamic Obstacle Occlusion          │
 │   • Real-time Sky Gradient, Fog System, and Day/Night Cycle            │
 │                                                                        │
 └────────────────────────────────────────────────────────────────────────┘
```

* **Navigasi Mode**:
  * `V`: Berpindah secara instan antara **Free-Fly Mode** dan **Walking Mode** (langsung menempel ke tanah).
  * `W, A, S, D`: Bergerak maju, mundur, kiri, kanan.
  * `Space`: Naik (pada Fly mode) atau Melompat (pada Walk mode).
  * `C`: Turun (pada Fly mode) atau Jongkok (pada Walk mode).
  * `Shift`: Boost kecepatan (sprint / fast fly).
* **Kamera**:
  * Mouse untuk rotasi pandangan (orbit third-person pada Walk mode, first-person pada Fly mode).
  * Kamera otomatis maju jika terhalang dinding/atap berkat kalkulasi `phys.camera_distance`.
  * `Tab` untuk mengunci/melepas kursor mouse.
* **Sistem Waktu (Day/Night)**: Tekan `[` atau `]` untuk mengubah jam dalam game (langit berubah dinamis antara siang, senja, dan malam).
* **Teleport Cepat (Tombol 1–6)**:
  1. Grove Street
  2. Bandara Los Santos
  3. Doherty, San Fierro
  4. The Strip, Las Venturas
  5. Puncak Gunung Chiliad (Z: 520m)
  6. Vinewood Sign

---

## Slide 7: Rencana Pengembangan Selanjutnya (Next Roadmap)

```mermaid
gantt
    title Roadmap Pengembangan Lanjutan sa-cpp
    dateFormat  YYYY-MM-DD
    section Selesai
    Fase 1 Binary & Format Parsers     :done, 2026-10-20, 2026-10-23
    Fase 2 World Registry & Streaming  :done, 2026-10-24, 2026-10-25
    Fase 3 Win32 & OpenGL 1.1 Viewer   :done, 2026-10-25, 2026-10-25
    Fase 4 Collision & Ground Physics  :done, 2026-10-25, 2026-10-25
    section Akan Datang
    Fase 5 Animasi Karakter & CJ (.ifp): active, 2026-10-26, 4d
    Fase 6 Fisika Kendaraan & Mobil    : 2026-10-30, 5d
    Fase 7 Upgrade Renderer (Vulkan)   : 2026-11-04, 7d
```

1. **Character Animation System (`ifp.cpp` / `cj.cpp`)**:
   * Membaca file animasi `anim/ped.ifp` dan menerapkan *skeletal skinning* pada model karakter CJ (`player.dff` / `player.txd`).
2. **Vehicle Dynamics & Handling (`car.cpp` / `handling.cfg`)**:
   * Parsing `data/handling.cfg` dan implementasi simulasi suspensi 4 roda, akselerasi, kemudi, dan ban.
3. **Timecycle & Atmospheric Lighting (`timecyc.cpp`)**:
   * Parsing tabel warna pencahayaan atmosferik `data/timecyc.dat` untuk kabut dan cuaca autentik.
4. **Vulkan Backend**:
   * Menyediakan alternatif renderer modern berbasis Vulkan untuk grafis berteknologi mutakhir.

---

## Slide 8: Kesimpulan & Q&A

* **Pencapaian**: Proyek `sa-cpp` berhasil membuktikan bahwa engine game kompleks sekelas GTA: San Andreas dapat direkonstruksi ke dalam **C++20** yang rapi, modular, dan memiliki performa loading sangat cepat (< 0.35 detik) tanpa bergantung pada library pihak ketiga.
* **Fisika & Interaksi**: Sistem collision dan walker controller telah berfungsi penuh untuk penjelajahan darat San Andreas.
* **Status**: Siap dijalankan (*Production Ready*) untuk eksplorasi peta dunia penuh secara real-time.

---
*Dibuat untuk dokumentasi teknis dan materi presentasi rekayasa perangkat lunak game engine.*
