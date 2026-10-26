# Dokumentasi Subsistem Terpisah: Rendering Pipeline (Native OpenGL 1.1)

Dokumentasi teknis terpisah mengenai subsistem grafis, arsitektur OpenGL tanpa dependensi (*zero third-party dependency*), kompilasi display list, algoritma pencegahan *alpha bleeding*, generasi mipmap perangkat lunak, serta tata pencahayaan dan kabut atmosfer pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header OpenGL: [`include/sa/gl.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/gl.hpp)
* Sumber OpenGL: [`src/gl.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/gl.cpp)
* Integrasi Windowing: [`src/viewer.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/viewer.cpp)

---

## 2. Arsitektur & Filosofi Desain

Modul grafis `sa-cpp` dirancang dengan prinsip **ketergantungan nol (*zero-dependency*)**:
* Hanya menautkan pustaka sistem operasi native bawaan Windows (`opengl32.lib`, `gdi32.lib`, `user32.lib`).
* Tidak menggunakan pembungkus berat seperti GLAD, GLEW, SDL, GLFW, atau bgfx.
* Seluruh operasi rendering beroperasi pada basis fitur standar OpenGL 1.1 yang dijamin didukung secara native oleh 100% kartu grafis (Intel HD Graphics terintegrasi, AMD Radeon, NVIDIA GeForce, hingga lingkungan virtualisasi VM).
* Kode dirancang dengan pemisahan yang bersih sehingga seluruh pemanggilan `GlGpu` dapat diganti secara langsung dengan backend **Vulkan / DirectX 12** di masa mendatang.

---

## 3. Kompilasi & Manajemen Display List (`GlGpu`)

Peta San Andreas memiliki puluhan ribu objek berulang (tiang lampu, pohon, rambu lalu lintas, trotoar, bangunan). Mengirimkan array vertex dari CPU ke GPU (*immediate mode* atau pointer client) setiap frame akan membebani bandwidth bus PCI-Express dan memperlambat CPU secara drastis.

```mermaid
flowchart TD
    DFF["Model RenderWare DFF (Geometri & Material)"] --> ParseMesh["Ekstraksi List Segitiga & Koordinat UV"]
    ParseMesh --> GlCompile["GlGpu::compile (glGenLists & glNewList)"]
    
    subgraph GPU_VRAM [" Memori Driver GPU / VRAM "]
        ListID["Display List Terkompilasi\n(Vertex, Normal, UV & Material State)"]
    end
    
    GlCompile --> ListID
    
    StreamDraw["Loop Rendering Dunia (Setiap Frame)"] --> CallList["glCallList(display_list_id)"]
    ListID --> CallList
    CallList --> Framebuffer["Output Framebuffer (Zero Driver Overhead)"]
```

### 3.1 Manfaat Teknis Display List
* Data geometri disimpan di memori driver kartu grafis.
* Pemanggilan satu fungsi `glCallList` mengeksekusi penggambaran seluruh poligon satu objek tanpa overhead transfer data CPU-ke-GPU.

---

## 4. Algoritma Pencegahan Alpha Bleeding (`bleed_texture`)

### 4.1 Permasalahan Halo Hitam (*Dark Edge Artifacts*)
Pada tekstur dedaunan pohon, pagar kawat, dan decal GTA SA, piksel transparan di sekeliling daun sering kali bernilai hitam murni $(R=0, G=0, B=0, A=0)$. Ketika GPU melakukan *bilinear filtering* atau men-generate *mipmap*:
$$\text{Color}_{\text{filtered}} = \frac{\text{Color}_{\text{daun}} + \text{Color}_{\text{hitam\_transparan}}}{2}$$
Piksel tepi daun menjadi gelap kehitaman, menciptakan artefak garis hitam yang sangat mengganggu di sekitar tanaman dan pohon (*dark bleeding*).

### 4.2 Solusi Propagasi Warna Iteratif
Fungsi `bleed_texture` di [`src/gl.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/gl.cpp) memecahkan masalah ini dengan merambatkan warna piksel opak ke piksel transparan tetangganya sebelum mipmap digenerate:

```mermaid
flowchart LR
    Scan["1. Pindai Piksel Opak\n(Alpha >= 128 = Valid)"] --> Iter["2. Iterasi 16-Pass Propagasi 4-Arah\n(Atas, Bawah, Kiri, Kanan)"]
    Iter --> Fill["3. Salin Rata-rata RGB Piksel Valid ke Piksel Transparan"]
    Fill --> GenMip["4. Bangkitkan Mipmap dengan Nilai RGB Terisi Murni"]
    GenMip --> CleanEdge["Hasil: Tepi Dedaunan Rapi Bersih Tanpa Garis Hitam"]
```

---

## 5. Pembangkitan Mipmap Perangkat Lunak (`generate_mips`)

