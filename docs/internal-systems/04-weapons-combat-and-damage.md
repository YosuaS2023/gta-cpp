# Dokumentasi Sistem Internal: Weapons, Combat & Damage Engine

Dokumentasi teknis mendalam mengenai sistem persenjataan, inventaris, mekanika tembakan hitscan, fisika selongsong peluru (*shell casings*), serta kalkulasi kerusakan dan ledakan kendaraan pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header Tempur: [`include/sa/combat.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/combat.hpp)
* Sumber Tempur: [`src/combat.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/combat.cpp)
* Entitas Kendaraan: [`include/sa/car.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/car.hpp) & [`src/car.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/car.cpp)

---

## 2. Struktur Data Utama

### 2.1 Struktur Senjata (`Weapon`)
Mewakili atribut balistik dan gameplay satu jenis senjata yang dimuat dari `data/weapon.dat`:
```cpp
struct Weapon {
    std::string name;       // Nama kode (PISTOL, SHOTGUN, AK47, M4, ROCKETLA)
    float range;            // Jarak tembak maksimum (misal: 35m untuk pistol, 90m untuk rifle)
    int32_t model_id;       // ID model DFF dari default.ide (misal: 346 = Colt 45, 355 = AK-47)
    uint32_t clip;          // Kapasitas magasin peluru (misal: 17 untuk pistol, 30 untuk AK-47)
    float damage;           // Kerusakan per peluru
    float interval;         // Waktu jeda antar tembakan (cooldown detik)
    uint32_t pellets;       // Jumlah butir proyektil (1 untuk senapan, 7 untuk shotgun)
    float spread;           // Luas sebaran tembakan (cone spread radians)
    Vec3 fire_offset;       // Offset laras senjata relatif terhadap tangan
    bool auto_fire;         // True jika senjata dapat menembak beruntun (full-auto)
    float move_speed;       // Pengali kecepatan gerak pemain saat menembak
    float reload_time;      // Durasi animasi isi ulang magasin
    uint8_t slot;           // Slot kategori inventaris senjata (0 - 12)
};
```

### 2.2 Fisika Selongsong Peluru (`ShellCasing`)
Mewakili selongsong proyektil yang terlontar dari ruang senjata:
* `pos`, `vel`: Posisi dan vektor kecepatan lontar di dunia 3D.
* `rot`, `rot_vel`: Orientasi sudut dan kecepatan guling (*tumbling rotation*).
* `type`: 0 (Pistol/SMG 9mm kecil), 1 (Selongsong merah Shotgun 12-gauge), 2 (Selongsong kuningan kaliber besar Rifle 7.62mm/5.56mm).

---

## 3. Alur Penembakan & Resolusi Balistik (`Combat::fire`)

Proses penembakan mengalir secara sinkron per frame sebagai berikut:

```mermaid
flowchart TD
    Trigger["Input Tembak (Klik Kiri)"] --> CheckAmmo{"Magasin > 0 & Cooldown <= 0?"}
    CheckAmmo -- Tidak --> AutoReload["Mulai Isi Ulang (reload = reload_time)"]
    CheckAmmo -- Ya --> Decrement["Kurangi Isi Magasin & Set Cooldown"]
    
    Decrement --> ShellSpawn["Lontarkan Selongsong Peluru\n(spawn_shell dengan gaya ke kanan-atas)"]
    Decrement --> PelletsLoop["Loop Tiap Butir Proyektil (1x atau 7x)"]
    
    PelletsLoop --> SpreadCalc["Hitung Vektor Arah dengan Sebaran Acak\n(Random Uniform Cone Angle)"]
    SpreadCalc --> RayWorld["Raycast Sinar ke Kolisi Dunia & Kendaraan\n(ray_sphere & ray_body)"]
    
    RayWorld --> Impact{"Menabrak Objek?"}
    Impact -- Tembok / Tanah --> Sparks["Spawn Efek Percikan Logam / Debu (Spark)"]
    Impact -- Kendaraan --> VehDamage["Kurangi Health Kendaraan & Tambah Bekas Peluru"]
    Impact -- Tidak Menabrak --> MaxRange["Gambar Garis Tracer hingga Jarak Maksimum"]
    
    VehDamage --> CheckExplode{"Health Kendaraan <= 0?"}
    CheckExplode -- Ya --> BlastEvent["Trigger pending_blasts (Ledakan Kendaraan)"]
```

---

## 4. Mekanisme Kerusakan & Ledakan Kendaraan

### 4.1 Resolusi Kerusakan Bodi Mobil (`ray_body`)
Setiap mobil memiliki volume pembatas (*oriented bounding box* dan *support spheres*). Sinar tembakan diuji terhadap bodi mobil:
* Jika proyektil mengenai mobil, *health* berkurang sebesar nilai `damage` senjata (senapan serbu mengurangi 30 HP, senapan gentel jarak dekat mengurangi $7 \times 10 = 70\text{ HP}$).
* Gaya dorong kinetik impuls tembakan ditambahkan pada kecepatan sudut dan linier mobil.

