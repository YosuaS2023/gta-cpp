# Dokumentasi Subsistem Terpisah: Asset Loading, Parsers & Dynamic Streaming Engine

Dokumentasi teknis terpisah mengenai sistem pembacaan arsip biner `gta3.img`, hierarki direktif `gta.dat`, penguraian definisi `.ide` dan penempatan `.ipl` (ASCII & binary `bnry`), algoritma frustum culling, serta manajemen budget streaming dinamis pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header Arsip IMG: [`include/sa/img.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/img.hpp)
* Sumber Arsip IMG: [`src/img.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/img.cpp)
* Header Data & Map: [`include/sa/dat.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/dat.hpp)
* Sumber Data & Map: [`src/dat.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/dat.cpp)
* Header Dynamic Streamer: [`include/sa/stream.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/stream.hpp)
* Sumber Dynamic Streamer: [`src/stream.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/stream.cpp)
* Basis Data Dunia: [`include/sa/world.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/world.hpp) & [`src/world.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/world.cpp)
* Path Resolver: [`include/sa/game_paths.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/game_paths.hpp) & [`src/game_paths.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/game_paths.cpp)

---

## 2. Arsitektur Arsip Biner IMG (`models/gta3.img`)

Arsip `gta3.img` berukuran hampir $1\text{ GB}$ dan menyimpan lebih dari 16.000 file model 3D (`.dff`), tekstur (`.txd`), dan kolisi (`.col`). `sa-cpp` membaca arsip ini dengan metode **zero-RAM copy sector seek**:

```mermaid
flowchart TD
    IMGFile["File models/gta3.img (Biner di Hard Disk / SSD)"] --> HeaderCheck{"Periksa Header Magic 4-Byte"}
    HeaderCheck -- "VER2" (GTA SA) --> ReadDirV2["Baca Header Jumlah File N & Tabel Direktori 32-Byte"]
    HeaderCheck -- Non-Magic (GTA III/VC) --> ReadDirV1["Baca Direktori Terpisah dari file .dir"]
    
    ReadDirV2 --> BuildHashTable["Bangun Peta Indeks Nama File (Case-Insensitive Hash Map)\nO(1) Pencarian Nama File"]
    
    QueryFile["Kueri Model: 'infernus.dff'"] --> Lookup["Cari Offset Sektor & Ukuran Sektor"]
    Lookup --> DirectSeek["Direct File Seek: pos = offset * 2048 Byte"]
    DirectSeek --> ReadSector["Baca Tepat N * 2048 Byte ke Buffer Sementera"]
    ReadSector --> ParseRW["Umpankan Buffer ke Pengurai RenderWare (parse_dff / parse_txd)"]
```

### 2.1 Spesifikasi Entri Direktori IMG Versi 2
Setiap entri direktori berukuran tepat **32 byte**:
* `offset` (uint32, 4 byte): Posisi sektor awal dalam file arsip (dikalikan ukuran sektor standar CD-ROM $2048\text{ byte}$).
* `size` (uint16, 2 byte): Jumlah sektor yang ditempati file.
* `unused` (uint16, 2 byte): Padding.
* `name` (char[24], 24 byte): Nama file ASCII dengan ekstensi (*null-terminated*).

---

## 3. Pipeline Data Peta GTA SA (`data/gta.dat`)

Inisialisasi dunia San Andreas diorkestrasi oleh file konfigurasi induk `data/gta.dat`. Parser `dat.cpp` membaca seluruh direktif baris per baris:

```text
IDE DATA\MAPS\generic.ide        -> Memuat definisi ID model, nama DFF, dan nama TXD
IPL DATA\MAPS\LA\LAe.ipl         -> Memuat penempatan koordinat dunia (instansi objek)
COLFILE 0 MODELS\COLL\VEHICLES.COL -> Memuat arsip biner kolisi objek dan kendaraan
SPLASH loadsc2                   -> Layar loading
```