Karena dependensi `gluBuild2DMipmaps` dihindari untuk kemandirian penuh, `sa-cpp` menyertakan generator mipmap perangkat lunak:
1. Setiap level turunan dihitung dengan resolusi separuh dari level sebelumnya:
   $$W_{n+1} = \max(1, \lfloor W_n / 2 \rfloor), \quad H_{n+1} = \max(1, \lfloor H_n / 2 \rfloor)$$
2. Perhitungan warna menggunakan pembobotan alpha (*alpha-weighted downsampling*) agar detail piksel semi-transparan tidak hilang:
   $$\text{RGB}_{\text{sub}} = \frac{\sum_{i=0}^3 \text{RGB}_i \times A_i}{\max(1, \sum_{i=0}^3 A_i)}, \quad A_{\text{sub}} = \frac{\sum_{i=0}^3 A_i}{4}$$
3. Mipmap diunggah ke kartu grafis menggunakan `glTexImage2D(GL_TEXTURE_2D, level, ...)`.

---

## 6. Model Pencahayaan & Kabut Atmosfer

* **Directional Sunlight / Moonlight (`GL_LIGHT0`)**:
  Vektor posisi cahaya matahari/bulan dan warnanya diumpankan secara dinamis dari sistem [`timecyc.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/timecyc.cpp).
* **Two-Sided Lighting**:
  Mengaktifkan `GL_LIGHT_MODEL_TWO_SIDE` untuk memastikan dedaunan pohon dan vegetasi dua dimensi tetap menerima cahaya dari kedua sisi bidang.
* **Kabut Atmosfer (`GL_EXP2` / `GL_LINEAR`)**:
  Jarak kabut (`GL_FOG_START`, `GL_FOG_END`) dan warna kabut disesuaikan secara dinamis dengan siklus waktu dan cuaca saat ini untuk menciptakan kedalaman jarak pandang atmosferik.

---

## 7. Contoh Kode Implementasi & Use Cases

### Use Case 1: Mengunggah Tekstur Bitmap dengan Mipmapping Perangkat Lunak
Contoh mengunggah tekstur daun/pagar transparan dengan filter `bleed_texture` untuk mencegah garis tepi hitam:

```cpp
#include "sa/gl.hpp"
#include <iostream>

uint32_t upload_vegetation_texture(sa::GlGpu& gpu, size_t width, size_t height, const std::vector<uint8_t>& rgba_pixels) {
    sa::Image img;
    img.name = "tree_leaf";
    img.width = width;
    img.height = height;
    img.pixels = rgba_pixels; // Format 32-bit RGBA

    // gpu.texture() secara otomatis mengeksekusi:
    // 1. bleed_texture(w, h, data) untuk propagasi warna ke alpha=0
    // 2. generate_mips(...) untuk membangun rantai piramida mipmap
    // 3. glGenTextures & glTexImage2D untuk setiap level mipmap
    uint32_t tex_id = gpu.texture(img);

    std::cout << "[+] Tekstur '" << img.name << "' berhasil di-upload ke VRAM. OpenGL TexID: " << tex_id << "\n";
    return tex_id;
}
```

### Use Case 2: Mengompilasi Model DFF Menjadi GPU Display List
Contoh mengompilasi poligon mesh 3D menjadi Display List perangkat keras kartu grafis:

```cpp
#include "sa/gl.hpp"
#include "sa/rw.hpp"

uint32_t compile_model_display_list(sa::GlGpu& gpu, const sa::Model& dff_model, 
                                    const std::unordered_map<std::string, uint32_t>& texture_map) {
    // Fungsi resolver tekstur: menghubungkan nama tekstur pada material DFF ke ID OpenGL
    auto tex_resolver = [&](const std::string& name) -> uint32_t {
        auto it = texture_map.find(name);
        return (it != texture_map.end()) ? it->second : 0;
    };

    // GlGpu::compile mengeksekusi glGenLists, glNewList(list_id, GL_COMPILE),
    // mengiterasi seluruh material dan poligon segitiga, lalu menutup dengan glEndList()
    uint32_t list_id = gpu.compile(dff_model, tex_resolver);
    return list_id;
}
```

### Use Case 3: Merender Objek Terkompilasi dengan Transformasi Matriks 4x4
Contoh loop rendering instansi objek dunia dengan biaya transfer bus nol:

```cpp
void render_world_object(uint32_t display_list_id, const sa::Mat4& placement_matrix) {
    if (display_list_id == 0) return;

    glPushMatrix();
    // Terapkan matriks transformasi posisi dan rotasi objek dunia (Column-Major)
    glMultMatrixf(placement_matrix.m);

    // Panggil display list GPU (tidak ada transfer vertex CPU-GPU)
    glCallList(display_list_id);

    glPopMatrix();
}
```

