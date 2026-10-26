# 09. Sistem Animasi Masuk/Keluar Kendaraan & Dinamika Pintu Mobil (Vehicle Entry/Exit & Door Dynamics)

Dokumen ini menjelaskan implementasi porting dari `sa-rs` (`src/win.rs`, `src/cj.rs`, `src/car.rs`, `src/gl.rs`) ke `sa-cpp` untuk sistem **animasi masuk dan keluar kendaraan (Vehicle Entry/Exit)**, dinamika engsel pintu 3D, serta mesin status timing (`CarEntry`, `CarExit`).

---

## 1. Arsitektur & State Machine

Sistem animasi kendaraan dibagi menjadi dua siklus utama: **Memasuki Kendaraan (`CarEntry`)** dan **Keluar Kendaraan (`CarExit`)**.

```
[Walker Mode]
      │
   ('F' / 'Enter' dekat pintu)
      ▼
┌──────────────┐      ┌──────────────┐      ┌──────────────┐      ┌──────────────┐
│  APPROACH    │ ───> │  CAR_ALIGN   │ ───> │   CAR_OPEN   │ ───> │  CAR_GETIN   │ ───> [Driving Mode]
│  (walk clip) │      │  (0.2667s)   │      │  (0.3333s)   │      │  (1.0000s)   │
└──────────────┘      └──────────────┘      └──────────────┘      └──────────────┘
                                                    │                    │
                                              (Buka Pintu)         (Tutup Pintu &
                                              door_angles[i]       door_angles[i] -> 0)
                                                    │
                                           (SFX: DoorOpen)
```

### 1.1 `CarEntry` State Machine
Konstanta waktu dan tahapan:
- `approach`: Berjalan dari posisi berdiri menuju pintu kendaraan (`clip = walk`).
- `ALIGN = 0.15s` (`car_align_l` / `car_align_r`): Penyesuaian arah menghadap handle pintu mobil.
- `OPEN = 1.10s` (`car_open_l` / `car_open_r`): Memutar sudut pintu dari $0.0$ menuju $1.0$, memutar SFX `Sfx::DoorOpen`.
- **Carjacking / Pullout**: Jika kendaraan memiliki pengemudi (`driver_removed == false`), pada waktu `pull_start()` CJ memainkan clip `pullout` / `pullout_r` selama durasi clip native `ped.ifp` sebelum masuk dan memutar suara pukulan `Sfx::Punch`.
- `getin` (`car_getin_l` / `car_getin_r`, durasi $1.00\text{s}$ native): CJ secara fisik melangkah masuk ke dalam kendaraan. Posisi `e.feet()` melakukan interpolasi smoothstep ($s = 3k^2 - 2k^3$) dari `door` di aspal luar langsung menuju `seat` kabin pengemudi.
- `close` (`car_close_l` / `car_close_r`, durasi $0.60\text{s}$ native): CJ yang telah duduk di kursi pengemudi menarik pintu mobil hingga tertutup. Sudut pintu berputar dari $1.0$ kembali ke $0.0$, dan memicu audio kait pintu `Sfx::DoorClose` pada $75\%$ fase penutupan pintu sebelum driving mode aktif.

### 1.2 `CarExit` State Machine
- `getout`: Durasi native clip `car_getout_l` / `car_getout_r`. Pintu terbuka hingga sudut $1.0$, memicu `Sfx::DoorOpen`.
- `close`: Durasi native clip `car_close_out_l` / `car_close_out_r`. Pintu menutup dari $1.0$ ke $0.0$, memicu `Sfx::DoorClose`.
- **Root-Motion Subtraction**: Pada `car_getout_`, offset translasi root bone native dieliminasi dari pose visual agar kaki CJ tetap sejajar dengan lantai/tanah saat beranjak keluar pintu mobil.

---

## 2. Dinamika Pintu Kendaraan & Rotasi Engsel 3D (Door Hinges)

Pintu kendaraan (`door_lf`, `door_rf`, `door_lr`, `door_rr`) dipisahkan dari bodi utama DFF kendaraan dan disimpan dalam struct `CarDoor`:
- Memiliki display list OpenGL mandiri (`door.dlist`).
- Posisi translasi engsel lokal (`hinge = m[3]` dari frame atomic DFF).
- Sudut rotasi pintu dinamis:
$$\theta = \text{sign} \cdot \text{door\_angle} \cdot 65.0^\circ$$
Di mana sisi kiri bernilai positif ($+65^\circ$) dan sisi kanan bernilai negatif ($-65^\circ$).

Dalam pipeline render OpenGL (`Car::render`):
```cpp
for (size_t i = 0; i < model.doors.size(); ++i) {
    const auto& door = model.doors[i];
    float angle = (i < door_angles.size()) ? door_angles[i] : 0.0f;
    float sign = (i % 2 == 1) ? -1.0f : 1.0f;

    glPushMatrix();
    glTranslatef(door.hinge.x, door.hinge.y, door.hinge.z);
    glRotatef(sign * angle * 65.0f, 0.0f, 0.0f, 1.0f);
    glTranslatef(-door.hinge.x, -door.hinge.y, -door.hinge.z);
    glCallList(door.dlist);
    glPopMatrix();
}
```

---

## 3. Integrasi Loop Utama (`Viewer`)

1. **Pemicu Tombol 'F' / 'Enter'**:
   - Jika sedang menyetir (`driving`), inisialisasi `CarExit::create(driving_car, cj, pos)`.
   - Jika sedang berjalan kaki (`walker`), cari mobil terdekat dalam radius $3.5\text{ m}$. Jika ditemukan, inisialisasi `CarEntry::create(car_index, car, cj, walker_pos, has_driver)`.
2. **Proteksi Aksi**:
   - Selama `entering` atau `exiting`, aiming senjata, penembakan peluru, lompat, dan kontrol jalan kaki dinonaktifkan.
3. **Pemberitahuan UI / HUD**:
   - Title bar window menampilkan mode `[ENTER CAR]` atau `[EXIT CAR]` secara responsif.
