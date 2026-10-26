# Dokumentasi Sistem Internal: Environment, TimeCycle, Weather & Water Engine

Dokumentasi teknis mendalam mengenai siklus pencahayaan 24 jam (`timecyc.dat`), interpolasi cuaca regional, serta simulasi permukaan dan kedalaman air (`water.dat`) pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header TimeCycle: [`include/sa/timecyc.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/timecyc.hpp)
* Sumber TimeCycle: [`src/timecyc.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/timecyc.cpp)
* Header Cuaca: [`include/sa/weather.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/weather.hpp)
* Sumber Cuaca: [`src/weather.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/weather.cpp)
* Header Air: [`include/sa/water.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/water.hpp)
* Sumber Air: [`src/water.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/water.cpp)

---

## 2. Sistem Pencahayaan Siklus 24 Jam (`timecyc.dat`)

`sa-cpp` membaca langsung basis data pencahayaan atmosfer dari `data/timecyc.dat`. File ini memuat matriks pencahayaan untuk setiap jam ($00:00$ hingga $23:00$) pada berbagai tipe cuaca.

```mermaid
flowchart LR
    TimeHour["Waktu Game (0.0 .. 24.0 Jam)"] --> Spline["Interpolasi Linear Antar Dua Jam (h & h+1)"]
    WeatherState["Status Cuaca Aktif & Target"] --> BlendWeather["Cross-Fade Antara 2 Preset Cuaca"]
    Spline --> BlendWeather
    BlendWeather --> OutLight["Parameter Pencahayaan Aktif"]
    
    OutLight --> SkyGrad["Warna Langit Atas & Bawah (Sky Dome Gradient)"]
    OutLight --> SunVec["Vektor & Warna Matahari / Bulan (Directional Light)"]
    OutLight --> AmbCol["Warna Cahaya Ambient Dunia"]
    OutLight --> FogPar["Jarak & Warna Kabut Atmosfer (Fog Start / End)"]
    OutLight --> WatPar["Warna & Transparansi Air"]
```

### 2.1 Interpolasi Waktu Nyata
Jika waktu berada di $14:30$, bobot interpolasi $\alpha = 0.5$ dihitung antara entri jam $14:00$ dan jam $15:00$:
$$\vec{C}_{\text{aktif}} = (1.0 - \alpha) \cdot \vec{C}_{14} + \alpha \cdot \vec{C}_{15}$$
Seluruh parameter pencahayaan OpenGL (posisi matahari `GL_LIGHT0`, warna kabut `GL_FOG_COLOR`, jarak `GL_FOG_START` / `GL_FOG_END`) diperbarui secara otomatis.

---

## 3. Sistem Cuaca & Deteksi Regional (`WeatherSystem`)

GTA San Andreas memiliki atmosfer yang berbeda di setiap kota dan wilayah. `weather.cpp` memantau koordinat posisi pemain $(x, y)$ untuk memicu pergantian cuaca regional otomatis:

| Wilayah | Rentang Koordinat | Karakteristik Cuaca Default |
| :--- | :--- | :--- |
| **Los Santos** | $x \in [0, 3000], y \in [-3000, 0]$ | Panas terik berpolusi (*Sunny / Smoggy LA*) |
| **San Fierro** | $x \in [-3000, 0], y \in [-1000, 2000]$ | Lembab, hujan badai, dan berkabut tebal (*Foggy SF*) |
| **Las Venturas** | $x \in [0, 3000], y \in [0, 3000]$ | Terik cerah padang pasir neon (*Sunny Vegas*) |
| **Gurun Bone County** | $x \in [-2000, 500], y \in [500, 3000]$ | Badai pasir gurun pasir (*Sandstorm Desert*) |
| **Gunung Mt. Chiliad**| $x \in [-3000, -1000], y \in [-3000, -1000]$ | Hawa dingin mendung berawan tebal (*Cloudy Countryside*) |

---

## 4. Simulasi Air & Poligon Perairan (`water.dat`)

### 4.1 Parser Mesh Air (`WaterPoly`)
File `data/water.dat` mendefinisikan poligon perairan (lautan terbuka, teluk San Fierro, kanal Los Santos, sungai pedesaan, dan kolam renang). Poligon dapat berbentuk segitiga ($3\text{ vertex}$) atau segi empat ($4\text{ vertex}$) dengan elevasi dasar $Z$.

### 4.2 Persamaan Gelombang Dinamis
Ketinggian permukaan air pada titik $(x, y)$ pada waktu $t$ dihitung menggunakan superposisi gelombang sinus ganda:
$$Z_{\text{water}}(x, y, t) = Z_{\text{base}} + A_1 \sin\left(k_1 x + \omega_1 t\right) + A_2 \cos\left(k_2 y + \omega_2 t\right)$$
dengan amplitudo laut lepas $A_1 \approx 0.25\text{ m}$ dan frekuensi lembut untuk menghasilkan ayunan realistis.

