# Dokumentasi Subsistem Terpisah: RenderWare Binary Stream & Formats (DFF, TXD, IFP)

Dokumentasi teknis terpisah mengenai arsitektur biner Criterion RenderWare 3.x, pengurai model 3D (`.dff`), dekompresi kamus tekstur (`.txd`), serta format animasi paket kunci (*animation package* `.ifp`) pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header RenderWare DFF: [`include/sa/rw.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/rw.hpp)
* Sumber RenderWare DFF: [`src/rw.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/rw.cpp)
* Header Texture TXD: [`include/sa/txd.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/txd.hpp)
* Sumber Texture TXD: [`src/txd.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/txd.cpp)
* Header Animasi IFP: [`include/sa/ifp.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/ifp.hpp)
* Sumber Animasi IFP: [`src/ifp.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/ifp.cpp)

---

## 2. Arsitektur Biner RenderWare Stream

Seluruh file biner RenderWare (`.dff`, `.txd`, `.bsp`) dibangun di atas struktur hierarki **Chunk** biner standar 12-byte:

```text
+-------------------+-------------------+-------------------+
|  Type (uint32)    |  Size (uint32)    | LibraryID (uint32)|
|  [4 Bytes]        |  [4 Bytes]        |  [4 Bytes]        |
+-------------------+-------------------+-------------------+
|               Payload Data [Size Bytes]                   |
+-----------------------------------------------------------+
```

### 2.1 Identifikasi Versi RenderWare (`LibraryID`)
Versi engine dapat didekode dari `LibraryID` 32-bit:
```cpp
uint32_t rw_version = (library_id >> 16) & 0x3F;
uint32_t build_num  = library_id & 0xFFFF;
```
GTA San Andreas menggunakan RenderWare versi **3.6.0.3** (`0x1803FFFF`).

### 2.2 Tabel ID Chunk Standar
| ID Heksadesimal | Nama Chunk | Fungsi dalam Model GTA SA |
| :--- | :--- | :--- |
| `0x01` | `rwID_STRUCT` | Data mentah struktur internal |
| `0x02` | `rwID_STRING` | Teks string (nama tekstur, nama frame) |
| `0x03` | `rwID_EXTENSION` | Container ekstensi plugin tambahan |
| `0x06` | `rwID_TEXTURE` | Referensi tekstur pada material |
| `0x07` | `rwID_MATERIAL` | Properti material (warna difus, tekstur) |
| `0x08` | `rwID_MATLIST` | Daftar seluruh material dalam geometri |
| `0x0E` | `rwID_FRAMELIST` | Pohon hierarki tulang & node posisi |
| `0x0F` | `rwID_GEOMETRY` | Geometri mesh 3D (vertex, UV, normal) |
| `0x10` | `rwID_CLUMP` | Root kontainer objek 3D model lengkap |
| `0x14` | `rwID_ATOMIC` | Penghubung antara Frame dan Geometri |
| `0x116`| `rwID_SKIN` | Plugin Skinning per-vertex (bobot tulang) |
| `0x11E`| `rwID_HANIM` | Plugin Kerangka Hierarki Animasi (HAnim) |
| `0x506`| `rwID_BINMESH` | Plugin Segitiga Terkompilasi GPU (Strips / Lists) |
| `0x253F2FC` | `rwID_2DEFFECT` | Titik efek cahaya lampu, partikel, & tangga |

---

## 3. Pengurai Geometri DFF (`parse_dff`)

