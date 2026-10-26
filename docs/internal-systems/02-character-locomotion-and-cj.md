# Dokumentasi Sistem Internal: Karakter CJ, Animasi & Lokomosi Pedestrian

Dokumentasi teknis mengenai sistem karakter Carl Johnson (CJ), perakitan tekstur pakaian (*clothing atlas*), hierarki kerangka HAnim, percampuran animasi IFP (*animation blending*), *aiming overlay*, dan integrasi lokomosi kapsul.

---

## 1. Berkas Terkait

* Header CJ: [`include/sa/cj.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/cj.hpp)
* Sumber CJ: [`src/cj.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/cj.cpp)
* Header Pedestrian / HAnim: [`include/sa/ped.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/ped.hpp)
* Sumber Pedestrian / HAnim: [`src/ped.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/ped.cpp)
* Walker Controller: [`include/sa/phys.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/phys.hpp) & [`src/phys.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/phys.cpp)

---

## 2. Struktur Data Karakter

### 2.1 `CjPart` & Perakitan Pakaian
Berbeda dari pedestrian standar yang menggunakan satu file model DFF tunggal, karakter CJ di GTA San Andreas tersusun dari beberapa komponen tubuh terpisah yang dapat dikustomisasi:
* `head`: Wajah dan gaya rambut.
* `torso` / `vest`: Badan dan kaos/jaket.
* `legs` / `jeans`: Celana.
* `feet` / `sneakers`: Sepatu.
* `hands`: Tangan/sarung tangan.

Setiap bagian direpresentasikan oleh `CjPart` (`cj.hpp`):
```cpp
struct CjPart {
    Ped ped;                    // Data geometri dan skinning RenderWare
    uint32_t texture_id = 0;   // ID tekstur OpenGL yang dimuat dari player.txd
    std::vector<size_t> offsets;// Offset vertex untuk perakitan batch
};
```

### 2.2 Hierarki Tulang & Skinning (`SkeletonBone`, `Skin` di `ped.hpp`)
* **RenderWare HAnim (`0x11E`)**:
  Menyimpan pohon hierarki kerangka (*bone hierarchy*) dengan ID tulang autentik GTA SA (misalnya `Bone 3` = Spine/Dada, `Bone 8` = Leher, `Bone 24` = Tangan Kanan).
* **RenderWare Skin PLG (`0x116`)**:
  Menyimpan bobot per-vertex (*vertex skinning weights*) hingga 4 pengaruh tulang per vertex (`indices[4]` dan `weights[4]`) beserta matriks `inverse_bind` untuk Linear Blend Skinning (LBS).

---

## 3. Finite State Machine (FSM) Lokomosi CJ

Status gerak CJ dikendalikan melalui `movement_pose_with_depth` yang mengevaluasi input kecepatan, gravitasi, permukaan tanah, dan ketinggian air:

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Walk : Kecepatan > 0.15 m/s
    Walk --> Run : Kecepatan > 2.2 m/s
    Run --> Sprint : Kecepatan > 4.5 m/s
    Sprint --> Run : Kecepatan < 4.5 m/s
    Run --> Walk : Kecepatan < 2.2 m/s
    Walk --> Idle : Kecepatan < 0.15 m/s

    Idle --> Crouch : Tombol C (Duck)
    Crouch --> CrouchWalk : Input Gerak saat Jongkok
    CrouchWalk --> Crouch : Berhenti saat Jongkok
    Crouch --> Idle : Tombol C dilepas

    Idle --> JumpLaunch : Tombol Spasi (di tanah)
    Walk --> JumpLaunch : Tombol Spasi (di tanah)
    JumpLaunch --> JumpGlide : vz > 0 (mengudara)
    JumpGlide --> Fall : vz < -3.0 m/s (jatuh bebas)
    Fall --> Idle : Mendarat di tanah (Ground Snapping)

    Idle --> SwimBreast : Masuk ke perairan dangkal
    SwimBreast --> SwimTread : Berhenti berenang di air
    SwimTread --> SwimBreast : Maju di air
    SwimTread --> SwimDive : Menyelam ke bawah air
