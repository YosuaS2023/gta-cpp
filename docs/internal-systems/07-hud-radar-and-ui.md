# Dokumentasi Sistem Internal: HUD, Radar Minimap & UI Engine

Dokumentasi teknis mendalam mengenai sistem proyeksi ortografis antarmuka 2D, pemetaan dan streaming 144 tile radar minimap, kalkulasi bar status (Health/Armor), ikon senjata, dan font proporsional pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header HUD: [`include/sa/hud.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/hud.hpp)
* Sumber HUD: [`src/hud.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/hud.cpp)
* Header Font: [`include/sa/hudfont.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/hudfont.hpp)
* Sumber Font: [`src/hudfont.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/hudfont.cpp)

---

## 2. Pipeline Proyeksi Ortografis 2D

Antarmuka HUD dirender pada lintasan akhir (*late render pass*) setelah seluruh geometri dunia 3D selesai digambar:
1. Menyimpan status matriks proyeksi 3D aktif menggunakan `glPushMatrix()`.
2. Memuat proyeksi ortografis layar pixel-sempurna:
   ```cpp
   glMatrixMode(GL_PROJECTION);
   glLoadIdentity();
   glOrtho(0.0, window_width, window_height, 0.0, -1.0, 1.0);
   glMatrixMode(GL_MODELVIEW);
   glLoadIdentity();
   ```
3. Menonaktifkan penulisan buffer kedalaman (`glDepthMask(GL_FALSE)`), menonaktifkan pengujian kedalaman (`glDisable(GL_DEPTH_TEST)`), dan mengaktifkan blending transparansi (`GL_SRC_ALPHA`, `GL_ONE_MINUS_SRC_ALPHA`).

---

## 3. Sistem Radar Minimap 144 Tile

Peta San Andreas berukuran $6000 \times 6000$ meter dibagi menjadi kisi-kisi **12 baris $\times$ 12 kolom = 144 tile** individual (`radar00.txd` hingga `radar143.txd`):

```mermaid
flowchart TD
    PlayerPos["Posisi Karakter (X, Y Dunia)"] --> WorldToTile["Konversi ke Indeks Kisi 12x12\nu = (X + 3000)/6000 * 12\nv = (3000 - Y)/6000 * 12"]
    WorldToTile --> ActiveTiles["Ambil 4 - 9 Tile di Sekitar Pemain"]
    ActiveTiles --> StreamTile["Stream Tekstur dari models/txd/radar*.txd"]
    StreamTile --> DiscMask["Potong Berbentuk Lingkaran (Radar Mask Ring)"]
    DiscMask --> BlipRender["Render Blip Arah Pemain (Arrow) & Arah Utara (North Blip)"]
```

### 3.1 Perhitungan Indeks Tile
Titik sudut barat daya dunia berada di $(-3000, -3000)$ dan timur laut di $(+3000, +3000)$:
$$\text{col} = \left\lfloor \frac{x + 3000}{500} \right\rfloor, \quad \text{row} = \left\lfloor \frac{3000 - y}{500} \right\rfloor$$
$$\text{tile\_id} = \text{row} \times 12 + \text{col}$$
Hanya tile yang berada dalam radius pandang radar lingkar yang dimuat ke dalam memori VRAM GPU, menghemat sumber daya memori secara signifikan.

### 3.2 Rotasi Blip & Penanda Radar
* **Blip Pemain**: Diletakkan di tengah piringan radar, berputar selaras dengan sudut hadap pemain (`player_yaw`).
* **Blip Arah Utara**: Berada di tepi piringan radar pada posisi $(-\sin(\text{yaw}), -\cos(\text{yaw}))$.

---

## 4. Komponen Status HUD

### 4.1 Bar Darah (Health) & Rompi Anti-Peluru (Armor)
* **Warna Autentik GTA SA**:
  * Health Bar: Merah terang $(200, 30, 30)$ dengan latar belakang merah gelap $(100, 15, 15)$.
  * Armor Bar: Putih terang $(200, 200, 200)$ dengan latar belakang abu-abu $(80, 80, 80)$.
* **Bayangan Hitam (*Drop Shadow*)**:
  Seluruh elemen HUD digambar dua kali (pertama warna hitam transparan dengan offset $2\text{ pixel}$ ke kanan-bawah sebagai bayangan, kedua warna isi asli) untuk memastikan keterbacaan di atas latar belakang terang.

### 4.2 Penghitung Uang & Jam Digital
* Angka uang dirender dengan warna hijau khas San Andreas $(54, 104, 44)$ diawali simbol dollar `$`. Format angka diratakan kanan (*right-aligned*).
* Jam digital menampilkan waktu in-game dalam format `HH:MM`.

