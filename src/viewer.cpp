#include "sa/viewer.hpp"
#include "sa/stream.hpp"
#include "sa/gl.hpp"
#include "sa/phys.hpp"
#include "sa/cj.hpp"
#include "sa/car.hpp"
#include "sa/timecyc.hpp"
#include "sa/weather.hpp"
#include "sa/hud.hpp"
#include "sa/game_paths.hpp"
#include "sa/audio.hpp"
#include "sa/vehaudio.hpp"
#include "sa/surface.hpp"
#include "sa/combat.hpp"
#include "sa/water.hpp"
#include "sa/fx.hpp"
#include "sa/paths.hpp"
#include "sa/ped_avoid.hpp"
#include "sa/traffic.hpp"
#include "sa/police.hpp"
#include "sa/population.hpp"
#include "sa/vegetation.hpp"
#include "sa/gxt.hpp"
#include "sa/breakables.hpp"
#include "sa/pickups.hpp"
#include "sa/climb.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <iostream>
#include <fstream>
#include <chrono>
#include <string>

namespace sa {

static bool s_quit = false;
static bool s_captured = true;
static int s_client_w = 1280;
static int s_client_h = 720;
static int s_wheel_delta = 0;

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_SIZE:
        s_client_w = LOWORD(lParam);
        s_client_h = HIWORD(lParam);
        return 0;
    case WM_MOUSEWHEEL:
        s_wheel_delta += GET_WHEEL_DELTA_WPARAM(wParam);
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

int run_viewer(World& world) {
    std::cout << "[TIMECYC] Loading 24-hour atmospheric lighting cycle...\n";
    TimeCycle timecyc;
    auto tc_path = resolve_path(world.root, "data/timecyc.dat");
    if (tc_path) {
        auto loaded = TimeCycle::load_from_file(*tc_path);
        if (loaded) {
            timecyc = std::move(*loaded);
            std::cout << "[+] Loaded timecyc.dat with " << timecyc.weathers.size() << " weathers\n";
        }
    }
    if (timecyc.weathers.empty()) {
        timecyc = TimeCycle::create_fallback();
        std::cout << "[+] Using built-in fallback time cycle\n";
    }

    WeatherSystem weather_sys;
    float game_time = 21.0f;
    bool time_advancing = false;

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
                  << cj->clips.size() << " animation clips\n";
    } else {
        std::cout << "[-] CJ character not found, fallback to standard capsule.\n";
    }

    std::cout << "[Vehicles] Loading vehicle definitions, handling, and colors...\n";
    VehicleManager veh_mgr = VehicleManager::load(world, gpu);
    std::cout << "[+] VehicleManager ready: " << veh_mgr.defs.size() << " models, "
              << veh_mgr.handling_table.size() << " handlings, "
              << veh_mgr.carcols.colours.size() << " palette entries\n\n";

    Vec3 p_inf{2490.0f, -1670.0f, 15.0f};
    if (auto g = phys.ground(world, p_inf, 50.0f)) p_inf.z = *g + 0.8f;
    veh_mgr.spawn(world, gpu, "infernus", p_inf, 0.0f, -1, -1);

    Vec3 p_gw{2498.0f, -1665.0f, 15.0f};
    if (auto g = phys.ground(world, p_gw, 50.0f)) p_gw.z = *g + 0.8f;
    veh_mgr.spawn(world, gpu, "greenwoo", p_gw, 1.57f, -1, -1);

    std::cout << "[HUD] Loading authentic GTA SA fonts, icons, and 144 radar tiles...\n";
    Hud hud;
    if (auto loaded_hud = Hud::load(world, gpu)) {
        hud = std::move(*loaded_hud);
        std::cout << "[+] HUD ready: fonts loaded, " << hud.radar.size() << " radar tiles decoded\n";
    }

    std::cout << "[AUDIO] Initializing GTA SA audio engine and SFX banks...\n";
    AudioEngine audio(world.root);
    std::cout << "[+] Audio engine ready (" << (audio.is_original() ? "authentic GTA SA SFX banks" : "procedural synth fallback") << ")\n";
    float last_car_hp = 1000.0f;

    std::cout << "[COMBAT] Loading weapons, models, and gunflash textures...\n";
    Combat combat = Combat::load(world, gpu);
    combat.give(346, 100);
    combat.give(349, 50);
    combat.give(355, 150);
    combat.give(356, 150);
    std::cout << "[+] Combat ready: " << combat.weapons.size() << " weapons loaded\n";

    std::cout << "[WATER] Loading water polygons from data/water.dat...\n";
    std::vector<WaterPoly> water_polys;
    auto water_path = resolve_path(world.root, "data/water.dat");
    if (water_path) {
        std::ifstream wf(*water_path, std::ios::binary);
        if (wf.is_open()) {
            std::string text((std::istreambuf_iterator<char>(wf)), std::istreambuf_iterator<char>());
            water_polys = parse_water(text);
            std::cout << "[+] Loaded " << water_polys.size() << " water polygons from water.dat\n";
        }
    }
    std::cout << "[FX] Initializing particle textures and visual effects...\n";
    Fx fx = Fx::load(world.root, gpu, std::move(water_polys));

    std::cout << "[POPULATION] Loading traffic paths, pedestrian definitions, and animations...\n";
    Population population = Population::load(world, gpu);
    std::cout << "[+] Population ready: " << population.models.size() << " pedestrian models, "
              << population.paths.nodes.size() << " navigation nodes, "
              << population.paths.crossings.size() << " zebra crossings\n";

    std::cout << "[VEGETATION] Procedural Grove landscaping and foliage scattering...\n";
    auto doors = load_enex(world);
    size_t new_plants = populate_vegetation(world, phys, population.paths, doors);
    if (new_plants > 0) {
        phys = Phys::load(world);
        float detail = streamer.dist_scale;
        float lod_far_val = streamer.lod_far;
        uint32_t hour = streamer.hour;
        streamer = Streamer(world);
        streamer.dist_scale = detail;
        streamer.lod_far = lod_far_val;
        streamer.hour = hour;
    }

    std::cout << "[POLICE] Initializing wanted system and law enforcement pursuit AI...\n";
    Police police;
    std::cout << "[+] Police AI ready\n";

    std::cout << "[TEXT] Loading authentic GTA SA american.gxt and zone definitions...\n";
    Names names = Names::load(world.root);

    std::cout << "[BREAKABLES] Loading breakable street furniture from object.dat...\n";
    Breakables breakables = Breakables::load(world, phys);

    std::cout << "[PICKUPS] Loading main.scm pickups and weapon placements...\n";
    Pickups pickups = Pickups::load(world, gpu);

    std::optional<Climb> climbing = std::nullopt;

    std::vector<bool> traffic_light_defs(world.defs.size(), false);
    for (size_t i = 0; i < world.defs.size(); ++i) {
        traffic_light_defs[i] = is_traffic_light(world.defs[i].model);
    }

    Vec3 spawn_pos{2495.0f, -1685.0f, 15.0f};
    if (auto g = phys.ground(world, spawn_pos, 50.0f)) spawn_pos.z = *g;

    Vec3 cam_pos = spawn_pos;
    float cam_yaw = 0.0f;
    float cam_pitch = -0.15f;
    float fov_y = 65.0f * (3.14159265f / 180.0f);
    float aim_k = 0.0f;
    float cam_dist = 3.5f;