Struktur model DFF diurai melalui langkah terstruktur:
1. **FrameList Parsing**: Membaca seluruh matriks rotasi $3 \times 3$, vektor translasi $(x, y, z)$, serta indeks parent untuk setiap frame. Matriks transformasi dunia dihitung dengan mengalikan matriks frame anak dengan matriks frame induk.
2. **Geometry Parsing**: Membaca koordinat vertex, normal pencahayaan, warna vertex (*pre-lit vertex colors*), dan koordinat tekstur $(U, V)$.
3. **BinMesh Triangle Strips to Lists**:
   RenderWare sering menyimpan geometri dalam bentuk *Triangle Strip* (`rwGL_TRIANGLE_STRIP`). `sa-cpp` secara otomatis mengonversinya menjadi segitiga terindeks (*indexed triangle list*) dengan membalik urutan winding secara bergantian ($v_0, v_1, v_2$ lalu $v_1, v_0, v_2$) agar orientasi normal selalu konsisten ke arah luar.

---

## 4. Dekompresi Kamus Tekstur TXD (`parse_txd`)

File `.txd` menyimpan banyak tekstur dalam format raster native Direct3D 8 / Direct3D 9. `sa-cpp` menyertakan dekompresor mandiri untuk seluruh format yang digunakan GTA San Andreas:

```mermaid
flowchart TD
    TXD["Buffer Biner .txd"] --> NativeChunk["Baca rwID_TEXTURENATIVE"]
    NativeChunk --> FormatCheck{"Periksa Format Raster & Flag Kompresi"}
    
    FormatCheck -- DXT1 (BC1) --> DecDXT1["Dekompresi Blok 4x4 (Color Endpoints RGB565 + 1-Bit Alpha)"]
    FormatCheck -- DXT3 (BC2) --> DecDXT3["Dekompresi Blok 4x4 (RGB Blok + 4-Bit Alpha Eksplisit)"]
    FormatCheck -- DXT5 (BC3) --> DecDXT5["Dekompresi Blok 4x4 (RGB Blok + 8-Step Interpolasi Alpha)"]
    FormatCheck -- 8-Bit Paletted --> DecPal8["Lookup Indeks Piksel ke Tabel Palet 256 Warna RGBA"]
    FormatCheck -- 4-Bit Paletted --> DecPal4["Lookup Indeks Piksel ke Tabel Palet 16 Warna RGBA"]
    FormatCheck -- 16-Bit Asli --> Dec16["Konversi Format RGB565 / ARGB1555 / ARGB4444 ke RGBA32"]
    FormatCheck -- 32-Bit Asli --> Dec32["Swap Kanal Warna dari BGRA ke RGBA"]
    
    DecDXT1 --> OutputImage["Struktur Image (RGBA32 Bitmmap) -> Siap Upload ke GPU"]
    DecDXT3 --> OutputImage
    DecDXT5 --> OutputImage
    DecPal8 --> OutputImage
    DecPal4 --> OutputImage
    Dec16 --> OutputImage
    Dec32 --> OutputImage
```

---

## 5. Paket Animasi IFP (`parse_ifp`)

Arsip animasi GTA San Andreas (`anim/ped.ifp`) berukuran puluhan megabyte dan menyimpan ratusan sekuens gerak:
* **Format ANP3**:
  Format modern GTA SA yang mengemas setiap animasi dalam blok empat karakter:
  * `INFO`: Metadata animasi (nama klip, jumlah track tulang, durasi total dalam detik).
  * `CPRN`: Data track terkompresi dengan orientasi quaternion 16-bit.
  * `KFRM`: Data keyframe uncompressed berpresisi tinggi.
* **Format ANPK**:
  Format legacy dari GTA III dan Vice City yang juga didukung secara penuh sebagai fallback kompatibilitas.

### 5.1 Interpolasi Rotasi Slerp & Translasi Lerp
Untuk mengevaluasi pose karakter pada waktu $t$ di antara dua keyframe $A$ dan $B$:
1. **Faktor Waktu Normalisasi**:
   $$\alpha = \frac{t - t_A}{t_B - t_A}$$
2. **Translasi Linear (*Lerp*)**:
   $$\vec{P}(t) = (1.0 - \alpha) \cdot \vec{P}_A + \alpha \cdot \vec{P}_B$$