### 3.1 Item Definitions (`.ide`)
Menghubungkan nomor ID objek dengan nama model fisik dan propertinya:
* `objs`: Objek statis (gedung, jalan, pohon) dengan jarak gambar (*draw distance*).
* `tobj`: Objek temporal berbasis waktu in-game (*timed objects*). Objek hanya aktif pada jam tertentu (misalnya papan reklame neon menyala pukul $18:00 - 06:00$).
* `cars` & `peds`: Definisi model kendaraan dan pejalan kaki.
* `txdp`: Pewarisan hierarki kamus tekstur (*TXD parent link*). Jika tekstur tidak ditemukan pada TXD objek, engine mencari ke parent TXD (misalnya `vehicle.txd` untuk roda mobil) hingga 8 tingkatan pewarisan.

### 3.2 Item Placements (`.ipl`)
Menempatkan instansi objek ke dalam ruang koordinat 3D dunia:
* **Format ASCII Teks**: Baris `inst` berisi:
  $$\text{ID}, \text{ModelName}, \text{Interior}, X, Y, Z, Q_x, Q_y, Q_z, Q_w, \text{LodIndex}$$
* **Format Biner Pre-Compiled (`bnry`)**:
  Sektor peta padat dikompilasi ke format biner untuk pemuatan instan tanpa parsing teks string. `sa-cpp` mendukung kedua format secara otomatis.

---

## 4. Mesin Dynamic Streaming & Frustum Culling (`Streamer`)

Untuk menjaga rendering berjalan mulus di atas $60\text{ FPS}$ pada peta terbuka raksasa, subsistem `Streamer` melakukan seleksi objek secara real-time:

```mermaid
flowchart TD
    CamPos["Posisi & Vektor Kamera (Eye, Forward, Right, Up)"] --> CalcFrustum["Bangun Kerucut Pandang Kamera (ViewFrustum)"]
    CalcFrustum --> LoopInst["Iterasi Seluruh Instansi Objek Dunia (50.000+ Objek)"]
    
    LoopInst --> DistanceTest{"Jarak Objek < Jarak Gambar (Draw Distance)?"}
    DistanceTest -- Tidak --> CullFar["Abaikan Objek (Terlalu Jauh)"]
    DistanceTest -- Ya --> FrustumTest{"Objek Berada di Dalam Bidang Pandang Kamera?\n(ViewFrustum::sees(center, radius))"}
    
    FrustumTest -- Tidak --> CullFrustum["Abaikan Objek (Di Luar Pandangan Kamera)"]
    FrustumTest -- Ya --> CheckLOD{"Apakah Objek Memiliki Versi LOD Jarak Jauh?"}
    
    CheckLOD -- Jarak Dekat --> RenderHigh["Pilih Model Detail Tinggi (High-Detail Mesh)"]
    CheckLOD -- Jarak Jauh --> RenderLOD["Pilih Model Poligon Rendah (LOD Low-Poly Mesh)"]
    
    RenderHigh --> StreamQueue["Periksa Ketersediaan di VRAM GPU (ModelSlot)"]
    RenderLOD --> StreamQueue
    
    StreamQueue -- Belum Dimuat --> BudgetLoad["Muat dari models/gta3.img Sesuai Budget Frame"]
    StreamQueue -- Sudah Siap --> DrawList["Eksekusi glCallList"]
```

### 4.1 Matematika Frustum Culling Cepat (`ViewFrustum::sees`)
Uji perpotongan bola pembatas (*bounding sphere*) ber-radius $R$ terhadap kerucut pandang kamera:
1. Hitung vektor jarak dari kamera ke pusat objek: $\vec{D} = \vec{C} - \vec{E}$.
2. Proyeksikan $\vec{D}$ ke sumbu lokal kamera:
   $$X_{\text{local}} = \vec{D} \cdot \vec{R}_{\text{cam}}, \quad Y_{\text{local}} = \vec{D} \cdot \vec{U}_{\text{cam}}, \quad Z_{\text{local}} = \vec{D} \cdot \vec{F}_{\text{cam}}$$