```

---

## 4. Mekanisme & Fitur Penting

### 4.1 Cross-Fading Animasi IFP (`transition` & `blend_t`)
Ketika berpindah dari satu klip animasi ke klip lainnya (misalnya dari `idle` ke `run`):
1. Pose kerangka pada frame terakhir disimpan ke dalam buffer `blend_from`.
2. Timer transisi `blend_t` diinisialisasi ke `0.0f` dan bertambah seiring berjalannya waktu hingga `MOVE_BLEND_TIME` (sekitar $0.18$ detik).
3. Matriks lokal setiap tulang diinterpolasi secara linear (*lerp*) antara pose lama dan pose klip baru:
   $$\vec{P}_{\text{blended}} = (1.0 - \alpha) \cdot \vec{P}_{\text{prev}} + \alpha \cdot \vec{P}_{\text{new}}, \quad \alpha = \text{clamp}\left(\frac{\text{blend\_t}}{0.18}, 0.0, 1.0\right)$$

### 4.2 Aiming & Recoil Upper-Body Overlay (`aim_weapon_stance`)
Saat pemain mengarahkan senjata (*aiming* dengan klik kanan):
* Animasi kaki tetap memutar gerakan lokomosi dasar (`idle`, `walk`, atau `crouch`).
* Tulang belakang bagian atas (*spine / bone 3*) dan lengan kanan/kiri digantikan oleh klip senjata spesifik (`aim_handgun`, `aim_rifle`, `aim_shotgun`, `duck_rifle`, dll).
* Sudut elevasi kamera (*pitch*) dipetakan ke rotasi tulang belakang melalui `AimRotation`:
  $$\text{Pitch}_{\text{spine}} = \text{clamp}(\text{cam\_pitch} \cdot 0.65, -45^\circ, +50^\circ)$$
* Ketika pemain menembak, `trigger_fire_recoil` memajukan waktu animasi aim sebesar fraksi durasi recoil ($0.22$ detik) untuk menghasilkan hentakan bahu yang autentik.

### 4.3 Pose Duduk & Menyetir Kendaraan (`driving_pose` & `DriveBlend`)
Ketika CJ masuk ke dalam mobil:
1. Posisi kaki CJ dikunci ke titik koordinat bangku pengemudi (`CarModel::seat`).
2. Tangan CJ diletakkan pada setir mobil.
3. Gerakan setir diinterpolasi secara proporsional menggunakan struktur `DriveBlend`:
   * Klip `drive_l`: Bobot dinaikkan saat belok kiri penuh (`steer < -0.1`).
   * Klip `drive_r`: Bobot dinaikkan saat belok kanan penuh (`steer > 0.1`).
   * Klip `car_lb`: Diterapkan saat mobil mundur (*reverse*).

### 4.4 Deteksi Langkah Kaki (*Footstep Events*)
`Cj::footstep_events_since` memantau fase siklus waktu normalisasi ($t / \text{duration}$) pada klip jalan atau lari. Ketika fase melewati titik kontak kaki kiri ($t \approx 0.25$) atau kaki kanan ($t \approx 0.75$), sebuah event langkah kaki dipancarkan ke subsistem audio untuk memainkan efek suara tapak kaki berdasarkan material permukaan tanah.

---

## 5. Hubungan dengan Subsistem Lain
* **Collision & Ground**: [`src/phys.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/phys.cpp) mengatur pergerakan kapsul `Walker`, gravitasi vertikal $v_z$, dan deteksi sentuhan tanah.
* **Senjata**: [`src/combat.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/combat.cpp) mengambil matriks tangan (`hand_model_matrix`) untuk merender senjata yang terpasang di telapak tangan CJ.
* **Kamera**: [`src/viewer.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/viewer.cpp) membaca posisi mata dan bahu CJ untuk kamera orang ketiga dan kamera intip bidik (*over-the-shoulder*).