### 4.3 Interaksi Karakter & Kendaraan di Air
* **Deteksi Renang CJ**:
  Jika $Z_{\text{kaki}} \le Z_{\text{water}}$ dan $Z_{\text{kepala}} > Z_{\text{water}}$, karakter beralih ke status renang di permukaan air (`swimming = true`). Ketinggian badan CJ diikat ke $Z_{\text{water}}$ dengan gerakan mendayung (`swim_breast` / `swim_tread`).
* **Menyelam ke Bawah Air**:
  Jika $Z_{\text{kepala}} \le Z_{\text{water}}$, efek kabut air diaktifkan, dan animasi menyelam (`swim_dive_under`) dipicu.
* **Tenggelamnya Kendaraan**:
  Jika ketinggian air melebihi lantai kabin mobil, mesin kendaraan mati seketika (*engine stall*), dan pemain dipaksa keluar.

---

## 5. Contoh Kode Implementasi & Use Cases

### Use Case 1: Mengatur Waktu 24 Jam & Mengambil Nilai Pencahayaan TimeCycle
Contoh memajukan waktu in-game dan mengaplikasikan warna cahaya matahari serta kabut ke OpenGL:

```cpp
#include "sa/timecyc.hpp"
#include <windows.h>
#include <GL/gl.h>

void apply_time_of_day(const sa::TimeCycle& timecyc, float game_hour, int weather_id) {
    // Ambil parameter pencahayaan terinterpolasi pada jam dan cuaca tertentu
    sa::TimeCycleEntry light = timecyc.get_interpolated(game_hour, weather_id);

    // Terapkan warna ambient ke OpenGL
    GLfloat ambient_color[] = { light.amb_r / 255.0f, light.amb_g / 255.0f, light.amb_b / 255.0f, 1.0f };
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient_color);

    // Terapkan arah dan warna sinar matahari (directional light GL_LIGHT0)
    GLfloat sun_dir[] = { light.sun_dir_x, light.sun_dir_y, light.sun_dir_z, 0.0f };
    GLfloat sun_col[] = { light.dir_r / 255.0f, light.dir_g / 255.0f, light.dir_b / 255.0f, 1.0f };
    glLightfv(GL_LIGHT0, GL_POSITION, sun_dir);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, sun_col);

    // Terapkan kabut atmosfer
    GLfloat fog_col[] = { light.fog_r / 255.0f, light.fog_g / 255.0f, light.fog_b / 255.0f, 1.0f };
    glFogfv(GL_FOG_COLOR, fog_col);
    glFogf(GL_FOG_START, light.fog_start);
    glFogf(GL_FOG_END, light.fog_end);
}
```

### Use Case 2: Deteksi Cuaca Regional Otomatis & Transisi Hujan
Contoh mengubah cuaca secara halus saat pemain bepergian dari Los Santos ke San Fierro:

```cpp
#include "sa/weather.hpp"
#include <iostream>

void update_weather_by_position(sa::WeatherSystem& weather, sa::Vec3 player_pos, float dt) {
    // Deteksi wilayah regional berdasarkan koordinat X, Y
    sa::WeatherType region_weather = weather.region_weather_at(player_pos.x, player_pos.y);

    // Transisikan cuaca aktif ke cuaca regional secara bertahap
    weather.set_target_weather(region_weather, 10.0f /* durasi transisi 10 detik */);
    weather.update(dt);

    if (weather.is_raining()) {
        std::printf("[*] Hujan turun dengan intensitas: %.2f | Kecepatan angin: %.1f m/s\n",
                    weather.rain_intensity(), weather.wind_speed());
    }
}
```

### Use Case 3: Kueri Ketinggian Air & Deteksi Status Karakter Berenang
Contoh mengecek apakah posisi pemain bersentuhan dengan permukaan air laut/kolam renang:

```cpp
#include "sa/water.hpp"

void check_player_water_interaction(const sa::WaterSystem& water, sa::Vec3 player_feet, 
                                    float player_height, float total_time, bool& is_swimming, bool& is_underwater) {
    // Dapatkan ketinggian air bergelombang pada posisi X, Y
    auto water_z = water.get_water_height_at(player_feet.x, player_feet.y, total_time);
    
    if (water_z.has_value()) {
        float water_surface = *water_z;
        float player_head = player_feet.z + player_height;

        if (player_feet.z <= water_surface && player_head > water_surface) {
            is_swimming = true;
            is_underwater = false;
        } else if (player_head <= water_surface) {
            is_swimming = true;
            is_underwater = true; // Karakter menyelam di bawah air
        } else {
            is_swimming = false;
            is_underwater = false;
        }
    } else {
        is_swimming = false;
        is_underwater = false;
    }
}
```

