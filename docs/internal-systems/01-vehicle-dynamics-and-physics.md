# Dokumentasi Sistem Internal: Vehicle Dynamics & Physics Engine

Dokumentasi teknis mendalam mengenai implementasi dinamika kendaraan, simulasi suspensi multi-link, friksi 4-roda (*4-wheel slip physics*), transmisi gearbox, dan resolusi benturan bodi pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header: [`include/sa/car.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/car.hpp)
* Sumber: [`src/car.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/car.cpp)
* Suspensi: [`include/sa/suspension.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/suspension.hpp) & [`src/suspension.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/suspension.cpp)
* Data Handling: [`include/sa/vehdata.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/vehdata.hpp) & [`src/vehdata.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/vehdata.cpp)

---

## 2. Struktur Data Utama

### 2.1 `CarHandling` (`vehdata.hpp`)
Mewakili satu baris konfigurasi autentik dari `data/handling.cfg` GTA San Andreas:
* `mass` & `turn_mass`: Massa translasi (kg) dan momen inersia rotasi.
* `drag`: Koefisien hambatan aerodinamis (*drag coefficient*).
* `centre_of_mass`: Offset titik berat kendaraan $(x, y, z)$.
* `engine_acceleration`, `engine_inertia`, `max_velocity`: Karakteristik mesin dan batas kecepatan.
* `drive_type`: `'F'` (Front-Wheel Drive), `'R'` (Rear-Wheel Drive), `'4'` (All-Wheel Drive).
* `brake_deceleration`, `brake_bias`: Kekuatan rem dan distribusi gaya depan/belakang.
* `steering_lock`: Sudut kemudi maksimum (derajat).
* `suspension_force`, `suspension_damping`, `suspension_high_spd_damping`, `suspension_upper_limit`, `suspension_lower_limit`, `suspension_bias`: Parameter pegas dan peredam kejut.

### 2.2 `TyreState` (`car.hpp`)
Status cengkeraman setiap roda:
```cpp
enum class TyreState {
    Normal,   // Roda berputar selaras dengan laju kendaraan (cengkeraman statis)
    Spinning, // Roda kehilangan traksi akibat torsi berlebih (burnout / wheelspin)
    Skidding, // Roda selip ke samping (drifting / oversteer)
    Fixed     // Roda terkunci akibat pengereman penuh / handbrake
};
```

### 2.3 `VehicleDynamics` (`car.hpp`)
Menyimpan status dinamis fisik sasis dan 4 roda per frame:
* `heave`, `heave_velocity`: Translasi vertikal sasis akibat beban pegas.
* `pitch_velocity`, `roll_velocity`: Kecepatan sudut oleng (*pitch*) dan guling (*roll*).
* `wheel_offset[4]`, `wheel_contact[4]`, `wheel_compression[4]`: Kompresi dan kontak permukaan jalan.
* `wheel_speed[4]`, `wheel_force[4]`: Laju putar angular dan vektor gaya kontak $(F_{\text{along}}, F_{\text{side}})$.
* `support_spheres`: Titik kontak bodi untuk mencegah kendaraan tembus atau tersangkut di tanjakan/curb.

---

## 3. Alur Komputasi Fisika Kendaraan (`Car::step` & `Car::drive_step`)

Eksekusi fisika kendaraan dijalankan menggunakan metode **substepping** adaptif untuk menjamin stabilitas numerik pada kecepatan tinggi tanpa penurunan frame rate:

```mermaid
flowchart TD
    A["Input Pemain\n(Gas, Rem, Steer, Handbrake)"] --> B["Hitung Batas Laju Aerodinamis\n(stock_speed_limits)"]
    B --> C["Transmisi Otomatis\n(Gearing & Torque Multiplier)"]
    C --> D["Multi-Substepping Fisika\n(dt_step = clamp(dt, 0.005s .. 0.02s))"]
    subgraph Substep [" Loop Per-Substep "]
        D1["Raycast Suspensi 4 Roda ke Permukaan Dunia"] --> D2["Hitung Kompresi Pegas & Damping\n(suspension_step)"]
        D2 --> D3["Kalkulasi Traksi & Gaya Impuls Roda\n(wheel_impulse)"]
        D3 --> D4["Integrasi Momen Putar Kendaraan\n(wheel_turn_impulse)"]
        D4 --> D5["Integrasi Kecepatan Translasi & Rotasi"]
        D5 --> D6["Resolusi Bodi & Tanjakan Jalan\n(resolve_map_body)"]
    end
    D --> Substep
    Substep --> E["Update Rotasi Roda & Efek Asap/Skidmark\n(animate_wheels & TireFxSystem)"]
```

---

