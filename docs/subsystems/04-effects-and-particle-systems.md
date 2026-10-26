# Dokumentasi Subsistem Terpisah: Visual Effects (FX), Coronas & Dynamic Tire FX

Dokumentasi teknis terpisah mengenai subsistem efek visual 2D (*2D Effects Plugin*), corona cahaya lampu jalan/kendaraan, pembuatan pita jejak ban 3D (*skid marks ribbon*), serta sistem partikel asap ban (*tire smoke*) pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header FX & Coronas: [`include/sa/fx.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/fx.hpp)
* Sumber FX & Coronas: [`src/fx.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/fx.cpp)
* Header Tire FX: [`include/sa/tire_fx.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/tire_fx.hpp)
* Sumber Tire FX: [`src/tire_fx.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/tire_fx.cpp)
* Tekstur Partikel: `models/particle.txd` (tekstur `coronastar`, `waterclear256`, `shad_car`, dll.)

---

## 2. Subsistem 2D Light Coronas (`Fx`)

Corona adalah pendaran cahaya lingkaran berkabut yang dipancarkan oleh lampu jalan, tiang rambu, lampu mercusuar, dan lampu depan/belakang kendaraan.

```mermaid
flowchart LR
    DFF["2D Effect Plugin (0x253F2FC) pada Model DFF"] --> ParsePos["Ekstraksi Koordinat Lampu, Warna RGBA & Tipe Corona"]
    TimeState["Siklus Jam (timecyc.dat) & Status Hujan"] --> ActiveCond{"Jam 18:00 - 06:00 atau Sedang Hujan Lebat?"}
    
    ActiveCond -- Ya --> EnableLight["Nyalakan Lampu Corona"]
    ActiveCond -- Tidak --> DisableLight["Matikan Lampu"]
    
    EnableLight --> BillboardQuad["Orientasikan Quad Billboard Selalu Menghadap Kamera"]
    BillboardQuad --> TexBind["Bind Tekstur particle.txd (coronastar)"]
    TexBind --> AdditiveBlend["Gambar dengan Additive Blending (GL_ONE, GL_ONE)"]
```

### 2.1 Efek Lampu Kendaraan
* **Lampu Utama Depan (*Headlights*)**:
  Menyala saat malam hari atau cuaca berkabut/hujan, memproyeksikan kerucut corona putih lembut ke depan mobil.
* **Lampu Rem (*Brake Lights*)**:
  Memancarkan corona merah terang $(255, 30, 30)$ saat pengemudi menginjak rem atau menarik handbrake.
* **Lampu Mundur (*Reverse Lights*)**:
  Memancarkan corona putih kecil di bagian belakang mobil saat mobil bergerak mundur (gigi 0).

---

## 3. Sistem Jejak Ban 3D Dinamis (*Dynamic Tire Skid Marks*)

Ketika kendaraan bermanuver tajam, meluncur miring (*drifting*), atau melakukan putaran ban di tempat (*burnout*), ban meninggalkan jejak hitam permanen di aspal jalan.

```mermaid
flowchart TD
    WheelState["Status Roda Setiap Substep (car.cpp)"] --> CheckSlip{"Nilai Selip Ban (slip > 0.22)?"}
    CheckSlip -- Tidak --> BreakRibbon["Putus Pita Jejak (ribbon.active = false)"]
    CheckSlip -- Ya --> ContactPoint["Ambil Titik Kontak Roda & Normal Tanah (Ground Normal)"]
    
    ContactPoint --> CalcWidth["Hitung 2 Titik Sudut Quad Menggunakan Vektor Kanan Roda\nP1 = Kontak - Right * HalfWidth + Normal * 0.025m\nP2 = Kontak + Right * HalfWidth + Normal * 0.025m"]
    
    CalcWidth --> AddQuad["Tambahkan ke Segmen Ribbon (SkidPoint)"]
    AddQuad --> FadeTimer["Set Timer Masa Hidup (lifetime = 25.0 Detik)"]
    FadeTimer --> AutoPrune["Jika Melebihi MAX_SKID_POINTS, Hapus Segmen Terlama"]
```

### 3.1 Pencegahan Z-Fighting (`offset = norm * 0.025f`)
Jika pita jejak ban digambar tepat sejajar pada koordinat $Z$ segitiga jalan, kartu grafis akan mengalami artefak kedipan kasar (*Z-fighting* atau perebutan kedalaman buffer). `TireFxSystem` menambahkan offset elevasi sebesar $2.5\text{ cm}$ sepanjang vektor normal lereng tanah:
$$\vec{P}_{\text{offset}} = \vec{P}_{\text{contact}} + \vec{n}_{\text{ground}} \times 0.025$$
Langkah ini menjamin jejak ban selalu tampil jernih dan menempel sempurna mengikuti kontur jalan, tanjakan lereng, maupun gundukan bukit.