### 4.3 Ikon Senjata Aktif & Retikel Bidikan
* Ikon senjata aktif dimuat dari file `models/txd/hud.txd` (misal ikon `fist`, `colt45`, `ak47`).
* Saat pemain mengaktifkan mode bidik (*weapon aiming*), retikel silang dibidikkan di tengah layar. Retikel membesar secara dinamis saat menembak sebanding dengan sebaran peluru (*weapon spread*).

---

## 5. Mesin Font Proporsional (`hudfont.cpp`)
Memuat atlas glif karakter dari `models/txd/fonts.txd`. Lebar setiap huruf dikalkulasi secara proporsional (huruf `I` atau `l` membutuhkan ruang horizontal lebih sempit dibandingkan `W` atau `M`), menghasilkan tipografi retro yang identik dengan game aslinya.

---

## 6. Contoh Kode Implementasi & Use Cases

### Use Case 1: Menginisialisasi HUD & Memuat Aset UI Asli
Contoh memuat font dari `fonts.txd` dan ikon senjata dari `hud.txd`:

```cpp
#include "sa/hud.hpp"
#include "sa/world.hpp"
#include "sa/gl.hpp"
#include <iostream>

sa::Hud setup_game_hud(sa::World& world, sa::GlGpu& gpu) {
    // Memuat tekstur radar 144 tile, fonts.txd, dan ikon hud.txd
    sa::Hud hud = sa::Hud::load(world, gpu);
    std::cout << "[+] HUD siap! Tile radar dan font glif berhasil di-cache ke GPU.\n";
    return hud;
}
```

### Use Case 2: Render Lengkap Bar Darah, Armor, Uang & Radar Setiap Frame
Contoh pemanggilan rendering lapisan UI ortografis pada akhir frame loop:

```cpp
void draw_hud_overlay(sa::Hud& hud, sa::GlGpu& gpu, sa::Vec3 player_pos, float player_yaw, 
                      float health, float armor, int money, const sa::Combat& combat, 
                      int screen_w, int screen_h) {
    // Masuk ke mode proyeksi ortografis 2D
    hud.begin_2d(screen_w, screen_h);

    // 1. Gambar piringan radar minimap di pojok kiri-bawah
    float radar_x = 100.0f;
    float radar_y = screen_h - 100.0f;
    float radar_radius = 65.0f;
    hud.draw_radar(player_pos.x, player_pos.y, player_yaw, radar_x, radar_y, radar_radius);

    // 2. Gambar status pemain di pojok kanan-atas
    float hud_x = screen_w - 180.0f;
    float hud_y = 40.0f;
    
    // Bar Health (merah) & Armor (putih)
    hud.draw_bar(hud_x, hud_y + 0.0f, 100.0f, 10.0f, health, sa::Color3{200, 30, 30});
    if (armor > 0.0f) {
        hud.draw_bar(hud_x, hud_y + 16.0f, 100.0f, 10.0f, armor, sa::Color3{200, 200, 200});
    }

    // Teks uang (hijau dengan drop shadow hitam)
    hud.draw_money(screen_w - 40.0f, hud_y + 40.0f, money);

    // Ikon senjata aktif & info peluru
    hud.draw_weapon_slot(screen_w - 80.0f, 35.0f, combat.current_icon(), combat.ammo_text());

    // Kembalikan status matriks proyeksi 3D
    hud.end_2d();
}
```

### Use Case 3: Menggambar Retikel Bidikan Senjata (*Aim Crosshair*)
Contoh merender retikel silang di tengah layar dengan animasi pembesaran saat recoil tembakan:

```cpp
void draw_weapon_crosshair(sa::Hud& hud, int screen_w, int screen_h, float recoil_scale) {
    hud.begin_2d(screen_w, screen_h);

    float cx = screen_w * 0.5f;
    float cy = screen_h * 0.5f;

    // Jarak sebaran 4 garis bidik (membesar saat menembak)
    float gap = 6.0f + recoil_scale * 14.0f;
    float length = 10.0f;

    // Gambar 4 garis silang retikel (Atas, Bawah, Kiri, Kanan)
    hud.draw_line_2d(cx, cy - gap - length, cx, cy - gap, sa::Color4{255, 255, 255, 200});
    hud.draw_line_2d(cx, cy + gap, cx, cy + gap + length, sa::Color4{255, 255, 255, 200});
    hud.draw_line_2d(cx - gap - length, cy, cx - gap, cy, sa::Color4{255, 255, 255, 200});
    hud.draw_line_2d(cx + gap, cy, cx + gap + length, cy, sa::Color4{255, 255, 255, 200});

    hud.end_2d();
}
```

