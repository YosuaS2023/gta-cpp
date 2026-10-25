#include "sa/viewer.hpp"
#include "sa/stream.hpp"
#include "sa/gl.hpp"
#include "sa/phys.hpp"
#include "sa/cj.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <iostream>
#include <chrono>
#include <string>

namespace sa {

static bool s_quit = false;
static bool s_captured = true;
static int s_client_w = 1280;
static int s_client_h = 720;

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_SIZE:
        s_client_w = LOWORD(lParam);
        s_client_h = HIWORD(lParam);
        return 0;
    case WM_CLOSE:
    case WM_DESTROY:
        s_quit = true;
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

static bool is_key_down(int vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

struct KeyTracker {
    bool prev[256] = {false};
    bool pressed(int vk) {
        bool down = is_key_down(vk);
        bool res = down && !prev[vk & 255];
        prev[vk & 255] = down;
        return res;
    }
};

static Vec3 get_sky_horizon(uint32_t hour) {
    if (hour >= 7 && hour <= 18) return {0.62f, 0.74f, 0.86f};
    if (hour == 6 || hour == 19) return {0.86f, 0.56f, 0.38f};
    if (hour == 5 || hour == 20) return {0.30f, 0.30f, 0.40f};
    return {0.04f, 0.06f, 0.12f};
}

static Vec3 get_sky_top(uint32_t hour) {
    if (hour >= 7 && hour <= 18) return {0.35f, 0.55f, 0.82f};
    if (hour == 6 || hour == 19) return {0.45f, 0.35f, 0.55f};
    if (hour == 5 || hour == 20) return {0.15f, 0.15f, 0.25f};
    return {0.01f, 0.02f, 0.05f};
}

int run_viewer(World& world) {
    std::cout << "[PHYS] Initializing collision and spatial partition...\n";
    auto t_phys = std::chrono::steady_clock::now();
    Phys phys = Phys::load(world);
    auto [covered, solid] = phys.coverage(world);
    float phys_sec = std::chrono::duration<float>(std::chrono::steady_clock::now() - t_phys).count();
    std::cout << "[+] Collision loaded in " << phys_sec << "s ("
              << phys.cols.size() << " models, " << covered << "/" << solid << " instances covered)\n\n";

    std::cout << "[VIEWER] Creating Win32 Window & OpenGL Context...\n";

    HINSTANCE hInstance = GetModuleHandleW(nullptr);
    const wchar_t* CLASS_NAME = L"SA_CPP_VIEWER";

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = CLASS_NAME;

    RegisterClassExW(&wc);

    int screen_w = GetSystemMetrics(SM_CXSCREEN);
    int screen_h = GetSystemMetrics(SM_CYSCREEN);
    int win_w = 1280;
    int win_h = 720;
    int win_x = (screen_w - win_w) / 2;
    int win_y = (screen_h - win_h) / 2;

    HWND hwnd = CreateWindowExW(
        0, CLASS_NAME, L"GTA San Andreas C++ Viewer",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        win_x, win_y, win_w, win_h,
        nullptr, nullptr, hInstance, nullptr
    );

    if (!hwnd) {
        std::cerr << "[-] CreateWindowExW failed!\n";
        return 1;
    }

    HDC hdc = GetDC(hwnd);

    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(PIXELFORMATDESCRIPTOR);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;

    int pixel_format = ChoosePixelFormat(hdc, &pfd);
    SetPixelFormat(hdc, pixel_format, &pfd);

    HGLRC hglrc = wglCreateContext(hdc);
    wglMakeCurrent(hdc, hglrc);

    std::cout << "[+] OpenGL context initialized successfully!\n";

    GlGpu gpu;
    Streamer streamer(world);

    std::cout << "[CJ] Loading player character parts and anim/ped.ifp...\n";
    auto cj = Cj::load(world.root, gpu);
    if (cj) {
        std::cout << "[+] CJ character loaded: " << cj->parts.size() << " clothing parts, "
                  << cj->clips.size() << " animation clips\n\n";
    } else {
        std::cout << "[-] CJ character not found, fallback to standard capsule.\n\n";
    }

    Vec3 cam_pos{2495.0f, -1685.0f, 40.0f};
    float cam_yaw = 0.0f;
    float cam_pitch = -0.1f;
    float fov_y = 65.0f * (3.14159265f / 180.0f);

    bool walking_mode = false;
    Walker walker(cam_pos);

    KeyTracker keys;
    auto prev_time = std::chrono::steady_clock::now();
    int frame_count = 0;
    float fps_timer = 0.0f;
    float current_fps = 60.0f;

    POINT center_pt{win_w / 2, win_h / 2};
    ClientToScreen(hwnd, &center_pt);
    if (s_captured) {
        SetCursorPos(center_pt.x, center_pt.y);
        ShowCursor(FALSE);
    }

    std::cout << "[+] Controls:\n";
    std::cout << "    W/A/S/D: Move\n";
    std::cout << "    V: Toggle Walk / Free-Fly mode\n";
    std::cout << "    Space / Shift: Up / Down (or Jump in Walk mode)\n";
    std::cout << "    C: Crouch (in Walk mode)\n";
    std::cout << "    Mouse: Look around\n";
    std::cout << "    Tab: Toggle cursor lock\n";
    std::cout << "    1 - 6: Teleport to iconic landmarks\n";
    std::cout << "    [ / ]: Change hour (Time of day)\n";
    std::cout << "    - / =: Adjust draw distance\n\n";

    while (!s_quit) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                s_quit = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (s_quit) break;

        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - prev_time).count();
        prev_time = now;
        dt = std::min(dt, 0.1f);

        if (s_captured && GetForegroundWindow() == hwnd) {
            POINT cursor_pos;
            GetCursorPos(&cursor_pos);
            int dx = cursor_pos.x - center_pt.x;
            int dy = cursor_pos.y - center_pt.y;

            if (dx != 0 || dy != 0) {
                float sens = 0.0025f;
                cam_yaw -= dx * sens;
                cam_pitch -= dy * sens;
                float min_pitch = walking_mode ? -1.2f : -1.55f;
                float max_pitch = walking_mode ? 0.65f : 1.55f;
                cam_pitch = std::clamp(cam_pitch, min_pitch, max_pitch);
                SetCursorPos(center_pt.x, center_pt.y);
            }
        }

        if (keys.pressed(VK_TAB)) {
            s_captured = !s_captured;
            ShowCursor(s_captured ? FALSE : TRUE);
            if (s_captured) {
                ClientToScreen(hwnd, &center_pt);
                SetCursorPos(center_pt.x, center_pt.y);
            }
        }

        auto teleport_to = [&](Vec3 target) {
            cam_pos = target;
            if (walking_mode) {
                walker.feet = target;
                if (auto g = phys.ground(world, target, 100.0f)) {
                    walker.feet.z = *g;
                }
                cam_pitch = -0.2f;
            }
        };

        if (keys.pressed('1')) teleport_to({2495.0f, -1685.0f, 40.0f});
        if (keys.pressed('2')) teleport_to({1682.0f, -2287.0f, 45.0f});
        if (keys.pressed('3')) teleport_to({-2026.0f, 156.0f, 60.0f});
        if (keys.pressed('4')) teleport_to({2027.0f, 1007.0f, 45.0f});
        if (keys.pressed('5')) teleport_to({-2321.0f, -1637.0f, 520.0f});
        if (keys.pressed('6')) teleport_to({1415.0f, -805.0f, 120.0f});

        if (keys.pressed('V')) {
            walking_mode = !walking_mode;
            if (walking_mode) {
                walker.feet = cam_pos;
                walker.vz = 0.0f;
                if (auto g = phys.ground(world, cam_pos, 100.0f)) {
                    walker.feet.z = *g;
                }
                cam_pitch = -0.2f;
            }
        }

        if (keys.pressed(VK_OEM_4)) streamer.hour = (streamer.hour + 23) % 24;
        if (keys.pressed(VK_OEM_6)) streamer.hour = (streamer.hour + 1) % 24;

        if (keys.pressed(VK_OEM_PLUS)) streamer.dist_scale = std::min(4.0f, streamer.dist_scale + 0.25f);
        if (keys.pressed(VK_OEM_MINUS)) streamer.dist_scale = std::max(0.25f, streamer.dist_scale - 0.25f);

        streamer.night = (streamer.hour < 6 || streamer.hour >= 20) ? 1.0f : 0.0f;

        Mat4 view_mat;
        Vec3 fwd, right, up;
        view_matrix(cam_pos, cam_yaw, cam_pitch, view_mat, fwd, right, up);

        if (walking_mode) {
            float cy = std::cos(cam_yaw);
            float sy = std::sin(cam_yaw);
            float f = 0.0f, r = 0.0f;
            if (is_key_down('W')) f += 1.0f;
            if (is_key_down('S')) f -= 1.0f;
            if (is_key_down('D')) r += 1.0f;
            if (is_key_down('A')) r -= 1.0f;

            float l = std::max(1.0f, std::sqrt(f * f + r * r));
            float speed = is_key_down(VK_SHIFT) ? 9.0f : 4.5f;

            Vec2 wish{
                (cy * f + sy * r) / l * speed,
                (sy * f - cy * r) / l * speed
            };

            bool pressed = keys.pressed(VK_SPACE);
            walker.crouched = is_key_down('C');

            if (cj) {
                if (pressed && cj->request_jump(walker.grounded)) {
                    walker.crouched = false;
                }
                bool jump = cj->take_jump_launch(walker.grounded, dt);
                walker.step(phys, world, wish, jump, dt);
                cj->update(walker.velocity, dt);
                cj->movement_pose(walker.crouched, !walker.grounded, dt);
            } else {
                walker.step(phys, world, wish, pressed, dt);
            }

            Vec3 pivot{walker.feet.x, walker.feet.y, walker.feet.z + (walker.crouched ? 1.0f : 1.6f)};
            float wanted_dist = 3.5f;
            Vec3 cam_dir{-fwd.x, -fwd.y, -fwd.z};
            float actual_dist = phys.camera_distance(world, pivot, cam_dir, wanted_dist);
            cam_pos = {
                pivot.x + cam_dir.x * actual_dist,
                pivot.y + cam_dir.y * actual_dist,
                pivot.z + cam_dir.z * actual_dist
            };
            view_matrix(cam_pos, cam_yaw, cam_pitch, view_mat, fwd, right, up);
        } else {
            float move_speed = 35.0f * dt;
            if (is_key_down(VK_SHIFT)) move_speed *= 3.5f;

            if (is_key_down('W')) {
                cam_pos.x += fwd.x * move_speed;
                cam_pos.y += fwd.y * move_speed;
                cam_pos.z += fwd.z * move_speed;
            }
            if (is_key_down('S')) {
                cam_pos.x -= fwd.x * move_speed;
                cam_pos.y -= fwd.y * move_speed;
                cam_pos.z -= fwd.z * move_speed;
            }
            if (is_key_down('A')) {
                cam_pos.x -= right.x * move_speed;
                cam_pos.y -= right.y * move_speed;
                cam_pos.z -= right.z * move_speed;
            }
            if (is_key_down('D')) {
                cam_pos.x += right.x * move_speed;
                cam_pos.y += right.y * move_speed;
                cam_pos.z += right.z * move_speed;
            }
            if (is_key_down(VK_SPACE)) {
                cam_pos.z += move_speed;
            }
            if (is_key_down('C') || is_key_down('Q')) {
                cam_pos.z -= move_speed;
            }
            view_matrix(cam_pos, cam_yaw, cam_pitch, view_mat, fwd, right, up);
        }

        float aspect = static_cast<float>(s_client_w) / static_cast<float>(std::max(1, s_client_h));
        float tan_y = std::tan(fov_y * 0.5f);
        ViewFrustum frustum{cam_pos, fwd, right, up, tan_y * aspect, tan_y};

        auto draws = streamer.frame(world, gpu, frustum, 12.0f);

        Mat4 proj_mat = projection_matrix(fov_y, aspect, 1.0f, streamer.lod_far);
        Vec3 sky_top = get_sky_top(streamer.hour);
        Vec3 sky_horizon = get_sky_horizon(streamer.hour);

        render_frame(
            s_client_w, s_client_h,
            proj_mat, view_mat,
            sky_top, sky_horizon,
            0.38f, streamer.lod_far, 150.0f,
            draws
        );

        if (walking_mode && cj) {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
            cj->render(walker.feet);
        }

        SwapBuffers(hdc);

        ++frame_count;
        fps_timer += dt;
        if (fps_timer >= 0.5f) {
            current_fps = static_cast<float>(frame_count) / fps_timer;
            frame_count = 0;
            fps_timer = 0.0f;

            Vec3 query_pt = walking_mode ? Vec3{walker.feet.x, walker.feet.y, walker.feet.z + 1.0f} : cam_pos;
            auto g_hit = phys.ground_contact(world, query_pt, 50.0f);
            const char* mat_name = g_hit ? surface_name(g_hit->material) : "AIR";
            float ground_z = g_hit ? g_hit->height : 0.0f;

            wchar_t mode_str[64];
            if (walking_mode) {
                if (cj) {
                    swprintf_s(mode_str, L"WALK: %hs", cj->clip.c_str());
                } else {
                    wcscpy_s(mode_str, L"WALK");
                }
            } else {
                wcscpy_s(mode_str, L"FLY");
            }

            wchar_t title_buf[320];
            swprintf_s(
                title_buf,
                L"sa-cpp [%s] | %.0f FPS | Mat: %hs (G: %.1fm) | Pos: %.0f %.0f %.0f | Drawn: %zu | Models: %zu | Dist: x%.2f",
                mode_str,
                current_fps,
                mat_name,
                ground_z,
                walking_mode ? walker.feet.x : cam_pos.x,
                walking_mode ? walker.feet.y : cam_pos.y,
                walking_mode ? walker.feet.z : cam_pos.z,
                draws.size(),
                streamer.loaded,
                streamer.dist_scale
            );
            SetWindowTextW(hwnd, title_buf);
        }
    }

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(hglrc);
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    return 0;
}

}
