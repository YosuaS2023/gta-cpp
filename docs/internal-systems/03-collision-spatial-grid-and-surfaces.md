# Dokumentasi Sistem Internal: Collision, Spatial Grid & Surfaces Engine

Dokumentasi teknis mendalam mengenai sistem akselerasi grid spasial 2D, raycasting segitiga, deteksi daratan, resolusi tabrakan kapsul/bola, dan pustaka permukaan (*surfaces*) pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header Fisika: [`include/sa/phys.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/phys.hpp)
* Sumber Fisika: [`src/phys.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/phys.cpp)
* Header Model Kolisi: [`include/sa/col.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/col.hpp)
* Sumber Model Kolisi: [`src/col.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/col.cpp)
* Header Permukaan: [`include/sa/surface.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/surface.hpp)
* Sumber Permukaan: [`src/surface.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/surface.cpp)

---

## 2. Struktur Akselerasi Spasial 2D (*Spatial Grid Partitioning*)

Peta San Andreas berukuran $6000 \times 6000$ meter dengan lebih dari 50.000 objek dunia. Melakukan iterasi terhadap seluruh objek untuk deteksi tabrakan setiap frame adalah hal yang mustahil. `sa-cpp` menggunakan **2D Spatial Hash Grid**:

```mermaid
flowchart LR
    WorldObj["50.000+ Objek Dunia (IPL Instances)"] --> FilterSize{"Radius Bounding Box > 100m?"}
    FilterSize -- Ya --> LargeList["Daftar Objek Raksasa (phys.large)\n(Jembatan, Kontur Gunung, Tanah Luas)"]
    FilterSize -- Tidak --> GridHash["Grid Sel Spasial 100m\n(phys.grid[cell_key])"]
    
    QueryPos["Posisi Kueri (Raycast / Push Sphere)"] --> QueryGrid["Kueri 9 Sel Sekitar (3x3 grid)"]
    QueryGrid --> Combine["Gabungkan Kandidat (Grid + Large)"]
    LargeList --> Combine
    Combine --> NarrowPhase["Narrow-Phase Collision (Triangle Raycast / Sphere vs Mesh)"]
```

### 2.1 Hashing Sel Spasial
Setiap sel berukuran $100 \times 100$ meter. Koordinat sel dihitung sebagai:
$$g_x = \lfloor \frac{x}{100.0} \rfloor, \quad g_y = \lfloor \frac{y}{100.0} \rfloor$$
Kunci hash 64-bit yang unik dan tanpa tabrakan dibuat dengan bitwise shifting:
```cpp
uint64_t cell_key = (static_cast<uint64_t>(gx & 0xFFFFFFFF)) | 
                    (static_cast<uint64_t>(gy & 0xFFFFFFFF) << 32);
```

---

## 3. Format Data Kolisi (`ColModel`)

GTA SA menyimpan data tabrakan dalam file `.col` (arsip arsip `COLL`, `COL2`, `COL3`, atau `COL4`). Setiap model kolisi terdiri dari:
1. **Spheres (`ColSphere`)**: Titik pusat $(x, y, z)$, radius $r$, ID material, dan flag pencahayaan.
2. **Boxes (`ColBox`)**: Titik batas minimal dan maksimal $(AABB)$.
3. **Triangles (`ColTri`)**: Indeks 3 vertex, normal bidang, dan tipe material permukaan (`SurfaceType`).

---

## 4. Algoritma Utama

### 4.1 Raycast Sinar ke Segitiga (*Narrow-Phase Raycasting*)
Digunakan untuk mencari tinggi permukaan tanah di bawah roda mobil atau kaki pemain (`Phys::ground_contact`):
1. Mengubah sinar kueri dari koordinat dunia ke koordinat lokal objek menggunakan inversi matriks penempatan (*local space transform*).
2. Memeriksa tabrakan segitiga menggunakan algoritma perpotongan garis-bidang dan koordinat barisentrik (*Möller-Trumbore*).
3. Jika terdapat perpotongan dengan jarak $t \in [0, \text{length}]$, simpan titik tertinggi dan kembalikan struktur `GroundHit`:
```cpp
struct GroundHit {
    float height = 0.0f;  // Koordinat elevasi Z tempat benturan
    Vec3 normal;          // Vektor normal lereng tanah
    uint8_t material = 0; // ID material permukaan untuk efek suara/friksi
};
```

### 4.2 Resolusi Tembus Bola (*Sphere Push-Out*)
`Phys::push_sphere` mencegah kamera, pemain, dan kendaraan menembus tembok atau rintangan solid:
1. Mengambil seluruh poligon dan box di sekitar posisi bola ber-radius $r$.
2. Mencari titik terdekat pada setiap segitiga terhadap pusat bola $\vec{C}$.
3. Jika jarak titik terdekat $d < r$, terjadi penetrasi sebesar $\delta = r - d$.
4. Pusat bola didorong keluar sepanjang vektor normal penetrasi:
   $$\vec{C}_{\text{baru}} = \vec{C} + \vec{n} \cdot \delta$$