---

## 6. Contoh Kode Implementasi & Use Cases

### Use Case 1: Memuat Karakter CJ Lengkap dengan Pakaian & Animasi IFP
Contoh inisialisasi karakter Carl Johnson di awal start game:

```cpp
#include "sa/cj.hpp"
#include "sa/gl.hpp"
#include <iostream>

std::optional<sa::Cj> init_cj_player(const std::filesystem::path& gta_root, sa::GlGpu& gpu) {
    // Cj::load akan memuat:
    // 1. DFF & TXD pakaian: player_torso, head, jeans, sneaker dari models/generic/player.txd
    // 2. Arsip animasi karakter dari anim/ped.ifp
    auto cj = sa::Cj::load(gta_root, gpu);
    if (!cj) {
        std::cerr << "[-] Gagal memuat karakter CJ. Pastikan path instalasi GTA SA valid.\n";
        return std::nullopt;
    }

    std::cout << "[+] Karakter CJ berhasil dimuat dengan " << cj->parts.size() 
              << " bagian tubuh dan " << cj->clips.size() << " klip animasi IFP.\n";
    return cj;
}
```

### Use Case 2: Menangani Input Lokomosi, Lompat & Event Suara Langkah Kaki
Contoh mengalirkan input keyboard WASD, spasi, dan status jongkok ke FSM animasi CJ per-frame:

```cpp
void update_cj_movement(sa::Cj& cj, sa::Walker& walker, const sa::Phys& phys, 
                        const sa::World& world, float cam_yaw, float dt) {
    // Hitung vektor arah input berdasarkan arah kamera
    sa::Vec2 wish_dir{0.0f, 0.0f};
    if (GetAsyncKeyState('W') & 0x8000) wish_dir.y += 1.0f;
    if (GetAsyncKeyState('S') & 0x8000) wish_dir.y -= 1.0f;
    if (GetAsyncKeyState('D') & 0x8000) wish_dir.x += 1.0f;
    if (GetAsyncKeyState('A') & 0x8000) wish_dir.x -= 1.0f;

    bool sprint = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    bool jump   = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
    bool crouch = (GetAsyncKeyState('C') & 0x8000) != 0;

    // Simpan klip dan waktu sebelumnya untuk deteksi langkah kaki
    std::string prev_clip = cj.clip;
    float prev_t = cj.t;

    // Perbarui kapsul fisika Walker (gravitasi dan tabrakan lantai)
    walker.crouched = crouch;
    walker.step(phys, world, wish_dir * (sprint ? 2.0f : 1.0f), jump, dt);

    // Perbarui pose animasi FSM CJ (kecepatan gerak, jongkok, renang)
    cj.movement_pose_with_depth(walker.crouched, !walker.grounded, walker.swimming, false, dt);

    // Cek apakah siklus kaki memicu suara langkah di tanah
    size_t footsteps = cj.footstep_events_since(prev_clip, prev_t);
    if (footsteps > 0) {
        // Mainkan efek suara langkah kaki berdasarkan material lantai
        // (lihat modul 05-audio-engine-and-vehicle-sound.md)
    }
}
```

### Use Case 3: Mengaktifkan Upper-Body Weapon Aiming & Recoil
Contoh mengaktifkan overlay animasi bidik senjata AK-47 saat tombol klik kanan mouse ditekan:

```cpp
void update_cj_combat_pose(sa::Cj& cj, int32_t weapon_model, float cam_pitch, bool is_aiming, bool fired_shot, float dt) {
    if (is_aiming) {
        // weapon_model 355 = AK-47
        // f = forward, r = right (kemiringan torso)
        cj.aim_weapon_stance(weapon_model, 1.0f, 0.0f, cj.gait == "crouch", dt);
        
        if (fired_shot) {
            // Picu hentakan bahu menembak selama 0.22 detik
            cj.trigger_fire_recoil(weapon_model, cj.gait == "crouch", 0.22f);
        }
    } else {
        cj.stop_aim();
    }
}
```