### 3.2 Transparansi Proposional Selip
Kepekatan warna hitam jejak ban diskalakan secara dinamis berdasarkan tingkat keparahan selip ban:
$$\text{Alpha} = 0.25 + 0.65 \times \text{clamp}\left(\frac{\text{slip} - 0.22}{0.58}, 0.0, 1.0\right)$$
Selip ringan menghasilkan jejak abu-abu samar, sedangkan pengereman mendadak atau *burnout* menghasilkan jejak hitam legam pekat.

---

## 4. Sistem Partikel Asap Ban (*Tire Smoke Particle Engine*)

Ketika selip ban melampaui batas traksi tinggi (`slip > 0.32`), partikel asap ban dipancarkan secara terus-menerus:
1. **Titik Pancaran (*Spawn Point*)**:
   Tepat di area kontak ban dan jalan dengan sedikit pergeseran acak selebar tapak ban.
2. **Vektor Kecepatan Awal**:
   Dipengaruhi oleh kecepatan putar ban dan gaya angkat termal ke atas (*upward buoyancy*):
   $$\vec{v}_{\text{spawn}} = \begin{pmatrix} v_{x,\text{rand}} \\ v_{y,\text{rand}} \\ 0.5 + 0.9 \cdot \text{rand} \end{pmatrix}$$
3. **Dinamika Partikel per Frame**:
   * **Ekspansi Radius**: Ukuran partikel asap mengembang dari $0.25\text{ meter}$ menjadi $1.2\text{ meter}$ seiring berjalannya waktu.
   * **Peredaman Kecepatan (*Drag*)**: Laju gerak partikel diperlambat secara eksponensial oleh hambatan udara.
   * **Pelemahan Opasitas (*Alpha Fade-Out*)**: Transparansi partikel meredup secara linear hingga lenyap sepenuhnya setelah $1.2\text{ detik}$.

---

## 5. Contoh Kode Implementasi & Use Cases

### Use Case 1: Menginisialisasi Pustaka Efek 2D Coronas dari `particle.txd`
Contoh memuat tekstur bintang corona dan poligon perairan:

```cpp
#include "sa/fx.hpp"
#include "sa/gl.hpp"
#include <iostream>

sa::Fx setup_visual_effects(const std::filesystem::path& gta_root, sa::GlGpu& gpu, 
                            std::vector<sa::WaterPoly> water_polys) {
    // Fx::load memuat tekstur 'coronastar' dan 'waterclear256' dari models/particle.txd
    sa::Fx fx = sa::Fx::load(gta_root, gpu, std::move(water_polys));
    std::cout << "[+] Sistem FX visual dan pendaran corona aktif.\n";
    return fx;
}
```

### Use Case 2: Merekam Jejak Ban Mobil Saat Bermanuver Tajam (*Skid Marks*)
Contoh mengirimkan sampel roda saat mobil tergelincir miring ke dalam sistem pita ribbon:

```cpp
#include "sa/tire_fx.hpp"

void update_tire_tracks(sa::TireFxSystem& tire_fx, uint64_t car_id, int wheel_index,
                        const sa::Vec3& wheel_contact_pt, const sa::Vec3& road_normal, 
                        const sa::Vec3& wheel_right_axis, float wheel_slip, float car_speed, float dt) {
    // Buat track ID unik untuk setiap roda (misal: 4 roda per mobil)
    uint64_t track_id = car_id * 4 + wheel_index;
    float half_tire_width = 0.12f; // Lebar tapak ban 24 cm

    // Jika wheel_slip > 0.22, fungsi ini otomatis:
    // 1. Menghitung dua vertex batas pita kiri dan kanan dengan offset normal 0.025m
    // 2. Memancarkan partikel asap jika wheel_slip > 0.32
    tire_fx.add_wheel_sample(
        track_id, wheel_contact_pt, road_normal, wheel_right_axis,
        half_tire_width, wheel_slip, car_speed, dt
    );
}
```

### Use Case 3: Memperbarui & Merender Efek Ban (Skidmarks & Asap)
Contoh pemanggilan rendering efek jejak ban dan asap billboard pada loop render 3D:

```cpp
void draw_all_tire_effects(sa::TireFxSystem& tire_fx, const sa::Vec3& camera_pos, 
                           const sa::Vec3& ambient_light, float dt) {
    // 1. Integrasikan posisi partikel asap yang mengembang ke atas dan memudarkan skidmarks
    tire_fx.update(dt);

    // 2. Render seluruh pita jejak ban 3D yang menempel di aspal
    tire_fx.render_skidmarks();

    // 3. Render partikel asap ban berorientasi billboard terhadap posisi kamera
    tire_fx.render_particles(camera_pos, ambient_light);
}
```