    bool walking_mode = true;
    float screen_shake = 0.0f;
    Walker walker(spawn_pos);
    std::optional<size_t> driving_car;
    std::optional<CarEntry> entering;
    std::optional<CarExit> exiting;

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
    std::cout << "    W/A/S/D: Move / Drive\n";
    std::cout << "    F / Enter: Enter / Exit vehicle\n";
    std::cout << "    Space: Jump (walk) / Handbrake (drive) / Up (fly)\n";
    std::cout << "    V: Toggle Walk / Free-Fly mode\n";
    std::cout << "    C: Crouch (in Walk mode)\n";
    std::cout << "    Right Mouse: Aim weapon (over-the-shoulder)\n";
    std::cout << "    Left Mouse: Shoot / Attack\n";
    std::cout << "    Q / E / Wheel: Cycle weapons\n";
    std::cout << "    R: Reload weapon\n";
    std::cout << "    Mouse: Look around\n";
    std::cout << "    Tab: Toggle cursor lock\n";
    std::cout << "    1 - 6: Teleport to iconic landmarks\n";
    std::cout << "    H: Toggle vehicle headlights (auto on at night / rain)\n";
    std::cout << "    F7: Toggle Radar / Speedometer HUD\n";
    std::cout << "    [ / ]: Change hour (Time of day - test night at 21:00 or 0:00)\n";
    std::cout << "    T: Toggle 24-hour day/night time flow\n";
    std::cout << "    K / L: Cycle GTA SA weather presets\n";
    std::cout << "    U: Reset to auto regional weather (LA, SF, LV, Desert, Country)\n";
    std::cout << "    - / =: Adjust draw distance\n";
    std::cout << "    P: Toggle Wanted Level (Cheat)\n\n";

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
                float min_pitch = (driving_car.has_value() || walking_mode) ? -1.2f : -1.55f;
                float max_pitch = (driving_car.has_value() || walking_mode) ? 0.65f : 1.55f;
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
            entering = std::nullopt;
            exiting = std::nullopt;
            if (driving_car.has_value() && *driving_car < veh_mgr.cars.size()) {
                auto& car = veh_mgr.cars[*driving_car];
                car.pos = target;
                if (auto g = phys.ground(world, target, 100.0f)) car.pos.z = *g + 0.8f;
                car.speed = 0.0f;
                car.vertical_speed = 0.0f;
                cam_pitch = -0.15f;
            } else if (walking_mode) {
                walker.feet = target;
                if (auto g = phys.ground(world, target, 100.0f)) {
                    walker.feet.z = *g;
                }
                cam_pitch = -0.2f;
            } else {
                cam_pos = target;
            }
        };

        if (keys.pressed('1')) teleport_to({2495.0f, -1685.0f, 40.0f});
        if (keys.pressed('2')) teleport_to({1682.0f, -2287.0f, 45.0f});
        if (keys.pressed('3')) teleport_to({-2026.0f, 156.0f, 60.0f});
        if (keys.pressed('4')) teleport_to({2027.0f, 1007.0f, 45.0f});
        if (keys.pressed('5')) teleport_to({-2321.0f, -1637.0f, 520.0f});
        if (keys.pressed('6')) teleport_to({1415.0f, -805.0f, 120.0f});

        if (keys.pressed('P')) {
            if (police.stars == 0) police.set_level(2);
            else police.clear();
            hud.stars = police.stars;
            hud.message(police.stars > 0 ? "WANTED!" : "ALL CLEAR");
        }

        if ((keys.pressed('F') || keys.pressed(VK_RETURN)) && !entering.has_value() && !exiting.has_value()) {
            if (driving_car.has_value()) {
                if (*driving_car < veh_mgr.cars.size()) {
                    auto& car = veh_mgr.cars[*driving_car];
                    const auto& def = veh_mgr.defs[car.def_index];
                    bool is_bike = (def.vehicle_type == "bike" || def.vehicle_type == "bmx" || def.vehicle_type == "quad");
                    auto exit_pos_opt = car.exit_point(phys, world);
                    if (exit_pos_opt.has_value()) {
                        Vec3 exit_pos = *exit_pos_opt;
                        std::optional<std::pair<CarExit, Vec3>> timed;
                        if (!is_bike && cj) {
                            timed = CarExit::create(*driving_car, car, exit_pos, *cj);
                        }
                        if (timed.has_value()) {
                            audio.set_vehicle(std::nullopt);
                            audio.set_engine_state(std::nullopt);
                            audio.set_horn(false);
                            driving_car = std::nullopt;
                            walker.feet = timed->second;
                            walker.velocity = {0.0f, 0.0f};
                            walker.vz = 0.0f;
                            walker.grounded = true;
                            walking_mode = true;
                            exiting = timed->first;
                            hud.message("GETTING OUT...");
                        } else {
                            if (!is_bike) {
                                car.door_angles[0] = 1.0f;
                                audio.play_at(Sfx::DoorOpen, car.pos, cam_pos, 25.0f, 0.8f);
                            }
                            audio.set_vehicle(std::nullopt);
                            audio.set_engine_state(std::nullopt);
                            audio.set_horn(false);
                            driving_car = std::nullopt;
                            walker.feet = exit_pos;
                            walker.velocity = {0.0f, 0.0f};
                            walker.vz = 0.0f;
                            walker.grounded = true;
                            walking_mode = true;
                            if (cj) cj->reset_pose();
                            hud.message("ON FOOT");
                        }
                    } else {
                        hud.message("STOP THE VEHICLE AND LEAVE ROOM TO EXIT");
                    }
                }
            } else if (!veh_mgr.cars.empty() && walking_mode) {
                Vec3 user_pt = walker.feet;
                float best_dist_sq = 4.5f * 4.5f;
                std::optional<size_t> best_car;
                for (size_t i = 0; i < veh_mgr.cars.size(); ++i) {
                    const auto& car = veh_mgr.cars[i];
                    Vec3 diff = car.pos - user_pt;
                    float d2 = diff.x * diff.x + diff.y * diff.y + diff.z * diff.z;
                    if (d2 < best_dist_sq) {
                        best_dist_sq = d2;
                        best_car = i;
                    }
                }
                if (best_car.has_value()) {
                    auto& car = veh_mgr.cars[*best_car];
                    const auto& def = veh_mgr.defs[car.def_index];
                    bool is_bike = (def.vehicle_type == "bike" || def.vehicle_type == "bmx" || def.vehicle_type == "quad");
                    std::optional<CarEntry> entry;
                    if (!is_bike && cj) {
                        entry = CarEntry::create(*best_car, car, walker.feet, phys, world, false, cj ? &*cj : nullptr);
                    }
                    if (!is_bike && cj && !entry.has_value()) {
                        hud.message("MOVE CLOSER TO A CLEAR CAR DOOR");
                    } else {
                        car.speed = 0.0f;
                        if (entry.has_value()) {
                            if (car.driver >= 0) {
                                population.jack(car);
                                car.driver = -2;
                            }
                            entering = entry;
                            hud.message("GETTING IN...");
                        } else {
                            driving_car = best_car;
                            walking_mode = false;
                            cam_yaw = car.yaw;
                            cam_pitch = -0.15f;
                            if (cj) cj->snap_sit(car.yaw);
                            int32_t model_id = def.id;
                            audio.set_vehicle(model_id);
                            audio.play_at(Sfx::DoorOpen, car.pos, cam_pos, 25.0f, 0.8f);
                            last_car_hp = car.health;
                            hud.message("W / S ACCELERATE / BRAKE   A / D STEER   SPACE HANDBRAKE   F EXIT");
                        }
                    }
                } else {
                    hud.message("MOVE CLOSER TO A STOPPED VEHICLE");
                }
            }
        }

        if (keys.pressed('V')) {
            entering = std::nullopt;
            exiting = std::nullopt;
            if (driving_car.has_value()) {
                if (*driving_car < veh_mgr.cars.size()) {
                    auto& car = veh_mgr.cars[*driving_car];
                    audio.play_at(Sfx::DoorClose, car.pos, cam_pos, 25.0f, 0.8f);
                }
                audio.set_vehicle(std::nullopt);
                audio.set_engine_state(std::nullopt);
                audio.set_horn(false);
                driving_car = std::nullopt;
                walking_mode = true;
            } else {
                walking_mode = !walking_mode;
            }
            if (walking_mode) {
                walker.feet = cam_pos;
                walker.vz = 0.0f;
                if (auto g = phys.ground(world, cam_pos, 100.0f)) {
                    walker.feet.z = *g;
                }
                cam_pitch = -0.2f;
            }
        }

        if (keys.pressed(VK_OEM_4)) {
            game_time = std::fmod(game_time - 1.0f + 24.0f, 24.0f);
        }
        if (keys.pressed(VK_OEM_6)) {
            game_time = std::fmod(game_time + 1.0f, 24.0f);
        }
        if (keys.pressed('T')) {
            time_advancing = !time_advancing;
        }
        if (keys.pressed('K')) {
            if (!weather_sys.forced_weather.has_value()) {
                weather_sys.forced_weather = WEATHER_NAMES.size() - 1;
            } else if (*weather_sys.forced_weather == 0) {
                weather_sys.forced_weather = WEATHER_NAMES.size() - 1;
            } else {
                weather_sys.forced_weather = *weather_sys.forced_weather - 1;
            }
        }
        if (keys.pressed('L')) {
            if (!weather_sys.forced_weather.has_value()) {
                weather_sys.forced_weather = 0;
            } else {
                weather_sys.forced_weather = (*weather_sys.forced_weather + 1) % WEATHER_NAMES.size();
            }
        }
        if (keys.pressed('U')) {
            weather_sys.forced_weather = std::nullopt;
        }
        if (keys.pressed('H')) {
            if (driving_car.has_value() && *driving_car < veh_mgr.cars.size()) {
                veh_mgr.cars[*driving_car].toggle_headlights();
            } else {
                for (auto& c : veh_mgr.cars) {
                    c.toggle_headlights();
                }
            }
        }
        if (s_wheel_delta != 0) {
            combat.cycle(s_wheel_delta > 0 ? 1 : -1);
            s_wheel_delta = 0;
            if (cj) cj->stop_aim();
        }
        if (walking_mode && !driving_car.has_value()) {
            if (keys.pressed('Q')) {
                combat.cycle(-1);
                if (cj) cj->stop_aim();
            }
            if (keys.pressed('E')) {
                combat.cycle(1);
                if (cj) cj->stop_aim();
            }
            if (keys.pressed('R')) combat.reload_weapon();
        }

        if (keys.pressed(VK_F7)) {
            hud.paused = !hud.paused;
        }
        if (keys.pressed('M')) {
            hud.map = !hud.map;
        }

        if (time_advancing) {
            game_time += dt * 0.25f;
            if (game_time >= 24.0f) {
                game_time -= 24.0f;
                weather_sys.day++;
            }
        }

        if (keys.pressed(VK_OEM_PLUS)) streamer.dist_scale = std::min(4.0f, streamer.dist_scale + 0.25f);
        if (keys.pressed(VK_OEM_MINUS)) streamer.dist_scale = std::max(0.25f, streamer.dist_scale - 0.25f);

        streamer.hour = static_cast<uint32_t>(game_time) % 24;
        streamer.night = (streamer.hour < 6 || streamer.hour >= 20) ? 1.0f : 0.0f;

        Mat4 view_mat;
        Vec3 fwd, right, up;
        view_matrix(cam_pos, cam_yaw, cam_pitch, view_mat, fwd, right, up);

        bool was_entering = entering.has_value() || exiting.has_value();

        if (driving_car.has_value() && *driving_car < veh_mgr.cars.size()) {
            auto& car = veh_mgr.cars[*driving_car];
            float throttle = 0.0f;
            if (is_key_down('W')) throttle += 1.0f;
            if (is_key_down('S')) throttle -= 1.0f;

            float steer_in = 0.0f;
            if (is_key_down('A')) steer_in += 1.0f;
            if (is_key_down('D')) steer_in -= 1.0f;

            bool handbrake = is_key_down(VK_SPACE);

            car.step_breaking(phys, world, breakables, throttle, steer_in, handbrake, dt, &veh_mgr.tire_fx);

            auto car_water = surface(fx.water_polys(), car.pos.x, car.pos.y);
            if (car_water.has_value() && car.pos.z < *car_water) {
                car.speed *= std::max(0.0f, 1.0f - 2.5f * dt);
                car.vertical_speed *= std::max(0.0f, 1.0f - 3.0f * dt);
            }

            float v = std::abs(car.speed);
            float rev = (std::fmod(v, 14.0f) / 14.0f) * 0.6f + std::min(v / 50.0f, 0.4f);
            audio.set_engine_state(std::make_pair(rev, std::abs(throttle)));

            bool horn_on = is_key_down('H') || is_key_down('G') || is_key_down(VK_CAPITAL);
            audio.set_horn(horn_on);

            if (car.grounded && (std::abs(car.lateral_speed) > 2.2f || (handbrake && v > 2.0f))) {
                float slip_intensity = std::clamp((std::abs(car.lateral_speed) - 1.8f) / 6.0f + (handbrake ? 0.3f : 0.0f), 0.1f, 0.6f);
                audio.tire_skid(car.pos, cam_pos, slip_intensity);
            }

            if (car.health < last_car_hp - 2.0f && last_car_hp <= 1000.0f) {
                float crash_intensity = std::clamp((last_car_hp - car.health) / 15.0f, 0.3f, 1.0f);
                audio.crash(car.pos, cam_pos, crash_intensity);
            }
            last_car_hp = car.health;

            if (cj) {
                cj->driving_pose(car, throttle, 0.0f, dt);
            }

            float diff = car.yaw - cam_yaw;
            constexpr float pi = 3.14159265f;
            constexpr float tau = 2.0f * pi;
            while (diff > pi) diff -= tau;
            while (diff < -pi) diff += tau;
            float follow_speed = (std::abs(car.speed) > 0.5f) ? 3.5f : 1.5f;
            cam_yaw += diff * std::min(1.0f, follow_speed * dt);

            view_matrix(cam_pos, cam_yaw, cam_pitch, view_mat, fwd, right, up);

            Vec3 pivot{car.pos.x, car.pos.y, car.pos.z + 1.2f};
            float wanted_dist = 6.0f;
            Vec3 cam_dir{-fwd.x, -fwd.y, -fwd.z};
            float actual_dist = phys.camera_distance(world, pivot, cam_dir, wanted_dist);
            cam_pos = {
                pivot.x + cam_dir.x * actual_dist,
                pivot.y + cam_dir.y * actual_dist,
                pivot.z + cam_dir.z * actual_dist
            };
            view_matrix(cam_pos, cam_yaw, cam_pitch, view_mat, fwd, right, up);
        } else if (walking_mode) {
            audio.set_vehicle(std::nullopt);
            audio.set_engine_state(std::nullopt);
            audio.set_horn(false);

            if (entering.has_value()) {
                auto& e = *entering;
                if (e.car >= veh_mgr.cars.size() || veh_mgr.cars[e.car].health <= 0.0f || std::abs(veh_mgr.cars[e.car].speed) > 2.0f) {
                    entering = std::nullopt;
                } else if (dt > 0.0f) {
                    auto& car = veh_mgr.cars[e.car];
                    auto door_opt = Car::door_for(car, e.right, phys, world);
                    Vec3 door = door_opt.value_or(e.door);
                    float previous_time = e.time;
                    e.door = door;
                    e.time += dt;

                    // Dynamically refresh seat target coordinates as car responds
                    Mat4 m = car.matrix();
                    Vec3 s = car.model.seat;
                    float lift = cj ? cj->lift_height() : 0.95f;
                    e.seat = Vec3{
                        m.m[12] + m.m[0] * s.x + m.m[4] * s.y + m.m[8] * s.z,
                        m.m[13] + m.m[1] * s.x + m.m[5] * s.y + m.m[9] * s.z,
                        m.m[14] + m.m[2] * s.x + m.m[6] * s.y + m.m[10] * s.z - lift
                    };
                    e.has_seat = true;

                    if (previous_time < e.approach + CarEntry::ALIGN && e.time >= e.approach + CarEntry::ALIGN) {
                        audio.play_at(Sfx::DoorOpen, door, cam_pos, 25.0f, 0.8f);
                    }

                    if (e.jacked && previous_time < e.pull_start() && e.time >= e.pull_start()) {
                        audio.play_at(Sfx::Punch, door, cam_pos, 22.0f, 0.9f);
                    }

                    car.door_angles[e.right ? 1 : 0] = e.door_angle();

                    walker.feet = e.feet();
                    walker.velocity = {0.0f, 0.0f};
                    walker.vz = 0.0f;
                    walker.grounded = true;

                    if (cj) {
                        auto [clip_name, clip_t] = e.clip();
                        float h = (clip_name == "walk") ? std::atan2(door.y - e.start.y, door.x - e.start.x) : car.yaw;
                        cj->car_entry_pose(clip_name, h, clip_t, dt);
                    }

                    float latch_time = e.close_start() + e.close * 0.75f;
                    if (!e.door_closed_sound_played && previous_time < latch_time && e.time >= latch_time) {
                        e.door_closed_sound_played = true;
                        audio.play_at(Sfx::DoorClose, door, cam_pos, 25.0f, 0.8f);
                    }

                    if (e.time >= e.total()) {
                        if (!e.door_closed_sound_played) {
                            e.door_closed_sound_played = true;
                            audio.play_at(Sfx::DoorClose, door, cam_pos, 25.0f, 0.8f);
                        }
                        car.door_angles[e.right ? 1 : 0] = 0.0f;
                        size_t i = e.car;
                        entering = std::nullopt;
                        driving_car = i;
                        walking_mode = false;
                        cam_yaw = car.yaw;
                        if (cj) cj->snap_sit(car.yaw);
                        int32_t model_id = veh_mgr.defs[car.def_index].id;
                        audio.set_vehicle(model_id);
                        last_car_hp = car.health;
                        hud.message("W / S ACCELERATE / BRAKE   A / D STEER   SPACE HANDBRAKE   F EXIT");
                    }
                }
            }
            if (exiting.has_value()) {
                auto& e = *exiting;
                if (e.car >= veh_mgr.cars.size() || veh_mgr.cars[e.car].health <= 0.0f) {
                    walker.feet = e.target;
                    walker.velocity = {0.0f, 0.0f};
                    walker.vz = 0.0f;
                    walker.grounded = true;
                    exiting = std::nullopt;
                } else if (dt > 0.0f) {
                    auto& car = veh_mgr.cars[e.car];
                    size_t d_idx = e.door_index();
                    float previous = e.time;
                    e.time = std::min(e.time + dt, e.total());
                    Vec3 door = Car::door_for(car, e.right, phys, world).value_or(e.target);
                    car.door_angles[d_idx] = e.door_angle();

                    if (!e.opened && previous < 0.12f && e.time >= 0.12f) {
                        e.opened = true;
                        audio.play_at(Sfx::DoorOpen, door, cam_pos, 25.0f, 0.8f);
                    }
                    if (previous < e.getout && e.time >= e.getout) {
                        walker.feet = e.target;
                        walker.velocity = {0.0f, 0.0f};
                        walker.vz = 0.0f;
                        walker.grounded = true;
                        audio.play_at(Sfx::DoorClose, door, cam_pos, 25.0f, 0.8f);
                    }
                    walker.velocity = {0.0f, 0.0f};
                    walker.vz = 0.0f;
                    walker.grounded = true;
                    if (cj) {
                        auto [clip_name, clip_t] = e.clip();
                        cj->car_exit_pose(clip_name, car.yaw, clip_t, dt);
                    }
                    if (e.time >= e.total()) {
                        car.door_angles[d_idx] = 0.0f;
                        walker.feet = e.target;
                        walker.velocity = {0.0f, 0.0f};
                        walker.vz = 0.0f;
                        walker.grounded = true;
                        exiting = std::nullopt;
                        hud.message("ON FOOT");
                    }
                }
            }

            for (size_t ci = 0; ci < veh_mgr.cars.size(); ++ci) {
                if ((entering.has_value() && entering->car == ci) || (exiting.has_value() && exiting->car == ci)) continue;
                for (float& angle : veh_mgr.cars[ci].door_angles) {
                    angle = std::max(0.0f, angle - dt * 1.5f);
                }
            }

            bool aiming = (walking_mode && !driving_car.has_value() && !was_entering && (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0 && combat.weapon().clip > 0 && combat.reload_remaining() <= 0.0f);
            aim_k += ((aiming ? 1.0f : 0.0f) - aim_k) * std::min(1.0f, 10.0f * dt);
            float target_fov = aiming ? (65.0f * (3.14159265f / 180.0f) * 0.78f) : (65.0f * (3.14159265f / 180.0f));
            fov_y += (target_fov - fov_y) * std::min(1.0f, 12.0f * dt);

            float cy = std::cos(cam_yaw);
            float sy = std::sin(cam_yaw);
            float f = 0.0f, r = 0.0f;
            if (!was_entering) {
                if (is_key_down('W')) f += 1.0f;
                if (is_key_down('S')) f -= 1.0f;
                if (is_key_down('D')) r += 1.0f;
                if (is_key_down('A')) r -= 1.0f;
            }

            float l = std::max(1.0f, std::sqrt(f * f + r * r));
            float speed = aiming ? (2.2f * combat.weapon().move_speed) : (is_key_down(VK_SHIFT) ? 9.0f : 4.5f);

            Vec2 wish{
                (cy * f + sy * r) / l * speed,
                (sy * f - cy * r) / l * speed
            };

            bool pressed = !was_entering && keys.pressed(VK_SPACE);
            walker.crouched = !was_entering && is_key_down('C');

            if (!was_entering) {
                auto surf_z = surface(fx.water_polys(), walker.feet.x, walker.feet.y);
                std::optional<float> water_surface;
                if (surf_z.has_value()) {
                    float z = *surf_z;
                    if (walker.feet.z < z - 0.6f) {
                        auto g = phys.ground(world, {walker.feet.x, walker.feet.y, z + 0.5f}, 2.0f);
                        if (!g.has_value() || *g < z - 0.6f) {
                            water_surface = z;
                        }
                    }
                }

                static float s_swim_sound_distance = 0.0f;
                bool underwater = false;

                struct ClimbPoseInfo {
                    std::string_view key;
                    float time = 0.0f;
                    float heading = 0.0f;
                };
                std::optional<ClimbPoseInfo> climb_pose = std::nullopt;

                if (water_surface.has_value()) {
                    float z = *water_surface;
                    float vertical = 0.0f;
                    if (is_key_down(VK_SPACE)) vertical += 1.0f;
                    if (is_key_down('C')) vertical -= 1.0f;
                    walker.crouched = false;
                    Vec3 before_step = walker.feet;
                    walker.swim_depth(phys, world, wish, z, vertical, dt);
                    underwater = (walker.feet.z + 1.45f < z - 0.1f);
                    float moved = std::sqrt((walker.feet.x - before_step.x) * (walker.feet.x - before_step.x) +
                                            (walker.feet.y - before_step.y) * (walker.feet.y - before_step.y));
                    s_swim_sound_distance += moved;
                    if (s_swim_sound_distance >= 1.25f) {
                        audio.footstep(0, true, is_key_down(VK_SHIFT), walker.feet, cam_pos);
                        s_swim_sound_distance = std::fmod(s_swim_sound_distance, 1.25f);
                    }
                } else {
                    s_swim_sound_distance = 0.0f;
                    if (walker.swimming) {
                        if (surf_z.has_value()) {
                            if (auto g = phys.ground(world, {walker.feet.x, walker.feet.y, *surf_z + 0.5f}, 2.0f)) {
                                walker.feet.z = *g;
                            }
                        }
                    }
                    walker.swimming = false;

                    bool jump = false;
                    if (pressed && walker.grounded && !climbing.has_value() && cj) {
                        if (auto pull = cj->car_clip_duration("climb_pull")) {
                            if (auto stand = cj->car_clip_duration("climb_stand")) {
                                climbing = Climb::detect_native(phys, world, walker.feet, cj->heading, *cj);
                                if (!climbing.has_value()) {
                                    climbing = Climb::detect(phys, world, walker.feet, cj->heading, *pull, *stand);
                                }
                                if (climbing.has_value()) {
                                    cj->reset_pose();
                                }
                            }
                        }
                    }

                    if (climbing.has_value()) {
                        bool done = climbing->step(phys, world, walker, dt);
                        auto [k, t] = climbing->pose();
                        climb_pose = ClimbPoseInfo{k, t, climbing->heading};
                        if (done) {
                            climbing = std::nullopt;
                        }
                    } else {
                        if (cj) {
                            if (pressed && cj->request_jump(walker.grounded)) {
                                walker.crouched = false;
                            }
                            jump = cj->take_jump_launch(walker.grounded, dt);
                        } else {
                            jump = pressed;
                        }
                        walker.step(phys, world, wish, jump, dt);
                    }
                }

                hud.swimming = walker.swimming;
                if (walker.swimming || was_entering) {
                    climbing = std::nullopt;
                }

                if (cj) {
                    std::string previous_clip = cj->clip;
                    float previous_t = cj->t;

                    cj->update(walker.velocity, dt);

                    if (climb_pose.has_value()) {
                        cj->climb_pose(climb_pose->key, climb_pose->heading, climb_pose->time, dt);
                    } else {
                        bool firing = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0 && combat.weapon().clip > 0 && !walker.swimming;
                        if ((aiming || firing) && !walker.swimming) {
                            cj->aim_pitch = cam_pitch;
                            cj->aim_weapon_stance(combat.weapon().model_id, f, r, walker.crouched, dt);
                            cj->heading = cam_yaw;
                        } else {
                            cj->movement_pose_with_depth(walker.crouched, !walker.grounded, walker.swimming, underwater, dt);
                        }
                    }

                    size_t foot_contacts = cj->footstep_events_since(previous_clip, previous_t);
                    if (foot_contacts > 0 && walker.grounded && !walker.swimming) {
                        uint8_t material = 0;
                        if (auto hit = phys.ground_contact(world, {walker.feet.x, walker.feet.y, walker.feet.z + 0.45f}, 0.8f)) {
                            material = hit->material;
                        }
                        bool running = (cj->clip == "run" || cj->clip == "sprint");
                        for (size_t k = 0; k < foot_contacts; ++k) {
                            audio.footstep(material, false, running, walker.feet, cam_pos);
                        }
                    }
                } else {
                    walker.step(phys, world, wish, pressed, dt);
                }
            }

            float side = 0.55f * aim_k;
            float up_offset = 0.2f * aim_k;
            float reach = 3.5f - 1.8f * aim_k;
            Vec3 pivot{
                walker.feet.x + right.x * side,
                walker.feet.y + right.y * side,
                walker.feet.z + (walker.crouched ? 0.9f : 1.45f) + up_offset
            };
            Vec3 cam_dir{-fwd.x, -fwd.y, -fwd.z};
            float d = phys.camera_distance(world, pivot, cam_dir, reach);
            cam_dist += (d - cam_dist) * std::min(1.0f, 10.0f * dt);
            if (d < cam_dist) cam_dist = d;
            cam_pos = {
                pivot.x + cam_dir.x * cam_dist,
                pivot.y + cam_dir.y * cam_dist,
                pivot.z + cam_dir.z * cam_dist
            };
            float shake_pitch = 0.0f, shake_yaw = 0.0f;
            if (screen_shake > 1e-4f) {
                screen_shake = std::max(0.0f, screen_shake - 2.5f * dt);
                shake_pitch = (static_cast<float>(rand() % 100) / 100.0f - 0.5f) * screen_shake;
                shake_yaw = (static_cast<float>(rand() % 100) / 100.0f - 0.5f) * screen_shake;
            }
            view_matrix(cam_pos, cam_yaw + shake_yaw, cam_pitch + shake_pitch, view_mat, fwd, right, up);
        } else {
            audio.set_vehicle(std::nullopt);
            audio.set_engine_state(std::nullopt);
            audio.set_horn(false);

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

        for (size_t i = 0; i < veh_mgr.cars.size(); ++i) {
            if (driving_car.has_value() && *driving_car == i) continue;
            auto& c = veh_mgr.cars[i];
            // Traffic and police vehicles are stepped by Population::update and Police::update
            if (c.traffic.has_value() || c.mission_role != 0) continue;
            if (c.settled) continue;
            c.step(phys, world, 0.0f, 0.0f, true, dt, &veh_mgr.tire_fx);
            if (c.grounded && std::abs(c.speed) < 0.05f) {
                c.settled = true;
            }
        }
        veh_mgr.tire_fx.update(dt);

        std::optional<Mat4> hand_matrix;
        if (!driving_car.has_value() && walking_mode && !was_entering && cj) {
            hand_matrix = cj->weapon_matrix(walker.feet);
        }

        bool fire_held = !was_entering && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        bool fire_pressed = !was_entering && keys.pressed(VK_LBUTTON);
        if (walking_mode && !driving_car.has_value() && !was_entering && s_captured && (fire_held || fire_pressed)) {
            if (combat.weapon().clip > 0) {
                Vec3 muzzle = hand_matrix ? combat.muzzle_from_matrix(*hand_matrix)
                                          : Vec3{walker.feet.x, walker.feet.y, walker.feet.z + 1.3f};
                float skip = 1.0f;
                Vec3 ray_o = {cam_pos.x + fwd.x * skip, cam_pos.y + fwd.y * skip, cam_pos.z + fwd.z * skip};
                float hit_t = phys.raycast(world, ray_o, fwd, 200.0f).value_or(200.0f);
                for (const auto& c : veh_mgr.cars) {
                    if (auto u = c.ray_body(ray_o, fwd, hit_t)) {
                        hit_t = std::min(hit_t, *u);
                    }
                }
                Vec3 target = {ray_o.x + fwd.x * hit_t, ray_o.y + fwd.y * hit_t, ray_o.z + fwd.z * hit_t};
                Vec3 dir = target - muzzle;
                float d_len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
                if (d_len > 1e-3f) {
                    dir.x /= d_len; dir.y /= d_len; dir.z /= d_len;
                } else {
                    dir = fwd;
                }

                uint32_t before_shots = combat.shots;
                float rel_before = combat.reload_remaining();
                std::string cur_weap_name = combat.weapon().name;
                uint32_t ammo_before = combat.ammo[combat.owned[combat.current]];

                // Gunfire alerts population and police
                population.gunshot(phys, world, muzzle, false);
                police.crime(Crime::Shot);

                // Raycast against pedestrians
                float best_ped_t = 200.0f;
                std::optional<size_t> hit_ped_idx;
                Hit hit_ped_type = Hit::Torso;

                for (size_t pi = 0; pi < population.people.size(); ++pi) {
                    const auto& p = population.people[pi];
                    if (!p.alive()) continue;
                    Vec3 head_pos{p.walker.feet.x, p.walker.feet.y, p.walker.feet.z + 1.55f};
                    if (auto u = ray_sphere(ray_o, fwd, head_pos, 0.28f)) {
                        if (*u < best_ped_t) {
                            best_ped_t = *u;
                            hit_ped_idx = pi;
                            hit_ped_type = Hit::Head;
                        }
                    }
                    Vec3 torso_pos{p.walker.feet.x, p.walker.feet.y, p.walker.feet.z + 0.95f};
                    if (auto u = ray_sphere(ray_o, fwd, torso_pos, 0.45f)) {
                        if (*u < best_ped_t) {
                            best_ped_t = *u;
                            hit_ped_idx = pi;
                            hit_ped_type = Hit::Torso;
                        }
                    }
                }

                if (hit_ped_idx.has_value() && best_ped_t < hit_t) {
                    hit_t = best_ped_t;
                    float dmg = combat.weapon().damage;
                    if (hit_ped_type == Hit::Head) dmg *= 3.0f;
                    if (auto killed = population.damage(*hit_ped_idx, dmg, muzzle, hit_ped_type, true)) {
                        if (*killed) {
                            police.crime(Crime::KillPed);
                            hud.message(hit_ped_type == Hit::Head ? "Headshot!" : "Pedestrian down");
                        } else {
                            police.crime(Crime::HitPed);
                        }
                    }
                }

                if (auto fire_msg = combat.fire(phys, world, veh_mgr.cars, muzzle, dir, fire_held, fire_pressed, right, up)) {
                    hud.message(fire_msg->c_str());
                }

                if (rel_before <= 0.0f && combat.reload_remaining() > 0.0f) {
                    audio.play_at(Sfx::Pistol, walker.feet, cam_pos, 30.0f, 0.5f);
                } else if (combat.shots == before_shots && ammo_before == 0 && fire_pressed) {
                    audio.play_at(Sfx::Pistol, walker.feet, cam_pos, 15.0f, 0.2f);
                }

                if (combat.shots != before_shots) {
                    audio.play(gun_sfx(cur_weap_name), 0.9f);
                    if (cj) {
                        cj->heading = cam_yaw;
                        cj->trigger_fire_recoil(combat.weapon().model_id, walker.crouched);
                    }
                    float kick = (cur_weap_name == "DEAGLE" || cur_weap_name.find("SHOTGUN") != std::string::npos) ? 0.035f : 0.015f;
                    cam_pitch += kick * 0.35f;
                    screen_shake = std::min(0.07f, screen_shake + kick);
                }
            } else {
                static int s_combo = 0;
                static float s_combo_t = 0.0f;
                static float s_punch_cd = 0.0f;
                s_combo_t = std::max(0.0f, s_combo_t - dt);
                s_punch_cd = std::max(0.0f, s_punch_cd - dt);

                if (fire_pressed && s_punch_cd <= 0.0f) {
                    s_combo = (s_combo_t > 0.0f) ? (s_combo % 3 + 1) : 1;
                    s_combo_t = 0.9f;
                    s_punch_cd = (s_combo == 3) ? 0.6f : 0.35f;
                    audio.play_at(Sfx::Pistol, walker.feet, cam_pos, 10.0f, 0.3f);

                    const char* fight_keys[3] = {"fight1", "fight2", "fight3"};
                    if (combat.weapon().name == "BASEBALLBAT") {
                        fight_keys[0] = "bat1"; fight_keys[1] = "bat2"; fight_keys[2] = "bat3";
                    } else if (combat.weapon().name == "KNIFE") {
                        fight_keys[0] = "knife1"; fight_keys[1] = "knife2"; fight_keys[2] = "knife3";
                    } else if (combat.weapon().name == "KATANA") {
                        fight_keys[0] = "sword1"; fight_keys[1] = "sword2"; fight_keys[2] = "sword3";
                    } else if (combat.weapon().name == "CHAINSAW") {
                        fight_keys[0] = "csaw1"; fight_keys[1] = "csaw2"; fight_keys[2] = "csaw3";
                    }
                    if (cj) {
                        cj->heading = cam_yaw;
                        cj->act(fight_keys[s_combo - 1]);
                    }

                    Vec3 punch_pt = walker.feet + Vec3{0.0f, 0.0f, 0.8f} + fwd * 1.4f;
                    if (auto target_ped = population.melee_target(walker.feet, cam_yaw)) {
                        bool down = (population.people[*target_ped].act == Act::Down);
                        Hit hit = down ? Hit::Kick : (s_combo == 1 ? Hit::Punch1 : (s_combo == 2 ? Hit::Punch2 : Hit::Punch3));
                        if (auto killed = population.damage(*target_ped, combat.weapon().damage * 2.0f, walker.feet, hit, true)) {
                            audio.play(Sfx::Punch, 0.8f);
                            if (*killed) {
                                police.crime(Crime::KillPed);
                                hud.message("Pedestrian down");
                            } else {
                                police.crime(Crime::HitPed);
                            }
                        }
                    }
                    for (auto& c : veh_mgr.cars) {
                        float dx = c.pos.x - punch_pt.x;
                        float dy = c.pos.y - punch_pt.y;
                        float dz = c.pos.z - punch_pt.z;
                        if (dx * dx + dy * dy + dz * dz < 4.0f && c.health > 0.0f) {
                            c.health = std::max(0.0f, c.health - combat.weapon().damage * 1.5f);
                            c.settled = false;
                            combat.effects.push_back(Effect{4, punch_pt, Vec3{0.0f, 0.0f, 1.8f}, 0.25f});
                            break;
                        }
                    }
                }
            }
        }

        combat.update(veh_mgr.cars, dt);
        combat.process_explosions(phys, world, veh_mgr.cars);
        for (const auto& exp : combat.take_explosions()) {
            audio.play_at(Sfx::Explosion, exp.pos, cam_pos, 450.0f);
            hud.damage(exp.damage_at(phys, world, walking_mode ? walker.feet : cam_pos), true);
            screen_shake = std::min(0.12f, screen_shake + 0.07f);
            for (size_t pi = 0; pi < population.people.size(); ++pi) {
                if (!population.people[pi].alive()) continue;
                float d_ped = exp.damage_at(phys, world, population.people[pi].walker.feet);
                if (d_ped > 0.0f) {
                    if (auto killed = population.damage(pi, d_ped, exp.pos, Hit::Blast, exp.player_caused)) {
                        if (*killed && exp.player_caused) {
                            police.crime(Crime::KillPed);
                        }
                    }
                }
            }
            population.alarm(exp.pos, 45.0f, true);
        }

        // NPC & Traffic AI update
        population.view = std::make_pair(cam_pos, fwd);
        veh_mgr.view = std::make_pair(cam_pos, fwd);
        population.wanted = police.stars;
        police.foot_arrest = population.arresting;

        Vec3 player_at = (driving_car.has_value() && *driving_car < veh_mgr.cars.size())
            ? veh_mgr.cars[*driving_car].pos
            : walker.feet;
        float player_speed = (driving_car.has_value() && *driving_car < veh_mgr.cars.size())
            ? std::abs(veh_mgr.cars[*driving_car].speed)
            : std::sqrt(walker.velocity.x * walker.velocity.x + walker.velocity.y * walker.velocity.y);

        if (streamer.area == 0) {
            if (auto n = names.entered(player_at)) {
                hud.message(*n);
            }
        }

        breakables.update(world, player_at, dt);

        if (!driving_car.has_value()) {
            for (const auto& got : pickups.update(player_at, dt)) {
                audio.play(got.type == PickupType::Money ? Sfx::Money : Sfx::Pickup, 0.6f);
                if (got.type == PickupType::Health) {
                    hud.health = 100.0f;
                    hud.message("HEALTH");
                } else if (got.type == PickupType::Armour) {
                    hud.armour = 100.0f;
                    hud.message("BODY ARMOUR");
                } else if (got.type == PickupType::Bribe) {
                    if (auto ev = police.lose_star()) {
                        hud.message("BRIBE - WANTED LEVEL " + std::to_string(ev->stars));
                    }
                } else if (got.type == PickupType::Weapon) {
                    if (auto name = combat.give(got.model_id, got.ammo)) {
                        hud.message(*name);
                    }
                } else if (got.type == PickupType::Money) {
                    hud.money += got.money;
                    hud.message("+$" + std::to_string(got.money));
                }
            }
        }

        // Despawn distant traffic, destroyed vehicles, and abandoned cars to continuously maintain ambient traffic flow
        veh_mgr.despawn_distant(player_at, driving_car, entering, exiting, 200.0f);

        police.cops_near = false;
        if (police.stars > 0 || police.heat > 0.05f) {
            for (const auto& p : population.people) {
                if (p.alive() && p.model < population.models.size() && population.models[p.model].gang == COP &&
                    distance(p.walker.feet, player_at) < 35.0f &&
                    visible(phys, world, p.walker.feet, player_at)) {
                    police.cops_near = true;
                    break;
                }
            }
            if (!police.cops_near) {
                for (size_t ci = 0; ci < veh_mgr.cars.size(); ++ci) {
                    if (is_cop(veh_mgr, ci) && (!driving_car.has_value() || *driving_car != ci) &&
                        distance(veh_mgr.cars[ci].pos, player_at) < 35.0f &&
                        visible(phys, world, veh_mgr.cars[ci].pos, player_at)) {
                        police.cops_near = true;
                        break;
                    }
                }
            }
        }

        if (police.stars > 0 && player_speed < 1.0f) {
            for (size_t ci = 0; ci < veh_mgr.cars.size(); ++ci) {
                auto& c = veh_mgr.cars[ci];
                if (!is_cop(veh_mgr, ci)) continue;
                if (c.driver == -1 && c.def_index < veh_mgr.defs.size()) {
                    int32_t model_id = veh_mgr.defs[c.def_index].id;
                    c.driver = population.cop_model(model_id);
                }
                float d_cop = distance(c.pos, player_at);
                if (d_cop < 18.0f && std::abs(c.speed) < 1.0f && (c.driver >= 0 || c.passenger >= 0)) {
                    if (cop_exit_ready(police.stars, true, true, d_cop, c.speed, visible(phys, world, c.pos, player_at))) {
                        population.cop_exit(c, ci, phys, world);
                    }
                }
            }
        }

        auto impacts = population.update(world, phys, gpu, veh_mgr, player_at, driving_car, dt);

        for (const auto& [snd_pos, snd_open] : population.door_sounds) {
            audio.play_at(snd_open ? Sfx::DoorOpen : Sfx::DoorClose, snd_pos, cam_pos, 35.0f);
        }
        population.door_sounds.clear();

        for (const auto& [shot_src, shot_dir] : population.shots) {
            audio.play_at(Sfx::Pistol, shot_src, cam_pos, 40.0f, 0.8f);
        }
        population.shots.clear();

        if (population.player_damage > 0.0f) {
            hud.damage(population.player_damage, true);
            audio.play(Sfx::Punch, 0.8f);
            population.player_damage = 0.0f;
        }

        for (const auto& [loot_pos, money, weapon_id] : population.take_dead_loot()) {
            if (money > 0) {
                pickups.drop_money(loot_pos, money);
            }
            if (weapon_id.has_value() && *weapon_id == 346) {
                pickups.drop_ped_gun(loot_pos);
            }
        }

        auto police_event = police.update(world, gpu, phys, veh_mgr, player_at, driving_car, population.paths, dt);
        if (police_event.has_value()) {
            if (police_event->type == PoliceEvent::Busted) {
                hud.message("BUSTED!");
            }
        }
        hud.stars = police.stars;

        float aspect = static_cast<float>(s_client_w) / static_cast<float>(std::max(1, s_client_h));
        float tan_y = std::tan(fov_y * 0.5f);
        ViewFrustum frustum{cam_pos, fwd, right, up, tan_y * aspect, tan_y};

        auto draws = streamer.frame(world, gpu, frustum, 12.0f);

        Mat4 proj_mat = projection_matrix(fov_y, aspect, 1.0f, streamer.lod_far);
        WeatherSky sky = weather_sys.update(timecyc, cam_pos, game_time, dt);

        for (size_t i = 0; i < veh_mgr.cars.size(); ++i) {
            if (driving_car.has_value() && *driving_car == i) {
                float throttle = 0.0f;
                if (is_key_down('W')) throttle += 1.0f;
                if (is_key_down('S')) throttle -= 1.0f;
                bool handbrake = is_key_down(VK_SPACE);
                veh_mgr.cars[i].update_lights(game_time, sky.rain, throttle, handbrake, dt);
            } else {
                veh_mgr.cars[i].update_lights(game_time, sky.rain, 0.0f, false, dt);
            }
        }

        float effective_fog_far = std::min(streamer.lod_far, sky.far_clip);
        float effective_fog_start = std::clamp(sky.fog_start, 0.0f, effective_fog_far - 10.0f);

        render_frame(
            s_client_w, s_client_h,
            proj_mat, view_mat,
            sky.sky_top, sky.sky_bottom,
            sky.ambient, sky.directional, sky.sun_dir,
            effective_fog_far, effective_fog_start,
            draws
        );

        glMatrixMode(GL_PROJECTION);
        glLoadMatrixf(proj_mat.data());
        glMatrixMode(GL_MODELVIEW);
        glLoadMatrixf(view_mat.data());
        fx.draw_water(cam_pos, game_time, sky.water, sky.light_mult);

        std::vector<Light> coronas;
        if (streamer.area == 0 && (streamer.hour >= 20 || streamer.hour < 6)) {
            coronas = frame_lights(streamer, draws, cam_pos, 300, traffic_light_defs);
        }
        auto siren_coronas = police.siren_lights(veh_mgr);
        coronas.insert(coronas.end(), siren_coronas.begin(), siren_coronas.end());
        fx.draw_lights(coronas, cam_pos, right, up);

        if (!veh_mgr.cars.empty() || veh_mgr.tire_fx.active_skid_points() > 0 || veh_mgr.tire_fx.active_particles() > 0) {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
            if (!veh_mgr.cars.empty()) {
                veh_mgr.render(sky.object_ambient, sky.directional, sky.sun_dir);
                veh_mgr.render_lights(cam_pos);
            }
            veh_mgr.render_tire_fx(cam_pos, sky.ambient);
        }

        {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());
            float breakable_ambient = (sky.ambient.x + sky.ambient.y + sky.ambient.z) / 3.0f;
            breakables.draw(world, streamer, breakable_ambient);
        }

        {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());
            pickups.draw(cam_pos);
        }

        {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);

            float ped_light = std::clamp(std::max({sky.ambient.x, sky.ambient.y, sky.ambient.z}), 0.25f, 1.0f);
            population.render(cam_pos, ped_light);
            population.render_drivers(veh_mgr.cars, driving_car, cam_pos, ped_light);
        }

        if (!driving_car.has_value() && walking_mode && cj) {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
            cj->render(walker.feet);
            combat.draw(hand_matrix, right, up);
        } else {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());
            combat.draw(std::nullopt, right, up);
        }

        if (driving_car.has_value() && *driving_car < veh_mgr.cars.size() && cj) {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
            cj->render_seated(veh_mgr.cars[*driving_car]);
        }

        if (sky.rain > 0.01f) {
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj_mat.data());
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(view_mat.data());
            weather_sys.render_rain(cam_pos, dt);
        }

        Vec3 at = cam_pos;
        float heading = cam_yaw;
        std::optional<float> speed_opt;
        if (driving_car.has_value() && *driving_car < veh_mgr.cars.size()) {
            const auto& c = veh_mgr.cars[*driving_car];
            at = c.pos;
            heading = c.yaw;
            speed_opt = c.speed;
        } else if (walking_mode) {
            at = walker.feet;
            heading = cam_yaw;
        }

        uint32_t hour = static_cast<uint32_t>(game_time) % 24;
        hud.minute = static_cast<uint32_t>((game_time - std::floor(game_time)) * 60.0f);
        char fps_buf[24];
        std::snprintf(fps_buf, sizeof(fps_buf), "FPS: %d", static_cast<int>(std::round(current_fps)));
        hud.fps_text = fps_buf;
        bool aiming_hud = (walking_mode && !driving_car.has_value() && (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0 && combat.weapon().clip > 0);
        hud.aiming = aiming_hud;
        hud.weapon_icon = combat.current_icon();
        hud.ammo = combat.ammo_label();
        hud.update(dt);

        if (!hud.paused) {
            hud.render(s_client_w, s_client_h, at, heading, hour, speed_opt, veh_mgr.cars);
        }

        SwapBuffers(hdc);

        ++frame_count;
        fps_timer += dt;
        if (fps_timer >= 0.5f) {
            current_fps = static_cast<float>(frame_count) / fps_timer;
            frame_count = 0;
            fps_timer = 0.0f;

            Vec3 query_pt = cam_pos;
            Vec3 disp_pos = cam_pos;
            if (driving_car.has_value() && *driving_car < veh_mgr.cars.size()) {
                query_pt = Vec3{veh_mgr.cars[*driving_car].pos.x, veh_mgr.cars[*driving_car].pos.y, veh_mgr.cars[*driving_car].pos.z + 2.0f};
                disp_pos = veh_mgr.cars[*driving_car].pos;
            } else if (walking_mode) {
                query_pt = Vec3{walker.feet.x, walker.feet.y, walker.feet.z + 1.0f};
                disp_pos = walker.feet;
            }

            auto g_hit = phys.ground_contact(world, query_pt, 50.0f);
            const char* mat_name = g_hit ? surface_name(g_hit->material) : "AIR";
            float ground_z = g_hit ? g_hit->height : 0.0f;

            wchar_t mode_str[128];
            if (driving_car.has_value() && *driving_car < veh_mgr.cars.size()) {
                const auto& car = veh_mgr.cars[*driving_car];
                float kmh = std::abs(car.speed) * 3.6f;
                const char* g_str = (car.current_gear == 0) ? "R" :
                                    (car.current_gear == 1) ? "1" :
                                    (car.current_gear == 2) ? "2" :
                                    (car.current_gear == 3) ? "3" :
                                    (car.current_gear == 4) ? "4" :
                                    (car.current_gear == 5) ? "5" : "6";
                const char* lt_str = car.headlights_active ? (car.manual_lights ? "LIGHTS:ON" : "LIGHTS:AUTO") : (car.manual_lights ? "LIGHTS:OFF" : "LIGHTS:DAY");
                swprintf_s(mode_str, L"DRIVE: %hs [G%hs] (%.0f km/h) [%hs] [%hs%hs]", car.name.c_str(), g_str, kmh, cj ? cj->clip.c_str() : "drive", lt_str, car.brake_lights_active ? " BRAKE" : "");
            } else if (entering.has_value()) {
                swprintf_s(mode_str, L"ENTER CAR: %hs", cj ? cj->clip.c_str() : "entering");
            } else if (exiting.has_value()) {
                swprintf_s(mode_str, L"EXIT CAR: %hs", cj ? cj->clip.c_str() : "exiting");
            } else if (walking_mode) {
                if (cj) {
                    swprintf_s(mode_str, L"WALK: %hs [%hs %hs]", cj->clip.c_str(), combat.weapon().name.c_str(), combat.ammo_text().c_str());
                } else {
                    swprintf_s(mode_str, L"WALK [%hs %hs]", combat.weapon().name.c_str(), combat.ammo_text().c_str());
                }
            } else {
                wcscpy_s(mode_str, L"FLY");
            }

            uint32_t cur_hour = static_cast<uint32_t>(game_time) % 24;
            uint32_t cur_min = static_cast<uint32_t>((game_time - std::floor(game_time)) * 60.0f) % 60;
            const char* rain_str = (sky.rain > 0.05f) ? " [RAIN]" : "";
            const char* time_flow_str = time_advancing ? " >" : "";

            wchar_t title_buf[350];
            swprintf_s(
                title_buf,
                L"sa-cpp [%s] | [%02u:%02u%hs %hs%hs] | %.0f FPS | Mat: %hs (G: %.1fm) | Pos: %.0f %.0f %.0f | Drawn: %zu | Dist: x%.2f",
                mode_str,
                cur_hour, cur_min, time_flow_str, sky.name.data(), rain_str,
                current_fps,
                mat_name,
                ground_z,
                disp_pos.x,
                disp_pos.y,
                disp_pos.z,
                draws.size(),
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