### 4.2 Ledakan Berantai & Propagasi Gelombang Kejut (`Explosion::damage_at`)
Ketika *health* kendaraan mencapai nol, terjadi ledakan berkekuatan tinggi (`radius = 9.0f` meter):
1. **Pemeriksaan Garis Pandang (*Line-of-Sight*)**:
   Sinar ditarik dari titik pusat ledakan $\vec{P}_{\text{blast}}$ ke target $\vec{P}_{\text{target}}$. Jika terhalang tembok solid, kerusakan diabaikan.
2. **Pelemahan Kerusakan Kuadratik (*Damage Falloff*)**:
   $$\text{Kekuatan} = \max\left(0.0, 1.0 - \frac{\text{jarak}}{\text{radius}}\right)$$
   $$\text{Damage} = 250.0 \times \text{Kekuatan}$$
3. **Efek Impuls Gelombang Kejut**:
   Objek di sekitar ledakan terlempar menjauhi titik pusat sebanding dengan nilai kekuatan ledakan, memicu ledakan berantai pada mobil-mobil yang parkir berdekatan.

---

## 5. Visualisasi Efek Tempur di GPU
* **Muzzle Flash**: Ditampilkan sebagai quad bertekstur partikel bintang kilatan yang selalu menghadap kamera (*billboard orientation*) tepat di ujung laras senjata selama $0.05$ detik.
* **Bullet Tracers**: Garis tipis bercahaya kuning/putih yang menghubungkan posisi laras dengan titik benturan.
* **Rendering Senjata**: Model 3D senjata dihubungkan secara dinamis ke matriks tulang telapak tangan kanan CJ menggunakan `hand_model_matrix()` di [`src/cj.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/cj.cpp).

---

## 6. Contoh Kode Implementasi & Use Cases

### Use Case 1: Inisialisasi Senjata & Memberikan Senjata ke Pemain
Contoh memuat basis data senjata dari `weapon.dat` dan memberikan Colt 45 dan AK-47 ke inventaris:

```cpp
#include "sa/combat.hpp"
#include "sa/world.hpp"
#include "sa/gl.hpp"
#include <iostream>

sa::Combat setup_player_arsenal(sa::World& world, sa::GlGpu& gpu) {
    // Membaca data/weapon.dat dan model DFF senjata dari default.ide
    sa::Combat combat = sa::Combat::load(world, gpu);

    // Berikan senjata ke pemain:
    // 346 = Pistol Colt 45, 100 butir peluru
    // 355 = Senapan Serbu AK-47, 300 butir peluru
    combat.give(346, 100);
    combat.give(355, 300);

    std::cout << "[+] Senjata aktif: " << combat.weapon().name 
              << " | Peluru: " << combat.ammo_text() << "\n";
    return combat;
}
```

### Use Case 2: Eksekusi Tembakan Senjata (Hitscan, Shell Casing & Recoil)
Contoh pemanggilan fungsi penembakan saat pemain menekan tombol klik kiri mouse:

```cpp
void fire_equipped_weapon(sa::Combat& combat, const sa::Phys& phys, const sa::World& world, 
                          std::vector<sa::Car>& cars, const sa::Mat4& hand_matrix, 
                          const sa::Vec3& aim_dir, bool mouse_held, bool mouse_pressed) {
    // Hitung posisi ujung laras senjata di dunia 3D
    sa::Vec3 muzzle = combat.muzzle_from_matrix(hand_matrix);

    // Tembakkan senjata: melakukan hitscan, spawn selongsong, dan kurangi darah mobil
    auto event_sfx = combat.fire(phys, world, cars, muzzle, aim_dir, mouse_held, mouse_pressed);
    if (event_sfx) {
        // Mainkan efek audio tembakan (misal: "gun_shot_ak47")
        std::cout << "[*] Tembakan dilepaskan! SFX: " << *event_sfx << "\n";
    }

    // Periksa apakah ada mobil yang hancur terbakar akibat peluru
    auto destructions = combat.take_destructions();
    for (const auto& [car_index, player_caused] : destructions) {
        std::printf("[!] Mobil #%d meledak akibat tembakan pemain!\n", car_index);
    }
}
```

### Use Case 3: Memproses Ledakan & Gelombang Kejut (*Blast Impulse*)
Contoh memeriksa event ledakan granat atau ledakan mobil untuk mementalkan objek di sekitarnya:

```cpp
void update_combat_explosions(sa::Combat& combat, const sa::Phys& phys, 
                              const sa::World& world, std::vector<sa::Car>& cars, float dt) {
    // Update posisi selongsong peluru yang jatuh memantul dan memudarkan jejak tracer
    combat.update(cars, dt);

    // Proses kalkulasi gelombang kejut ledakan
    combat.process_explosions(phys, world, cars);

    auto blasts = combat.take_explosions();
    for (const auto& blast : blasts) {
        std::printf("[*] Ledakan pada (%.1f, %.1f, %.1f) dengan radius %.1f meter.\n",
                    blast.pos.x, blast.pos.y, blast.pos.z, blast.radius);
    }
}
```