### 4.3 Logika Fisika Walker Kapsul (`Walker::step`)
Pengendali gerak karakter on-foot mengimplementasikan logika kapsul fisik:
* **Ambang Batas Langkah (`STEP = 0.45f`)**: Memungkinkan CJ menaiki trotoar atau anak tangga kecil tanpa tersangkut.
* **Ground Snapping**: Jika karakter berada dalam jarak $0.45$ meter di atas tanah, posisinya otomatis diikat (*snapped*) ke permukaan tanah untuk mencegah gerakan melayang.
* **Kalkulasi Kerusakan Jatuh (`fall_damage`)**:
  Menghitung jarak ketinggian jatuh bebas $\Delta h_{\text{fall}}$:
  $$\text{Damage} = \min(100.0, \max(0.0, \Delta h - 6.0) \times 6.0)$$
  Jatuh di bawah 6 meter tidak menghasilkan pengurangan nyawa, sedangkan jatuh di atas 22 meter berakibat kematian instan.

---

## 5. Subsistem Permukaan & Adhesi (`surface.dat` & `surfinfo.dat`)

`sa-cpp` memetakan setiap material kolisi (hingga 178 jenis permukaan) ke sifat fisik spesifik melalui `Surfaces`:
* **Friksi & Cengkeraman Ban**:
  * Aspal / Beton Kering: Koefisien cengkeraman $1.0\times$.
  * Rumput / Tanah Liar: Koefisien $0.75\times$.
  * Pasir Pantai / Gurun: Koefisien $0.65\times$.
  * Kerikil / Lumpur: Koefisien $0.55\times$.
* **Jenis Partikel & Tipe Skid Mark**: Menentukan apakah roda menghasilkan bekas hitam terbakar (`Skid`), semburan debu (`Dust`), atau cipratan lumpur (`Mud`).
* **Bank Suara Langkah Kaki**: Memetakan sentuhan kaki ke sampel audio tanah keras, kayu, aspal, air, atau pasir di subsistem audio.

---

## 6. Contoh Kode Implementasi & Use Cases

### Use Case 1: Memuat Arsip Kolisi & Menginisialisasi Grid Spasial
Contoh menginisialisasi sistem kolisi dari seluruh file `.col` yang terdaftar dalam `World`:

```cpp
#include "sa/phys.hpp"
#include "sa/world.hpp"
#include <iostream>

sa::Phys init_physics_world(sa::World& world) {
    std::cout << "[*] Memuat arsip kolisi COLL/COL2/COL3/COL4 dan surface.dat...\n";
    sa::Phys phys = sa::Phys::load(world);

    auto [loaded_models, total_instances] = phys.coverage(world);
    std::cout << "[+] Kolisi siap! Terdaftar " << phys.cols.size() << " model kolisi unik.\n";
    std::cout << "[+] Coverage: " << loaded_models << " dari " << total_instances 
              << " instansi dunia memiliki mesh kolisi solid.\n";
    return phys;
}
```

### Use Case 2: Raycasting Tanah untuk Menentukan Ketinggian & Material
Contoh mencari elevasi permukaan jalan di bawah titik kueri dan memeriksa apakah pemain berada di atas rumput atau aspal:

```cpp
void inspect_ground_underneath(const sa::Phys& phys, const sa::World& world, sa::Vec3 position) {
    // Sinar ditembakkan dari 2.0 meter di atas posisi ke bawah sejauh 10.0 meter
    sa::Vec3 ray_origin = position + sa::Vec3{0.0f, 0.0f, 2.0f};
    float ray_length = 10.0f;

    auto hit = phys.ground_contact(world, ray_origin, ray_length);
    if (hit) {
        std::printf("[+] Tanah ditemukan pada Z: %.3f m (Normal: %.2f, %.2f, %.2f)\n", 
                    hit->height, hit->normal.x, hit->normal.y, hit->normal.z);
        
        // Cek ID material permukaan
        uint8_t mat_id = hit->material;
        float grip = phys.surfaces.adhesion(mat_id);
        std::printf("[+] ID Material: %u | Koefisien Cengkeraman Ban: %.2f\n", mat_id, grip);
    } else {
        std::printf("[-] Tidak ada daratan di bawah posisi (pemain berada di atas jurang/laut dalam).\n");
    }
}
```

### Use Case 3: Menggunakan `push_sphere` untuk Mencegah Kamera Tembus Tembok
Contoh membatasi jarak kamera orang ketiga agar tidak menembus objek padat di sekitar karakter:

```cpp
sa::Vec3 resolve_camera_wall_clip(const sa::Phys& phys, const sa::World& world, 
                                  sa::Vec3 player_head, sa::Vec3 desired_cam_pos) {
    // Vektor dari kepala pemain ke kamera
    sa::Vec3 dir = desired_cam_pos - player_head;
    float wanted_dist = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (wanted_dist <= 1e-4f) return desired_cam_pos;

    dir = dir / wanted_dist; // Normalisasi arah

    // Raycast jarak aman kamera terhadap geometri padat dunia
    float safe_dist = phys.camera_distance(world, player_head, dir, wanted_dist);

    // Dapatkan posisi kamera yang aman (didorong keluar jika terlalu dekat ke poligon)
    sa::Vec3 safe_pos = player_head + dir * safe_dist;
    return phys.push_sphere(world, safe_pos, 0.25f /* radius pembatas kamera */);
}
```