3. **Rotasi Bola (*Spherical Linear Interpolation / Slerp*)**:
   $$\mathbf{q}(t) = \frac{\sin((1 - \alpha) \theta)}{\sin(\theta)} \mathbf{q}_A + \frac{\sin(\alpha \theta)}{\sin(\theta)} \mathbf{q}_B$$
   dengan $\cos(\theta) = \mathbf{q}_A \cdot \mathbf{q}_B$. Jika $\cos(\theta) < 0$, salah satu quaternion dibalik tandanya untuk menjamin interpolasi mengambil busur terpendek (*shortest geodesic path*).

---

## 6. Contoh Kode Implementasi & Use Cases

### Use Case 1: Mengurai File Model Biner DFF (`parse_dff`)
Contoh membaca file biner DFF dari disk dan mengekstrak jumlah frame dan segitiga geometri:

```cpp
#include "sa/rw.hpp"
#include <fstream>
#include <iostream>

void inspect_dff_file(const std::filesystem::path& dff_path) {
    std::ifstream file(dff_path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) return;

    size_t size = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> buffer(size);
    file.read(reinterpret_cast<char*>(buffer.data()), size);

    // Parse data biner RenderWare Clump
    auto model = sa::parse_dff(buffer);
    if (model) {
        std::cout << "[+] Berhasil mem-parse DFF: " << dff_path.filename().string() << "\n";
        std::cout << "    - Jumlah Geometri: " << model->geometries.size() << "\n";
        std::cout << "    - Jumlah Material: " << model->materials.size() << "\n";
        
        size_t total_triangles = 0;
        for (const auto& geom : model->geometries) {
            total_triangles += geom.triangles.size();
        }
        std::cout << "    - Total Segitiga: " << total_triangles << "\n";
    }
}
```

### Use Case 2: Mendekompresi Seluruh Tekstur dari File TXD (`parse_txd`)
Contoh mengekstrak daftar gambar bitmap RGBA dari kamus tekstur:

```cpp
#include "sa/txd.hpp"
#include <fstream>
#include <iostream>

void extract_txd_textures(const std::filesystem::path& txd_path) {
    std::ifstream file(txd_path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) return;

    size_t size = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> buffer(size);
    file.read(reinterpret_cast<char*>(buffer.data()), size);

    // Dekompresi DXT1/3/5, palet 8-bit, dan 16/32-bit rasters
    auto images = sa::parse_txd(buffer);
    if (images) {
        std::cout << "[+] Berhasil memuat " << images->size() << " tekstur dari TXD: " 
                  << txd_path.filename().string() << "\n";
        for (const auto& img : *images) {
            std::printf("    * %-20s (%4zux%4zu px, %zu bytes RGBA)\n", 
                        img.name.c_str(), img.width, img.height, img.pixels.size());
        }
    }
}
```

### Use Case 3: Memuat Paket Animasi IFP & Menginterpolasi Gerak Tulang
Contoh membaca file animasi `ped.ifp` dan mengevaluasi posisi tulang pada detik ke-1.5:

```cpp
#include "sa/ifp.hpp"
#include <fstream>
#include <iostream>

void sample_ifp_animation(const std::filesystem::path& ifp_path) {
    std::ifstream file(ifp_path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) return;

    size_t size = static_cast<size_t>(file.tellg());
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> buffer(size);
    file.read(reinterpret_cast<char*>(buffer.data()), size);

    // Parse arsip paket ANP3 / ANPK
    auto anim_map = sa::parse_ifp(buffer);
    if (anim_map) {
        auto it = anim_map->find("run_civi");
        if (it != anim_map->end()) {
            const sa::Animation& anim = it->second;
            std::cout << "[+] Klip 'run_civi' durasi: " << anim.duration() << " detik\n";

            // Evaluasi pose tulang pada waktu t = 0.5s menggunakan Slerp
            float sample_time = 0.5f;
            // Setiap bone track menginterpolasi rotasi quaternion dan translasi
        }
    }
}
```