3. Jika objek berada di belakang kamera ($Z_{\text{local}} < -R$), objek langsung dibuang (*culled*).
4. Periksa batas bidang lateral dengan memperhitungkan pelebaran sudut pandang:
   $$|X_{\text{local}}| \le Z_{\text{local}} \cdot \tan(\theta_x) + R \cdot \sqrt{1 + \tan^2(\theta_x)}$$
   $$|Y_{\text{local}}| \le Z_{\text{local}} \cdot \tan(\theta_y) + R \cdot \sqrt{1 + \tan^2(\theta_y)}$$
   Metode ini mengevaluasi visibilitas objek dalam hitungan nanodetik tanpa perlu melakukan normalisasi bidang 6-plane yang lambat.

### 4.2 Manajemen Budget Streaming Frame
Agar tidak terjadi jeda patah-patah (*stuttering / micro-freeze*) saat pemain bergerak cepat melintasi kota, pembacaan file dari disk dan kompilasi display list dibatasi oleh kuota waktu maksimum per frame. Sisa antrean model yang belum dimuat akan dilanjutkan pada frame berikutnya secara bertahap.

---

## 5. Contoh Kode Implementasi & Use Cases

### Use Case 1: Mencari & Membaca File Spesifik dari `gta3.img`
Contoh melakukan lookup berkecepatan tinggi $O(1)$ untuk membaca model `infernus.dff` langsung dari sektor disk:

```cpp
#include "sa/img.hpp"
#include <iostream>

void read_car_from_img(const std::filesystem::path& gta_root) {
    auto img_path = gta_root / "models" / "gta3.img";
    auto archive = sa::ImgArchive::open(img_path);
    if (!archive) {
        std::cerr << "[-] Gagal membuka models/gta3.img\n";
        return;
    }

    std::cout << "[+] Berhasil membuka arsip! Jumlah entri: " << archive->entries().size() << "\n";

    // Cari file secara case-insensitive
    auto file_bytes = archive->read("infernus.dff");
    if (file_bytes) {
        std::cout << "[+] 'infernus.dff' ditemukan dan terbaca! Ukuran: " 
                  << file_bytes->size() << " byte.\n";
    } else {
        std::cout << "[-] File 'infernus.dff' tidak ditemukan dalam arsip.\n";
    }
}
```

### Use Case 2: Menginisialisasi Basis Data Dunia Peta dari `data/gta.dat`
Contoh memuat 14.000+ definisi objek dan 50.000+ penempatan instansi dunia:

```cpp
#include "sa/world.hpp"
#include <iostream>

sa::World load_san_andreas_world(const std::filesystem::path& gta_root) {
    std::cout << "[*] Membaca data/gta.dat dan seluruh file .ide / .ipl...\n";
    
    // World::load memuat:
    // 1. gta3.img & gta_int.img
    // 2. Seluruh file .ide (definisi model & LOD)
    // 3. Seluruh file .ipl (penempatan di dunia nyata)
    sa::World world = sa::World::load(gta_root);

    std::cout << "[+] Sukses! Definisi objek: " << world.defs.size() << "\n";
    std::cout << "[+] Sukses! Instansi penempatan dunia: " << world.instances.size() << "\n";
    return world;
}
```

### Use Case 3: Loop Dynamic Streaming & Frustum Culling Per Frame
Contoh menjalankan streamer dengan budget frame agar tidak terjadi stuttering:

```cpp
#include "sa/stream.hpp"
#include "sa/gl.hpp"

void update_world_streaming(sa::Streamer& streamer, sa::World& world, sa::GlGpu& gpu, 
                            sa::Vec3 camera_pos, sa::Vec3 camera_fwd, sa::Vec3 camera_right, 
                            sa::Vec3 camera_up, float fov_rad, float aspect_ratio) {
    // 1. Konstruksi kerucut pandang kamera aktif
    sa::ViewFrustum frustum = sa::ViewFrustum::from_camera(
        camera_pos, camera_fwd, camera_right, camera_up, fov_rad, aspect_ratio
    );

    // 2. Eksekusi seleksi objek, frustum culling, dan LOD distance swap
    // Model yang terlihat akan masuk antrean budget streaming
    streamer.step(world, gpu, frustum, camera_pos);

    // 3. Gambar seluruh objek dunia yang saat ini sudah siap di VRAM GPU
    streamer.render(world, frustum, camera_pos);
}
```

