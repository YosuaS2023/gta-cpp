# Dokumentasi Sistem Internal: Audio Engine, Mixer & Vehicle Sound System

Dokumentasi teknis mendalam mengenai arsitektur mixer audio perangkat lunak (software PCM mixer), pembacaan arsip audio GTA SA (`PakFiles.dat` & `BankLkup.dat`), sintesis suara mesin dinamis berbasis RPM, dan efek suara posisional 3D pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header Audio Engine: [`include/sa/audio.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/audio.hpp)
* Sumber Audio Engine: [`src/audio.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/audio.cpp)
* Header Konfigurasi Kendaraan: [`include/sa/vehaudio.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/vehaudio.hpp)
* Sumber Konfigurasi Kendaraan: [`src/vehaudio.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/vehaudio.cpp)

---

## 2. Arsitektur Mixer Perangkat Lunak (*Software PCM Mixer*)

`sa-cpp` dirancang tanpa ketergantungan pada pustaka pihak ketiga eksternal seperti FMOD, OpenAL, atau BASS. Engine mengimplementasikan mixer PCM mandiri berbasis API native **Win32 `waveOut`**:

```mermaid
flowchart TD
    subgraph AudioSources [" Sumber Suara Dinamis "]
        RPM["Mesin Kendaraan (Dual-Loop Idle + Rev)"]
        HORN["Klakson & Sirene Polisi"]
        TIRE["Decitan Ban (Tire Screech)"]
        GUN["Tembakan Senjata & Ledakan"]
        STEP["Langkah Kaki (Footsteps)"]
        SYNTH["Synthesizer Prosedural (Fallback)"]
    end

    subgraph MixerCore [" Software Mixer (44.1 kHz, 16-Bit Stereo) "]
        VOICE["Channel Allocator (Suara Sekali Putar)"]
        BEDS["Channel Loops (Suara Berulang / Looping)"]
        PITCH["Resampling & Pitch Shifter (Linear Interpolation)"]
        PAN["3D Spatial Attenuation & Stereo Panning"]
        SUM["Akumulator Buffer Float [-1.0 .. +1.0]"]
        CLAMP["Soft Limiter & Konversi ke Int16"]
    end

    subgraph OutputHardware [" Hardware Output "]
        WIN32["Win32 waveOutWrite (Double Buffering)"]
        DAC["Kartu Suara / Speaker"]
    end

    AudioSources --> VOICE
    AudioSources --> BEDS
    VOICE --> PITCH
    BEDS --> PITCH
    PITCH --> PAN
    PAN --> SUM
    SUM --> CLAMP
    CLAMP --> WIN32
    WIN32 --> DAC
```

### 2.1 Konfigurasi Format Gelombang
* Frekuensi Sampling: $44.100\text{ Hz}$ (`AUDIO_RATE = 44100`).
* Kedalaman Bit: $16\text{-bit Signed PCM}$ (rentang $-32768$ hingga $+32767$).
* Kanal: 2 Kanal (Stereo Kiri & Kanan).
* Buffering: *Double buffering* dengan ukuran buffer $2048$ sampel per blok untuk latensi di bawah $46\text{ ms}$.

---

## 3. Pemuatan Arsip Suara GTA SA (`BankLkup.dat` & `PakFiles.dat`)

GTA San Andreas menyimpan suara dalam file `.pak` terkompresi di direktori `audio/SFX/` (misalnya arsip `GENRL`, `FEET`, `PAIN_A`).
* `audio/CONFIG/BankLkup.dat`: Berisi tabel indeks `BankLookupEntry` dengan format:
  * `pak`: Indeks file paket `.pak`.
  * `offset`: Posisi byte absolut dalam file arsip.
  * `len`: Panjang byte data audio sampel.
* Header suara dianalisis untuk membaca titik awal perulangan (`sound_loop_start`) agar efek suara mesin dapat berputar tanpa jeda (*seamless loop*).

### 3.2 Generator Suara Prosedural (*Synthesizer Fallback*)
Jika direktori instalasi audio game asli tidak ditemukan, fungsi `synth(Sfx)` secara otomatis membangkitkan bentuk gelombang sintetis (*algorithmic procedural waveforms*) menggunakan modulasi frekuensi dan white noise:
* **Tembakan Senjata**: Ledakan *white noise* eksponensial dengan penurunan amplitudo tajam ($0.15\text{ detik}$).
* **Decitan Ban**: Gelombang sinus berfrekuensi tinggi ($800\text{ Hz} - 1200\text{ Hz}$) yang dimodulasi getaran acak.
* **Ledakan**: Osilator gelombang segitiga frekuensi rendah ($45\text{ Hz}$) digabung dengan resonansi gemuruh berdurasi $1.5\text{ detik}$.

---

## 4. Mekanisme Suara Mesin Kendaraan Dinamis

Setiap kendaraan memiliki ID bank audio spesifik yang didefinisikan dalam `vehaudio.cpp` (232 model kendaraan):
1. **Dua Sampel Bersamaan (*Dual-Loop Mixing*)**:
   * Suara putaran rendah (*idle sound*).
   * Suara putaran tinggi (*rev/acceleration sound*).