## 4. Algoritma & Formula Matematika Penting

### 4.1 Hambatan Udara & Batas Laju (`stock_speed_limits`)
Batas kecepatan realistis dihitung dengan menyeimbangkan akselerasi mesin terhadap drag aerodinamis:
$$\text{loss} = \begin{cases} \frac{v^2 \cdot (\text{drag} \cdot 0.5)}{1000}, & \text{jika } \text{drag} \ge 0.01 \\ \frac{v^3 \cdot \text{drag}}{1.0 + v^2 \cdot \text{drag}}, & \text{jika } \text{drag} < 0.01 \end{cases}$$
Iterasi numerik mencari nilai kecepatan terminal $v$ di mana $\text{loss} \le \text{limit}$.

### 4.2 Pemilihan Gigi Transmisi Otomatis (`transmission_select_gear`)
Transmisi otomatis GTA SA membagi rentang kecepatan maksimum $v_{\max}$ ke dalam jumlah rasio gigi (`gears` 1..6):
* Kecepatan maksimum per gigi $g$:
  $$v_{\text{gear}}(g) = g \cdot \frac{v_{\max} - \frac{1}{2} \cdot \frac{v_{\max}}{\text{gears}}}{\text{gears}} + \frac{1}{2} \cdot \frac{v_{\max}}{\text{gears}}$$
* Ambang batas ganti gigi naik (*upshift*):
  $$v_{\text{up}} = v_{\text{prev}} + 0.6667 \cdot (v_{\text{curr}} - v_{\text{prev}})$$
* Ambang batas ganti gigi turun (*downshift*):
  $$v_{\text{down}} = v_{\text{earlier}} + 0.42 \cdot (v_{\text{prev}} - v_{\text{earlier}})$$
* Pengali Torsi Mesin per Gigi:
  $$\text{TorqueMultiplier} = 1.0 + \text{boost} \cdot \left(1.0 - \frac{g - 1}{\text{gears} - 1}\right)^2$$
  Gigi 1 memberikan dorongan torsi tertinggi hingga $4\times - 6\times$ untuk akselerasi awal.

### 4.3 Gaya Impuls Roda & Lingkaran Friksi (`wheel_impulse`)
Menghitung gaya longitudinal ($F_{\text{along}}$) dan lateral ($F_{\text{side}}$) berdasarkan elips cengkeraman (*traction circle*):
1. **Adhesi Permukaan**:
   $$\text{grip} = \text{adhesion} \cdot \text{surface\_friction}$$
   Bila ban sedang selip (`TyreState != Normal`), grip dikalikan dengan faktor reduksi traksi `traction_loss` ($0.75 - 0.85$).
2. **Kebutuhan Traksi Total**:
   $$\text{demand} = \sqrt{F_{\text{along}}^2 + F_{\text{side}}^2}$$
3. **Penyekalaan Vektor (Saturasi)**:
   Jika $\text{demand} > \text{grip}$, maka roda tergelincir:
   $$F_{\text{along}} \leftarrow F_{\text{along}} \cdot \frac{\text{grip}}{\text{demand}}, \quad F_{\text{side}} \leftarrow F_{\text{side}} \cdot \frac{\text{grip}}{\text{demand}}$$
   Status ban beralih ke `TyreState::Spinning` (jika gas penuh) atau `TyreState::Skidding` (jika kehilangan gaya lateral).

### 4.4 Suspensi Pegas-Peredam Semi-Implisit (`suspension_step`)
Sistem suspensi 4 roda menghitung kompresi $c_i \in [0.0, 1.0]$ pada lengan kontak roda $\vec{r}_i$:
$$\Delta v_i = \frac{k_{\text{spring}} \cdot c_i - d_{\text{damping}} \cdot (\vec{v}_{\text{contact}} \cdot \vec{n}_i)}{1.0 + d_{\text{damping}} \cdot \Delta t}$$
Perubahan kecepatan linier dan sudut bodi diterapkan seketika:
$$\vec{v} \leftarrow \vec{v} + \vec{n}_i \cdot \Delta v_i$$
$$\vec{\omega} \leftarrow \vec{\omega} + (\vec{r}_i \times \vec{n}_i) \cdot \left(\frac{m_{\text{mass}}}{I_{\text{turn\_mass}}}\right) \cdot \Delta v_i$$

### 4.5 Resolusi Benturan Bodi & Tanjakan Jalan (`resolve_map_body`)
Agar mobil tidak terjepit di tepi jalan (*curb*) atau tanjakan jembatan yang curam:
* Menggunakan *Support Spheres* yang diposisikan di 4 sudut bemper dan lantai bawah sasis.
* Dilakukan *sphere push-out* terhadap mesh kolisi dunia.
* Jika titik kontak mendeteksi lereng tanjakan, vektor dorong diproyeksikan sepanjang bidang lereng sehingga mobil terangkat mulus alih-alih kehilangan kecepatan secara mendadak.

