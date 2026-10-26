# Dokumentasi Sistem Internal: Game Loop, Viewer Interaktif & Sistem Kamera

Dokumentasi teknis mendalam mengenai arsitektur loop utama (*game loop*), pembuatan jendela Win32 dan konteks OpenGL, penanganan input, sistem kamera adaptif (Free-Fly, Walking, Aiming, Vehicle Chase), serta kalkulasi oklusi kamera pada `sa-cpp`.

---

## 1. Berkas Terkait

* Header Viewer: [`include/sa/viewer.hpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/include/sa/viewer.hpp)
* Sumber Viewer: [`src/viewer.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/viewer.cpp)
* Titik Masuk Eksekusi: [`src/main.cpp`](file:///c:/Users/stvsh/Documents/Dev/Project%20Game/sa-rs/sa-cpp/src/main.cpp)

---

## 2. Siklus Hidup Jendela Native & Konteks OpenGL

Aplikasi `sa-cpp` dibangun dengan arsitektur **Zero-Dependency** tanpa GLFW, SDL, atau SFML:
1. **Registrasi Kelas Jendela Win32 (`RegisterClassExA`)**:
   Mendefinisikan fungsi *Window Procedure* (`WndProc`) untuk menangkap pesan native Windows (`WM_KEYDOWN`, `WM_KEYUP`, `WM_MOUSEMOVE`, `WM_LBUTTONDOWN`, dll).
2. **Pengaturan Format Piksel Perangkat (`PIXELFORMATDESCRIPTOR`)**:
   Memilih konfigurasi buffer grafis `PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER` dengan kedalaman 24-bit Z-Buffer dan 32-bit RGBA.
3. **Inisialisasi Konteks Rendering OpenGL (`wglCreateContext` & `wglMakeCurrent`)**.

---

## 3. Arsitektur Loop Utama (*Game Loop Architecture*)

```mermaid
flowchart TD
    StartLoop["Mulai Frame Baru"] --> PollMsg["Pompa Pesan Windows (PeekMessage & DispatchMessage)"]
    PollMsg --> Timer["Hitung Delta Time (QueryPerformanceCounter)\nclamp(dt, 0.001s .. 0.05s)"]
    
    Timer --> InputPoll["Proses Input Pemain (WASD, Mouse, Spasi, F, dll)"]
    InputPoll --> ModeBranch{"Mode Kamera & Kendali Aktif"}
    
    ModeBranch -- Free-Fly --> FlyUpdate["Update Posisi Kamera 6-DOF Bebas"]
    ModeBranch -- On-Foot --> FootUpdate["Update Kapsul Walker, State CJ & Animasi IFP"]
    ModeBranch -- Vehicle --> CarUpdate["Update Fisika Mobil, Roda, Suspensi & Suara Mesin"]
    
    FlyUpdate --> CamOcclusion["Kalkulasi Posisi & Oklusi Kamera (camera_distance)"]
    FootUpdate --> CamOcclusion
    CarUpdate --> CamOcclusion
    
    CamOcclusion --> StreamPass["Dynamic Streaming & Frustum Culling (Streamer::step)"]
    StreamPass --> Render3D["Render Objek Dunia, Karakter & Kendaraan (GlGpu Display Lists)"]
    Render3D --> RenderFX["Render Efek Partikel, Air, Lampu & Jejak Ban"]
    RenderFX --> RenderHUD["Render Orthographic 2D HUD & Radar Minimap"]
    RenderHUD --> SwapBuffers["SwapBuffers (Double Buffer V-Sync Present)"]
    SwapBuffers --> StartLoop
```

### 3.1 Penjaga Stabilitas Waktu (*Delta Time Clamping*)
Untuk menghindari anomali fisika ("ledakan" akselerasi atau tembus lantai) saat terjadi lonjakan jeda sistem (*lag spike*), nilai waktu delta dibatasi secara ketat:
$$\Delta t_{\text{effective}} = \text{clamp}(\Delta t, 0.001\text{ s}, 0.05\text{ s})$$

---

## 4. Sistem Kamera Adaptif

`sa-cpp` mengimplementasikan 4 mode kamera dengan perilaku matematis yang berbeda:

### 4.1 Mode Terbang Bebas (*Free-Fly Mode*)
Kamera 6-DOF tanpa gravitasi untuk penjelajahan bebas seluruh peta:
* Vektor maju: $\vec{F} = (\cos(\text{pitch}) \cos(\text{yaw}), \cos(\text{pitch}) \sin(\text{yaw}), \sin(\text{pitch}))$.
* Gerakan linear dikalikan dengan kecepatan lari cepat (*Shift boost*) hingga $150\text{ m/s}$.

### 4.2 Mode Berjalan Orang Ketiga (*Third-Person Walker Camera*)
Kamera mengorbit di belakang karakter CJ dengan peredaman halus (*smooth damping*):
* Titik tumpuan (*pivot*): Kepala / dada karakter $(\vec{P}_{\text{feet}} + \vec{z} \cdot 1.6\text{ m})$.
* Sudut yaw dan pitch mouse mengontrol rotasi orbit.

### 4.3 Mode Intip Bidik Senjata (*Over-the-Shoulder Aim Camera*)
Saat tombol bidik ditekan:
* Kamera berpindah cepat ke bahu kanan karakter $(\text{offset} = +0.45\text{ m kanan}, -0.15\text{ m bawah})$.
* Field of view (FOV) menyempit dari $70^\circ$ menjadi $50^\circ$ untuk efek pembesaran akurasi tembak.

### 4.4 Mode Pengejar Kendaraan (*Vehicle Chase Camera*)
Kamera menguntit mobil dari belakang dengan inersia rotasi yang teredam (*damped tracking*):
* Kamera tidak berputar kaku saat mobil berputar mendadak, melainkan melacak arah laju kendaraan secara halus untuk memberikan sensasi kecepatan dan bobot bodi mobil.

### 4.5 Kalkulasi Anti-Tembus Dinding (*Camera Occlusion*)
Fungsi `Phys::camera_distance` melakukan raycasting dari titik tumpuan pemain ke target posisi kamera. Jika terdapat tembok atau atap bangunan yang menghalangi:
$$\text{Jarak}_{\text{aktual}} = \min(\text{Jarak}_{\text{diinginkan}}, \text{Jarak}_{\text{tembok}} - 0.2\text{ m})$$
Kamera otomatis tertarik mendekati karakter sehingga pandangan pemain tidak terhalang oleh bagian dalam mesh poligon tembok.

---

## 5. Fitur Teleportasi Landmark Instan

Untuk mempermudah validasi visual di berbagai penjuru kepulauan San Andreas, tombol angka $1 - 6$ memicu teleportasi seketika:
* **Tombol 1**: **Grove Street** $(2491.0, -1669.0, 13.3)$ - Rumah CJ dan cul-de-sac Ganton.
* **Tombol 2**: **Bandara Los Santos (LSX)** $(1968.0, -2318.0, 13.5)$ - Ujung landasan pacu pesawat.
* **Tombol 3**: **San Fierro Garage** $(-2026.0, 156.0, 29.0)$ - Bengkel Doherty.
* **Tombol 4**: **Las Venturas Strip** $(2027.0, 1008.0, 10.8)$ - Jalan utama kasino The Strip.
* **Tombol 5**: **Puncak Gunung Mount Chiliad** $(-2313.0, -1640.0, 483.7)$ - Elevasi tertinggi dunia game ($+483\text{ meter}$).
* **Tombol 6**: **Vinewood Sign** $(1447.0, -805.0, 85.0)$ - Papan huruf Vinewood di perbukitan Los Santos.

---

## 6. Contoh Kode Implementasi & Use Cases

### Use Case 1: Inisialisasi Viewer 3D Interaktif dari `main.cpp`
Contoh memanggil viewer 3D dengan path instalasi GTA SA pengguna:

```cpp
#include "sa/viewer.hpp"
#include <iostream>

int main(int argc, char** argv) {
    std::filesystem::path gta_root = "C:\\GTA SA\\Polos - Copy";
    if (argc > 1) {
        gta_root = argv[1];
    }

    std::cout << "===========================================\n";
    std::cout << "   sa-cpp: GTA San Andreas C++ Viewer      \n";
    std::cout << "===========================================\n";

    // Membuka jendela 1280x720, menginisialisasi OpenGL, dan memuat aset
    int exit_code = sa::run_viewer(gta_root);
    return exit_code;
}
```

### Use Case 2: Loop Utama Win32 dengan Pengukuran Waktu Berpresisi Tinggi
Contoh loop pesan `PeekMessage` non-blocking dengan penghitung performa native Windows:

```cpp
void run_main_game_loop(HWND hwnd, sa::ViewerState& state) {
    LARGE_INTEGER freq, prev_time, curr_time;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev_time);

    bool running = true;
    while (running) {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!running) break;

        // Hitung delta time berpresisi tinggi
        QueryPerformanceCounter(&curr_time);
        float dt = static_cast<float>(curr_time.QuadPart - prev_time.QuadPart) / static_cast<float>(freq.QuadPart);
        prev_time = curr_time;

        // Terapkan batasan delta time (clamping)
        dt = std::clamp(dt, 0.001f, 0.05f);

        // Eksekusi frame update dan frame render
        state.update(dt);
        state.render();

        // Tukar buffer tampilan grafis
        HDC hdc = GetDC(hwnd);
        SwapBuffers(hdc);
        ReleaseDC(hwnd, hdc);
    }
}
```

### Use Case 3: Beralih Antara Kamera Free-Fly, Walking Mode & Teleportasi Landmark
Contoh implementasi penanganan keyboard untuk mengganti mode kamera:

```cpp
void handle_camera_mode_keys(sa::ViewerState& state, WPARAM key) {
    // Tombol V: Toggle antara Free-Fly Mode dan Walking Mode
    if (key == 'V') {
        state.walking_mode = !state.walking_mode;
        std::printf("[*] Mode Kamera beralih ke: %s\n", 
                    state.walking_mode ? "Walking (Orang Ketiga)" : "Free-Fly (Terbang Bebas)");
    }

    // Tombol Tab: Kunci / Lepas kursor mouse
    if (key == VK_TAB) {
        state.cursor_locked = !state.cursor_locked;
        ShowCursor(!state.cursor_locked);
    }

    // Tombol 1: Teleportasi cepat ke Grove Street
    if (key == '1') {
        state.teleport_to(sa::Vec3{2491.0f, -1669.0f, 13.3f}, 0.0f);
        std::printf("[+] Teleportasi ke Grove Street!\n");
    }
}
```