2. **Kalkulasi Pitch Berbasis RPM & Gigi**:
   Rasio inersia transmisi dari [`src/car.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/car.cpp) digunakan untuk memodulasi laju resampling:
   $$\text{pitch} = \text{base\_pitch} \times (0.75 + 0.95 \times \text{inertia\_ratio})$$
   Kecepatan pembacaan sampel disesuaikan:
   $$\text{step} = \text{pitch} \times \left(\frac{\text{sample\_rate}}{44100}\right)$$
3. **Pencampuran Volume (*Cross-fade Mixing*)**:
   Saat kendaraan melaju kencang, volume *idle loop* meredup secara halus sementara volume *rev loop* meningkat hingga $100\%$.

---

## 5. Spasialisasi 3D & Atenuasi Jarak
Setiap suara di dunia 3D (seperti tabrakan mobil lain, ledakan, atau sirene) diproses dengan parameter spasial:
1. **Atenuasi Jarak Terbalik (*Distance Attenuation*)**:
   $$\text{gain} = \text{clamp}\left(1.0 - \frac{\text{jarak}}{\text{max\_dist}}, 0.0, 1.0\right)^2$$
2. **Stereo Panning**:
   Sudut relatif antara vektor arah kamera $\vec{F}_{\text{cam}}$ dan vektor arah ke sumber suara $\vec{D}$ menentukan distribusi volume kanal kiri dan kanan:
   $$\text{pan} = \vec{D} \cdot \vec{R}_{\text{cam}}$$
   $$\text{vol}_{\text{kiri}} = \text{gain} \times \sqrt{0.5 \times (1.0 - \text{pan})}, \quad \text{vol}_{\text{kanan}} = \text{gain} \times \sqrt{0.5 \times (1.0 + \text{pan})}$$

---

## 6. Contoh Kode Implementasi & Use Cases

### Use Case 1: Menginisialisasi Audio Mixer & Memutar Suara One-Shot (SFX)
Contoh inisialisasi mixer Win32 `waveOut` dan memutar suara tembakan atau decitan ban:

```cpp
#include "sa/audio.hpp"
#include <iostream>

void audio_sfx_example(const std::filesystem::path& gta_root) {
    // Inisialisasi audio engine (memulai thread worker mixer 44.1 kHz)
    auto mixer = std::make_unique<sa::AudioEngine>(gta_root);

    // Memutar suara tembakan shotgun secara langsung
    mixer->play_sfx(sa::Sfx::Shotgun, 1.0f /* volume penuh */);

    // Memutar suara tabrakan mobil (crash)
    mixer->play_sfx(sa::Sfx::Crash, 0.8f);

    std::cout << "[+] Efek suara berhasil dikirim ke antrean mixer hardware Win32.\n";
}
```

### Use Case 2: Modulasi Suara Mesin Mobil Dinamis Berdasarkan RPM
Contoh memperbarui pitch dan rasio pencampuran suara putaran mesin mobil pengemudi per frame:

```cpp
void update_vehicle_engine_audio(sa::AudioEngine& audio, const sa::Car& car) {
    // Ambil konfigurasi audio model mobil (misal: ID 411 = Infernus)
    int32_t model_id = 411;
    
    // Inersia transmisi (0.0 = idle santai, 1.0 = putaran gigi maksimal)
    float inertia = car.engine_inertia_val; 
    float speed_ratio = std::clamp(std::abs(car.speed) / 45.0f, 0.0f, 1.0f);

    // Update parameter loop mesin: idle vs rev mixing
    audio.update_player_car_engine(model_id, inertia, speed_ratio);

    // Jika ban belakang sedang spinning / drifting, putar suara decitan ban
    if (car.tyre_state == sa::TyreState::Skidding || car.tyre_state == sa::TyreState::Spinning) {
        audio.set_tire_screech(true, 0.75f /* volume decitan */);
    } else {
        audio.set_tire_screech(false, 0.0f);
    }
}
```

### Use Case 3: Memutar Suara Sirene / Ledakan dengan Spasialisasi 3D
Contoh memutar suara ledakan pada posisi dunia tertentu dengan memperhitungkan jarak dan arah hadap kamera pemain:

```cpp
void play_3d_explosion_sound(sa::AudioEngine& audio, sa::Vec3 explosion_pos, 
                             sa::Vec3 camera_pos, sa::Vec3 camera_forward, sa::Vec3 camera_right) {
    sa::Vec3 delta = explosion_pos - camera_pos;
    float dist = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    float max_audible_dist = 120.0f; // Terdengar hingga 120 meter

    if (dist < max_audible_dist) {
        // Normalisasi arah
        sa::Vec3 dir = delta / dist;

        // Hitung panning stereo (-1.0 = kiri penuh, +1.0 = kanan penuh)
        float pan = dir.x * camera_right.x + dir.y * camera_right.y + dir.z * camera_right.z;

        // Hitung atenuasi kuadratik
        float gain = std::pow(1.0f - (dist / max_audible_dist), 2.0f);

        audio.play_3d_sfx(sa::Sfx::Explosion, gain, pan);
    }
}
```