---

## 5. Hubungan dengan Sistem Lain
* **Input / Driver**: Mengalir dari [`src/viewer.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/viewer.cpp) saat pemain mengendalikan mobil.
* **Audio Kendaraan**: Membaca rasio inersia dan RPM dari `transmission_inertia_ratio` untuk memodulasi nada suara mesin di [`src/audio.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/audio.cpp).
* **Partikel & Skid Mark**: Roda dengan status `Spinning` atau `Skidding` mengirim sinyal ke [`src/tire_fx.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/tire_fx.cpp) untuk meninggalkan bekas ban di aspal dan mengepulkan asap.

---

## 6. Contoh Kode Implementasi & Use Cases

### Use Case 1: Men-spawn Kendaraan Baru ke Dunia 3D
Contoh memuat dan menempatkan mobil *Infernus* di koordinat Grove Street dengan warna kustom (Merah & Hitam):

```cpp
#include "sa/car.hpp"
#include "sa/world.hpp"
#include "sa/gl.hpp"

void spawn_infernus_example(sa::World& world, sa::GlGpu& gpu, sa::VehicleManager& vm) {
    // Koordinat cul-de-sac Grove Street
    sa::Vec3 spawn_pos{2491.0f, -1669.0f, 13.5f};
    float spawn_yaw = 0.0f; // Menghadap ke barat

    // Warna: 3 = Torini Red, 0 = Gloss Black dari carcols.dat
    int color_primary = 3;
    int color_secondary = 0;

    auto car_idx = vm.spawn(world, gpu, "infernus", spawn_pos, spawn_yaw, color_primary, color_secondary);
    if (car_idx.has_value()) {
        sa::Car& my_car = vm.cars[*car_idx];
        my_car.health = 1000.0f; // Darah penuh
        std::printf("[+] Infernus berhasil di-spawn! ID: %zu, Massa: %.1f kg\n", 
                    *car_idx, my_car.handling.mass);
    } else {
        std::printf("[-] Gagal men-spawn mobil: model infernus tidak ditemukan.\n");
    }
}
```

### Use Case 2: Loop Pembaruan Fisika Kendaraan (Throttle, Steer & Drift)
Contoh pemanggilan step fisika pada setiap frame saat pemain mengemudikan mobil:

```cpp
void update_player_driving(sa::Car& car, const sa::Phys& phys, const sa::World& world, 
                           sa::TireFxSystem& tire_fx, float dt) {
    // Baca input kontroler / keyboard
    float throttle = 0.0f;
    if (GetAsyncKeyState('W') & 0x8000) throttle += 1.0f; // Gas maju
    if (GetAsyncKeyState('S') & 0x8000) throttle -= 1.0f; // Rem / Mundur

    float steer_input = 0.0f;
    if (GetAsyncKeyState('A') & 0x8000) steer_input += 1.0f; // Belok kiri
    if (GetAsyncKeyState('D') & 0x8000) steer_input -= 1.0f; // Belok kanan

    bool handbrake = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;

    // Eksekusi simulasi fisika 4 roda & suspensi dengan substepping
    car.step(phys, world, throttle, steer_input, handbrake, dt, &tire_fx);

    // Perbarui status lampu depan jika malam hari (jam 20:00)
    car.update_lights(20.0f, 0.0f, throttle, handbrake, dt);

    // Cetak telemetri kecepatan (km/jam) dan gigi aktif
    float speed_kmh = car.speed * 3.6f;
    std::printf("Speed: %5.1f km/h | Gear: %u | RPM Inertia: %.2f\n", 
                speed_kmh, car.current_gear, car.dynamics.heave);
}
```

### Use Case 3: Memeriksa Status Roda & Mendeteksi Kondisi Drifting
Contoh bagaimana engine mendeteksi kapan kendaraan mengalami *oversteer/drift* atau *wheelspin* untuk memicu efek getaran stik (rumble) atau pencapaian game:

```cpp
bool is_car_drifting(const sa::Car& car) {
    // Roda belakang adalah indeks 2 (belakang kiri) dan 3 (belakang kanan)
    bool rear_skid = (car.dynamics.wheel_state[2] == sa::TyreState::Skidding || 
                      car.dynamics.wheel_state[3] == sa::TyreState::Skidding);
    
    // Kecepatan lateral mobil signifikan
    bool high_lateral = std::abs(car.lateral_speed) > 3.5f;

    return rear_skid && high_lateral && (car.speed > 8.0f);
}
```

