#include "sa/cj.hpp"
#include "sa/car.hpp"
#include "sa/dat.hpp"
#include "sa/img.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <iostream>

namespace sa {

namespace {

constexpr float MOVE_BLEND_TIME = 0.18f;

static bool str_iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

static std::array<std::string, 4> driving_family(bool low, uint32_t flags, float skill, float speed) {
    if (low) return {"car_lsit", "drive_lo_l", "drive_lo_r", "car_lb"};
    if (flags & 4) return {"kart_drive", "kart_l", "kart_r", "kart_lb"};
    if (flags & 8) return {"drive_truck", "drive_truck_l", "drive_truck_r", "drive_truck_back"};
    if (skill < 50.0f) {
        if (speed <= 20.0f) return {"car_sit_weak", "drive_l_weak_slow", "drive_r_weak_slow", "car_lb_weak"};
        return {"car_sit_weak", "drive_l_weak", "drive_r_weak", "car_lb_weak"};
    } else if (skill < 100.0f) {
        if (speed <= 20.0f) return {"car_sit", "drive_l_slow", "drive_r_slow", "car_lb"};
        return {"car_sit", "drive_l", "drive_r", "car_lb"};
    } else {
        if (speed <= 20.0f) return {"car_sit_pro", "drive_l_pro_slow", "drive_r_pro_slow", "car_lb_pro"};
        return {"car_sit_pro", "drive_l_pro", "drive_r_pro", "car_lb_pro"};
    }
}

static bool overlay_image(Image& base, const Image& clothing) {
    if (base.w != clothing.w || base.h != clothing.h || base.rgba.size() != clothing.rgba.size()) {
        return false;
    }
    for (size_t i = 0; i < base.rgba.size(); i += 4) {
        if (clothing.rgba[i + 3] != 0) {
            base.rgba[i + 0] = clothing.rgba[i + 0];
            base.rgba[i + 1] = clothing.rgba[i + 1];
            base.rgba[i + 2] = clothing.rgba[i + 2];
            base.rgba[i + 3] = clothing.rgba[i + 3];
        }
    }
    base.alpha = false;
    for (size_t i = 3; i < base.rgba.size(); i += 4) {
        if (base.rgba[i] != 255) {
            base.alpha = true;
            break;
        }
    }
    return true;
}

static std::optional<Image> load_txd_image(ImgArchive& img, std::string_view dict_name, std::string_view tex_name) {
    std::string path = std::string(dict_name) + ".txd";
    auto data = img.read(path);
    if (!data) return std::nullopt;
    auto images = parse_txd(*data);
    if (!images) return std::nullopt;
    for (auto& im : *images) {
        if (str_iequals(im.name, tex_name)) {
            return std::move(im);
        }
    }
    return std::nullopt;
}

static Vec2 centroid_xy(const std::vector<Vec3>& verts) {
    if (verts.empty()) return {0.0f, 0.0f};
    double sx = 0.0, sy = 0.0;
    for (const auto& v : verts) {
        sx += v.x;
        sy += v.y;
    }
    return Vec2{static_cast<float>(sx / verts.size()), static_cast<float>(sy / verts.size())};
}

}

std::optional<Cj> Cj::load(const std::filesystem::path& root, GlGpu& gpu) {
    auto img_path = resolve_path(root, "models/player.img");
    if (!img_path) return std::nullopt;

    auto img = ImgArchive::open(*img_path);
    if (!img) return std::nullopt;

    auto torso_img = load_txd_image(*img, "player_torso", "torso");
    auto vest_img = load_txd_image(*img, "vest", "vest");
    if (!torso_img || !vest_img) return std::nullopt;

    overlay_image(*torso_img, *vest_img);
    uint32_t torso_handle = gpu.texture(*torso_img);

    auto face_img = load_txd_image(*img, "player_face", "face");
    auto legs_img = load_txd_image(*img, "jeansdenim", "legs");
    auto feet_img = load_txd_image(*img, "sneakerbincblk", "sneakerbincblk");
    if (!face_img || !legs_img || !feet_img) return std::nullopt;

    uint32_t head_handle = gpu.texture(*face_img);
    uint32_t legs_handle = gpu.texture(*legs_img);
    uint32_t feet_handle = gpu.texture(*feet_img);

    struct PartDesc {
        const char* dff;
        uint32_t tex;
    };
    PartDesc outfit[5] = {
        {"vest", torso_handle},
        {"head", head_handle},
        {"hands", torso_handle},
        {"jeans", legs_handle},
        {"sneaker", feet_handle}
    };

    std::vector<CjPart> parts;
    parts.reserve(5);

    for (const auto& desc : outfit) {
        std::string dff_name = std::string(desc.dff) + ".dff";
        auto dff_data = img->read(dff_name);
        if (!dff_data) return std::nullopt;

        auto ped = Ped::load(*dff_data);
        if (!ped) return std::nullopt;

        std::vector<size_t> offsets;
        offsets.push_back(0);
        for (const auto& g : ped->geometries) {
            offsets.push_back(offsets.back() + g.pos.size());
        }

        parts.push_back(CjPart{std::move(*ped), desc.tex, std::move(offsets)});
    }

    auto ifp_path = resolve_path(root, "anim/ped.ifp");
    if (!ifp_path) return std::nullopt;

    std::ifstream ifp_file(*ifp_path, std::ios::binary);
    if (!ifp_file.is_open()) return std::nullopt;
    std::vector<uint8_t> ifp_data((std::istreambuf_iterator<char>(ifp_file)), std::istreambuf_iterator<char>());

    auto pkg = parse_ifp(ifp_data);
    if (!pkg) return std::nullopt;

    std::unordered_map<std::string, Animation> clips;
    auto find_anim = [&](const char* key, std::initializer_list<const char*> names) {
        for (const char* name : names) {
            for (const auto& a : pkg->animations) {
                if (str_iequals(a.name, name)) {
                    clips[key] = a;
                    return;
                }
            }
        }
    };

    find_anim("idle", {"idle_stance", "walk_civi"});
    find_anim("walk", {"walk_player", "walk_civi"});
    find_anim("run", {"run_player", "run_civi"});
    find_anim("sprint", {"sprint_civi", "sprint_panic"});
    find_anim("crouch", {"WEAPON_crouch"});
    find_anim("crouch_walk", {"GunCrouchFwd"});
    find_anim("jump", {"JUMP_glide"});
    find_anim("jump_launch", {"JUMP_launch"});
    find_anim("jump_launch_r", {"JUMP_launch_R"});
    find_anim("jump_land", {"JUMP_land"});
    find_anim("fall", {"FALL_glide"});
    find_anim("fall_land", {"FALL_land"});

    find_anim("aim", {"Gun_stand"});
    find_anim("gun_fwd", {"GunMove_FWD"});
    find_anim("gun_bwd", {"GunMove_BWD"});
    find_anim("gun_l", {"GunMove_L"});
    find_anim("gun_r", {"GunMove_R"});
    find_anim("fight1", {"FightA_1"});
    find_anim("fight2", {"FightA_2"});
    find_anim("fight3", {"FightA_3"});
    find_anim("fightg", {"FightA_G"});
    find_anim("hit", {"HIT_front"});
    find_anim("swim", {"Swim_Tread", "Swim_Breast"});
    find_anim("swim_idle", {"Swim_Tread"});
    find_anim("swim_under", {"Swim_Under"});

    find_anim("car_align_l", {"CAR_align_LHS"});
    find_anim("car_align_r", {"CAR_align_RHS"});
    find_anim("car_open_l", {"CAR_open_LHS"});
    find_anim("car_open_r", {"CAR_open_RHS"});
    find_anim("car_getin_l", {"CAR_getin_LHS"});
    find_anim("car_getin_r", {"CAR_getin_RHS"});
    find_anim("car_close_l", {"CAR_closedoor_LHS"});
    find_anim("car_close_r", {"CAR_closedoor_RHS"});
    find_anim("car_getout_l", {"CAR_getout_LHS"});
    find_anim("car_getout_r", {"CAR_getout_RHS"});
    find_anim("car_close_out_l", {"CAR_close_LHS"});
    find_anim("car_close_out_r", {"CAR_close_RHS"});
    find_anim("pullout", {"CAR_pullout_LHS"});
    find_anim("pullout_r", {"CAR_pullout_RHS"});

    auto anim_img_path = resolve_path(root, "anim/anim.img");
    if (anim_img_path) {
        if (auto archive = ImgArchive::open(*anim_img_path)) {
            struct IfpLoad {
                const char* file;
                const char* key;
                const char* anim_name;
            };
            static const IfpLoad s_anim_loads[] = {
                {"colt45.ifp", "aim_handgun", "colt45_fire_2hands"},
                {"colt45.ifp", "duck_handgun", "colt45_crouchfire"},
                {"silenced.ifp", "aim_silenced", "Silence_fire"},
                {"silenced.ifp", "duck_silenced", "SilenceCrouchFire"},
                {"python.ifp", "aim_deagle", "python_fire"},
                {"python.ifp", "duck_deagle", "python_crouchfire"},
                {"shotgun.ifp", "aim_shotgun", "shotgun_fire"},
                {"shotgun.ifp", "duck_shotgun", "shotgun_crouchfire"},
                {"buddy.ifp", "aim_buddy", "buddy_fire"},
                {"buddy.ifp", "duck_buddy", "buddy_crouchfire"},
                {"uzi.ifp", "aim_uzi", "UZI_fire"},
                {"uzi.ifp", "duck_uzi", "UZI_crouchfire"},
                {"rifle.ifp", "aim_rifle", "RIFLE_fire"},
                {"rifle.ifp", "duck_rifle", "RIFLE_crouchfire"},
                {"baseball.ifp", "bat1", "Bat_1"},
                {"baseball.ifp", "bat2", "Bat_2"},
                {"baseball.ifp", "bat3", "Bat_3"},
                {"knife.ifp", "knife1", "knife_1"},
                {"knife.ifp", "knife2", "knife_2"},
                {"knife.ifp", "knife3", "knife_3"},
                {"sword.ifp", "sword1", "sword_1"},
                {"sword.ifp", "sword2", "sword_2"},
                {"sword.ifp", "sword3", "sword_3"},
                {"chainsaw.ifp", "csaw1", "CSAW_1"},
                {"chainsaw.ifp", "csaw2", "CSAW_2"},
                {"chainsaw.ifp", "csaw3", "CSAW_3"},
                {"swim.ifp", "swim", "Swim_Breast"},
                {"swim.ifp", "swim_idle", "Swim_Tread"},
                {"swim.ifp", "swim_under", "Swim_Under"}
            };
            for (const auto& item : s_anim_loads) {
                if (auto bytes = archive->read(item.file)) {
                    if (auto ifp_pkg = parse_ifp(*bytes)) {
                        for (const auto& a : ifp_pkg->animations) {
                            if (str_iequals(a.name, item.anim_name)) {
                                clips[item.key] = a;
                                break;
                            }
                        }
                    }
                }
            }
        }
    }

    std::unordered_map<int32_t, std::array<float, 2>> gun_loop_starts;
    auto weapon_dat_path = resolve_path(root, "data/weapon.dat");
    if (weapon_dat_path) {
        std::ifstream f(*weapon_dat_path);
        std::string line;
        while (std::getline(f, line)) {
            std::istringstream ls{line};
            std::vector<std::string> fields;
            std::string tok;
            while (ls >> tok) fields.push_back(tok);
            if (fields.size() > 23 && fields[0] == "$" && fields[14] == "1") {
                try {
                    int32_t model = std::stoi(fields[5]);
                    float stand = std::stof(fields[18]);
                    float duck = std::stof(fields[21]);
                    gun_loop_starts[model] = {stand / 30.0f, duck / 30.0f};
                } catch (...) {}
            }
        }
    }

    const char* driving_keys[] = {
        "car_lsit", "car_sit_weak", "car_sit_pro", "drive_l", "drive_r", "drive_lo_l", "drive_lo_r",
        "drive_l_weak", "drive_r_weak", "drive_l_pro", "drive_r_pro", "car_lb", "car_lb_weak", "car_lb_pro",
        "drive_l_slow", "drive_r_slow", "drive_l_weak_slow", "drive_r_weak_slow", "drive_l_pro_slow", "drive_r_pro_slow",
        "drive_truck", "drive_truck_l", "drive_truck_r", "drive_truck_back", "kart_drive", "kart_l", "kart_r", "kart_lb",
        "car_sit"
    };
    for (const char* k : driving_keys) {
        find_anim(k, {k});
    }

    std::vector<Vec3> all_bind;
    for (const auto& p : parts) {
        auto b = p.ped.bind_pose();
        all_bind.insert(all_bind.end(), b.begin(), b.end());
    }

    float min_z = 1e9f;
    for (const auto& v : all_bind) {
        if (v.z < min_z) min_z = v.z;
    }
    float lift = -min_z;
    Vec2 bind_xy = centroid_xy(all_bind);

    Cj cj;
    cj.parts = std::move(parts);
    cj.clips = std::move(clips);
    cj.clip = "idle";
    cj.t = 0.0f;
    cj.heading = 0.0f;
    cj.lift = lift;
    cj.bind_xy = bind_xy;
    cj.blend_t = MOVE_BLEND_TIME;
    cj.gait = "idle";
    cj.gun_loop_starts = std::move(gun_loop_starts);

    return cj;
}

void Cj::transition(std::string_view new_clip, float time) {
    if (clip == new_clip) return;
    hand_blend_from = hand_model_matrix();
    blend_from = posed();
    blend_t = 0.0f;
    clip = std::string(new_clip);
    t = time;
}

void Cj::update(Vec2 vel, float dt) {
    float speed = std::sqrt(vel.x * vel.x + vel.y * vel.y);
    std::string_view new_gait = "idle";
    if (speed >= 7.0f) new_gait = "sprint";
    else if (speed >= 3.0f) new_gait = "run";
    else if (speed >= 0.3f) new_gait = "walk";

    if (clips.find(std::string(new_gait)) == clips.end()) {
        new_gait = "idle";
    }

    gait = std::string(new_gait);
    movement_speed = speed;

    if (motion_key == "idle" && !action.has_value()) {
        transition(gait, 0.0f);
        auto it = clips.find(clip);
        if (it != clips.end()) {
            t = std::fmod(t + dt, it->second.duration());
        }
    }

    blend_t = std::min(blend_t + std::max(0.0f, dt), MOVE_BLEND_TIME);

    if (speed > 0.3f) {
        float want = std::atan2(vel.y, vel.x);
        float d = want - heading;
        constexpr float PI = 3.14159265f;
        constexpr float TAU = 6.2831853f;
        while (d > PI) d -= TAU;
        while (d < -PI) d += TAU;
        heading += d * std::min(1.0f, 12.0f * dt);
    }
}

void Cj::stop_aim() {
    if (aim_overlay.has_value()) {
        hand_blend_from = hand_model_matrix();
        blend_from = posed();
        blend_t = 0.0f;
        aim_overlay = std::nullopt;
        recoil_timer = 0.0f;
    }
    aim_pitch = 0.0f;
}

void Cj::movement_pose(bool crouched, bool airborne, float dt) {
    movement_pose_with_depth(crouched, airborne, false, false, dt);
}

void Cj::movement_pose_with_depth(bool crouched, bool airborne, bool swimming, bool underwater, float dt) {
    aim_pitch += (0.0f - aim_pitch) * std::min(1.0f, 15.0f * dt);

    bool landed = jump_airborne && !airborne && !swimming;
    jump_airborne = airborne && !swimming;
    if (swimming) {
        jump_pending = false;
        jump_launched = false;
    }

    if (landed) {
        const char* land_key = (movement_speed > 3.0f) ? "jump_land" : "fall_land";
        jump_launched = false;
        if (!action.has_value()) {
            act(land_key);
        }
    }

    if (action.has_value()) {
        aim_overlay = std::nullopt;
        recoil_timer = 0.0f;
        action_t += std::max(0.0f, dt);
        auto it = clips.find(*action);
        float dur = (it != clips.end()) ? it->second.duration() : 0.0f;
        if (*action == "die") {
            clip = *action;
            t = std::min(action_t, dur);
            return;
        }
        if (!swimming && action_t < dur) {
            clip = *action;
            t = action_t;
            return;
        }
        action = std::nullopt;
        motion_key = "idle";
        transition(gait, 0.0f);
    }

    std::string key = "idle";
    if (swimming) {
        if (underwater && clips.find("swim_under") != clips.end()) {
            key = "swim_under";
        } else if (movement_speed < 0.3f && clips.find("swim_idle") != clips.end()) {
            key = "swim_idle";
        } else {
            key = "swim";
        }
    } else if (airborne) {
        key = (jump_launched || clips.find("fall") == clips.end()) ? "jump" : "fall";
    } else if (crouched) {
        key = (movement_speed > 0.3f) ? "crouch_walk" : "crouch";
    } else {
        if (motion_key != "idle") {
            motion_key = "idle";
            transition(gait, 0.0f);
        }
        aim_overlay = std::nullopt;
        recoil_timer = 0.0f;
        return;
    }

    auto it = clips.find(key);
    if (it == clips.end() && swimming) {
        if (clips.find("swim_idle") != clips.end()) {
            key = "swim_idle";
            it = clips.find(key);
        } else if (clips.find("swim") != clips.end()) {
            key = "swim";
            it = clips.find(key);
        } else if (clips.find(gait) != clips.end()) {
            key = gait;
            it = clips.find(key);
        } else if (clips.find("idle") != clips.end()) {
            key = "idle";
            it = clips.find(key);
        }
    }

    if (it != clips.end()) {
        float anim_duration = it->second.duration();
        if (anim_duration > 0.0f) {
            if (motion_key != key) {
                motion_t = 0.0f;
                motion_key = key;
            }
            transition(key, motion_t);
            if (key == "crouch" || key == "jump" || key == "fall") {
                motion_t = std::min(motion_t + dt, anim_duration);
            } else {
                motion_t = std::fmod(motion_t + dt, anim_duration);
            }
            t = motion_t;
        }
    }
    aim_overlay = std::nullopt;
    recoil_timer = 0.0f;
}

bool Cj::act(std::string_view key_sv) {
    aim_overlay = std::nullopt;
    recoil_timer = 0.0f;
    std::string key(key_sv);
    if (key.rfind("jump_launch", 0) != 0) {
        jump_pending = false;
    }
    if (clips.find(key) == clips.end()) return false;
    motion_key = "idle";
    action = key;
    action_t = 0.0f;
    transition(key, 0.0f);
    clip = key;
    t = 0.0f;
    return true;
}

bool Cj::jump_active() const {
    if (jump_pending || jump_airborne) return true;
    if (action.has_value()) {
        if (action->rfind("jump_", 0) == 0 || *action == "fall_land") return true;
    }
    return false;
}

void Cj::reset_pose() {
    driving = DriveBlend{};
    jump_pending = false;
    jump_airborne = false;
    jump_launched = false;
    action = std::nullopt;
    action_t = 0.0f;
    motion_key = "idle";
    gait = "idle";
    clip = "idle";
    t = 0.0f;
    blend_from = std::nullopt;
    hand_blend_from = std::nullopt;
    blend_t = MOVE_BLEND_TIME;
    aim_overlay = std::nullopt;
    aim_time = 0.2f;
    aim_pitch = 0.0f;
    recoil_timer = 0.0f;
    recoil_duration = 0.0f;
}

size_t Cj::footstep_events_since(std::string_view previous_clip, float previous_time) const {
    if (previous_clip != clip) return 0;
    if (clip != "walk" && clip != "run" && clip != "sprint" && clip != "crouch_walk") return 0;
    auto it = clips.find(clip);
    if (it == clips.end()) return 0;
    float cycle = it->second.duration();
    if (!std::isfinite(previous_time) || !std::isfinite(t) || cycle <= 0.0f) return 0;
    float previous = std::fmod(std::fmod(previous_time, cycle) + cycle, cycle);
    float current = std::fmod(std::fmod(t, cycle) + cycle, cycle);
    bool wrapped = current < previous;
    float ev1 = cycle / 15.0f;
    float ev2 = cycle * 8.0f / 15.0f;
    size_t count = 0;
    for (float ev : {ev1, ev2}) {
        if (wrapped) {
            if (ev > previous || current >= ev) count++;
        } else {
            if (ev > previous && ev <= current) count++;
        }
    }
    return count;
}

void Cj::aim_pose(float f, float r, float dt) {
    std::string key;
    if (std::abs(f) < 0.1f && std::abs(r) < 0.1f) {
        key = "aim";
    } else if (std::abs(f) >= std::abs(r)) {
        key = (f > 0.0f) ? "gun_fwd" : "gun_bwd";
    } else {
        key = (r > 0.0f) ? "gun_r" : "gun_l";
    }
    auto it = clips.find(key);
    if (it == clips.end()) {
        key = "aim";
        it = clips.find(key);
        if (it == clips.end()) return;
    }
    float d = it->second.duration();
    action = std::nullopt;
    blend_t = std::min(blend_t + std::max(0.0f, dt), MOVE_BLEND_TIME);
    if (motion_key != key) {
        motion_key = key;
        motion_t = 0.0f;
        transition(key, 0.0f);
    }
    if (d > 0.0f) {
        motion_t = std::fmod(motion_t + dt, d);
    }
    t = motion_t;
}

void Cj::trigger_fire_recoil(int32_t model_id, bool crouched, float custom_duration) {
    (void)model_id;
    (void)crouched;
    recoil_timer = (custom_duration > 0.0f) ? custom_duration : 0.22f;
    recoil_duration = recoil_timer;
}

void Cj::aim_weapon_stance(int32_t model, float f, float r, bool crouched, float dt) {
    const char* key = "aim";
    switch (model) {
        case 346: case 352: case 372: key = "aim_handgun"; break;
        case 347: key = "aim_silenced"; break;
        case 348: key = "aim_deagle"; break;
        case 349: key = "aim_shotgun"; break;
        case 350: key = "aim_handgun"; break;
        case 351: key = "aim_buddy"; break;
        case 353: key = "aim_uzi"; break;
        case 355: case 356: key = "aim_rifle"; break;
        case 357: case 358: key = "aim_rifle"; break;
        default: key = "aim"; break;
    }
    if (crouched) {
        action = std::nullopt;
        std::string move_key = (movement_speed > 0.3f) ? "crouch_walk" : "crouch";
        auto it = clips.find(move_key);
        if (it != clips.end()) {
            float anim_dur = it->second.duration();
            if (motion_key != move_key) {
                motion_key = move_key;
                motion_t = 0.0f;
                transition(move_key, 0.0f);
            }
            if (move_key == "crouch") {
                motion_t = std::min(motion_t + dt, anim_dur);
            } else {
                motion_t = std::fmod(motion_t + dt, anim_dur);
            }
            t = motion_t;
        }
        blend_t = std::min(blend_t + std::max(0.0f, dt), MOVE_BLEND_TIME);
        if (std::string_view(key) == "aim_handgun") key = "duck_handgun";
        else if (std::string_view(key) == "aim_silenced") key = "duck_silenced";
        else if (std::string_view(key) == "aim_deagle") key = "duck_deagle";
        else if (std::string_view(key) == "aim_shotgun") key = "duck_shotgun";
        else if (std::string_view(key) == "aim_buddy") key = "duck_buddy";
        else if (std::string_view(key) == "aim_uzi") key = "duck_uzi";
        else if (std::string_view(key) == "aim_rifle") key = "duck_rifle";
    } else {
        aim_pose(f, r, dt);
    }
    if (clips.find(key) != clips.end() && std::string_view(key) != "aim") {
        aim_overlay = key;
    } else {
        aim_overlay = std::nullopt;
    }

    float base_aim_time = 0.2f;
    auto loop_it = gun_loop_starts.find(model);
    if (loop_it != gun_loop_starts.end()) {
        base_aim_time = loop_it->second[crouched ? 1 : 0];
    }

    if (recoil_timer > 0.0f) {
        recoil_timer = std::max(0.0f, recoil_timer - dt);
        if (recoil_timer > 0.0f) {
            float progress = 1.0f - (recoil_timer / std::max(1e-4f, recoil_duration));
            aim_time = base_aim_time + progress * 0.28f;
        } else {
            aim_time = base_aim_time;
        }
    } else {
        aim_time = base_aim_time;
    }
}

std::optional<AimRotation> Cj::handgun_adjustment() const {
    if (!aim_overlay.has_value()) return std::nullopt;
    const std::string& key = *aim_overlay;
    if (!key.starts_with("aim_") && !key.starts_with("duck_")) return std::nullopt;
    if (parts.empty()) return std::nullopt;

    const Animation* base_anim = nullptr;
    auto base_it = clips.find(clip);
    if (base_it != clips.end()) base_anim = &base_it->second;
    std::optional<std::pair<const Animation*, float>> base_opt;
    if (base_anim) base_opt = std::make_pair(base_anim, t);

    const Animation* over_anim = nullptr;
    auto over_it = clips.find(key);
    if (over_it != clips.end()) over_anim = &over_it->second;
    std::optional<std::pair<const Animation*, float>> over_opt;
    if (over_anim) over_opt = std::make_pair(over_anim, aim_time);

    auto hand = parts[0].ped.bone_matrix(24, base_opt, over_opt, std::nullopt);
    if (!hand) return std::nullopt;

    float horizontal = std::sqrt(hand->m[0] * hand->m[0] + hand->m[1] * hand->m[1]);
    float yaw = std::atan2(hand->m[0], hand->m[1]);
    float pitch = std::clamp(aim_pitch, -1.2f, 1.2f) - std::atan2(hand->m[2], horizontal);
    return AimRotation{3, yaw, pitch};
}

std::optional<Mat4> Cj::hand_model_matrix() const {
    const Animation* base_anim = nullptr;
    auto base_it = clips.find(clip);
    if (base_it != clips.end()) base_anim = &base_it->second;
    std::optional<std::pair<const Animation*, float>> base_opt;
    if (base_anim) base_opt = std::make_pair(base_anim, t);

    std::optional<std::pair<const Animation*, float>> over_opt;
    if (aim_overlay.has_value()) {
        auto over_it = clips.find(*aim_overlay);
        if (over_it != clips.end()) over_opt = std::make_pair(&over_it->second, aim_time);
    }

    auto aim_adj = handgun_adjustment();

    std::optional<Mat4> hand_opt;
    for (const auto& p : parts) {
        hand_opt = p.ped.bone_matrix(24, base_opt, over_opt, aim_adj);
        if (hand_opt) break;
    }
    if (!hand_opt) return std::nullopt;
    Mat4 hand = *hand_opt;

    auto raw = raw_posed();
    std::vector<Vec3> flat;
    for (const auto& part_verts : raw) {
        flat.insert(flat.end(), part_verts.begin(), part_verts.end());
    }

    if (motion_key != "driving" && clip != "car_sit" && clip != "car_lsit" && !clip.ends_with("_pedal")) {
        if (!flat.empty()) {
            if (clip.rfind("car_getout_", 0) == 0) {
                Vec3 root{0.0f, 0.0f, 0.0f};
                auto it = clips.find(clip);
                if (it != clips.end()) {
                    for (const auto& bone : it->second.bones) {
                        if (bone.bone_id == 0 || str_iequals(bone.name, "root")) {
                            auto kf = sample_bone(bone, 0.0f);
                            if (kf && kf->translation) root = *kf->translation;
                            break;
                        }
                    }
                }
                hand.m[12] -= root.x;
                hand.m[13] -= root.y;
            } else if (!clip.starts_with("ledge_")) {
                Vec2 c = centroid_xy(flat);
                hand.m[12] -= (c.x - bind_xy.x);
                hand.m[13] -= (c.y - bind_xy.y);
            }
        }
    }

    if (clip == "crouch" || clip == "crouch_walk" || clip == "die" || clip == "climb_pull" || clip == "climb_stand") {
        float floor_z = 1e9f;
        for (const auto& v : flat) {
            if (v.z < floor_z) floor_z = v.z;
        }
        if (floor_z < 1e8f) {
            hand.m[14] -= (floor_z + lift);
        }
    }

    if (hand_blend_from.has_value()) {
        float x = std::clamp(blend_t / MOVE_BLEND_TIME, 0.0f, 1.0f);
        float amount = x * x * (3.0f - 2.0f * x);
        const Mat4& old = *hand_blend_from;
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 3; ++row) {
                hand.m[col * 4 + row] = old.m[col * 4 + row] + (hand.m[col * 4 + row] - old.m[col * 4 + row]) * amount;
            }
        }
        auto unit = [](Vec3 v) -> Vec3 {
            float n = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            if (n < 1e-6f) n = 1e-6f;
            return {v.x / n, v.y / n, v.z / n};
        };
        Vec3 x_axis = unit({hand.m[0], hand.m[1], hand.m[2]});
        Vec3 y_axis = {hand.m[4], hand.m[5], hand.m[6]};
        float dot = x_axis.x * y_axis.x + x_axis.y * y_axis.y + x_axis.z * y_axis.z;
        y_axis = unit({y_axis.x - x_axis.x * dot, y_axis.y - x_axis.y * dot, y_axis.z - x_axis.z * dot});
        Vec3 z_axis = {
            x_axis.y * y_axis.z - x_axis.z * y_axis.y,
            x_axis.z * y_axis.x - x_axis.x * y_axis.z,
            x_axis.x * y_axis.y - x_axis.y * y_axis.x
        };
        hand.m[0] = x_axis.x; hand.m[1] = x_axis.y; hand.m[2] = x_axis.z;
        hand.m[4] = y_axis.x; hand.m[5] = y_axis.y; hand.m[6] = y_axis.z;
        hand.m[8] = z_axis.x; hand.m[9] = z_axis.y; hand.m[10] = z_axis.z;
    }

    return hand;
}

std::optional<Mat4> Cj::weapon_matrix(Vec3 feet) const {
    auto hand = hand_model_matrix();
    if (!hand) return std::nullopt;
    Mat4 body = matrix(feet);
    return mat_mul(body, *hand);
}

void Cj::sit_pose(float car_yaw, float dt) {
    aim_overlay = std::nullopt;
    recoil_timer = 0.0f;
    heading = car_yaw;
    action = std::nullopt;
    blend_t = std::min(blend_t + std::max(0.0f, dt), MOVE_BLEND_TIME);
    if (clips.find("car_sit") != clips.end()) {
        if (motion_key != "car_sit") {
            motion_key = "car_sit";
            transition("car_sit", 0.0f);
        }
        t = 0.0f;
    }
}

void Cj::snap_sit(float car_yaw) {
    driving = DriveBlend{};
    heading = car_yaw;
    action = std::nullopt;
    motion_key = "car_sit";
    clip = "car_sit";
    t = 0.0f;
    blend_from = std::nullopt;
    hand_blend_from = std::nullopt;
    blend_t = MOVE_BLEND_TIME;
    aim_overlay = std::nullopt;
    recoil_timer = 0.0f;
}

void Cj::car_entry_pose(std::string_view key, float h, float time, float dt) {
    aim_overlay = std::nullopt;
    heading = h;
    action = std::nullopt;
    motion_key = key;
    blend_t = std::min(blend_t + std::max(0.0f, dt), MOVE_BLEND_TIME);
    auto it = clips.find(std::string(key));
    if (it != clips.end()) {
        transition(key, 0.0f);
        float d = it->second.duration();
        if (d <= 0.0f) d = 0.1f;
        t = (key == "walk") ? std::fmod(time, d) : std::min(time, d);
    }
}

void Cj::car_exit_pose(std::string_view key, float h, float time, float dt) {
    car_entry_pose(key, h, time, dt);
}

std::optional<float> Cj::car_clip_duration(std::string_view key) const {
    auto it = clips.find(std::string(key));
    if (it != clips.end()) {
        return it->second.duration();
    }
    return std::nullopt;
}

std::optional<std::vector<std::pair<float, std::array<Vec3, 2>>>> Cj::climb_collision_track(std::string_view key) const {
    auto it = clips.find(std::string(key));
    if (it == clips.end()) return std::nullopt;
    if (parts.empty()) return std::nullopt;
    const auto& anim = it->second;
    const auto& ped = parts[0].ped;
    float d = anim.duration();
    std::vector<std::pair<float, std::array<Vec3, 2>>> result;
    result.reserve(121);
    for (int i = 0; i <= 120; ++i) {
        float time_val = d * static_cast<float>(i) / 120.0f;
        auto chest_mat = ped.bone_matrix(4, std::make_pair(&anim, time_val));
        auto head_mat = ped.bone_matrix(5, std::make_pair(&anim, time_val));
        if (!chest_mat || !head_mat) return std::nullopt;
        Vec3 chest_pos{chest_mat->m[12], chest_mat->m[13], chest_mat->m[14]};
        Vec3 head_pos{head_mat->m[12], head_mat->m[13], head_mat->m[14]};
        result.push_back({time_val, {chest_pos, head_pos}});
    }
    return result;
}

void Cj::climb_pose(std::string_view key, float h, float time, float dt) {
    car_entry_pose(key, h, time, dt);
    if (key == "ledge_finish") {
        blend_from = std::nullopt;
        hand_blend_from = std::nullopt;
        blend_t = MOVE_BLEND_TIME;
    }
}

void Cj::driving_pose(const Car& car, float gas, float skill, float dt) {
    aim_overlay = std::nullopt;
    recoil_timer = 0.0f;
    if (!std::isfinite(dt) || dt <= 0.0f) return;
    float speed = std::sqrt(car.speed * car.speed + car.lateral_speed * car.lateral_speed + car.vertical_speed * car.vertical_speed);
    bool low = (car.handling.model_flags & 0x800) != 0 || (car.handling.handling_flags & 0x800) != 0 || car.model.half.z < 0.65f;
    uint32_t flags = static_cast<uint32_t>(car.handling.handling_flags);
    auto family = driving_family(low, flags, skill, speed);

    for (const auto& k : family) {
        if (clips.find(k) == clips.end()) {
            sit_pose(car.yaw, dt);
            return;
        }
    }

    heading = car.yaw;
    action = std::nullopt;
    if (motion_key != "driving") {
        driving = DriveBlend{};
    }
    transition(family[0], 0.0f);
    motion_key = "driving";
    blend_t = std::min(blend_t + dt, MOVE_BLEND_TIME);
    t = 0.0f;

    bool reverse = (gas < 0.0f && car.speed < 0.5f && !low);
    float angle = std::clamp(std::abs(car.steer) * 1.639344215f, 0.0f, 1.0f);

    for (size_t i = 0; i < 3; ++i) {
        if (driving.keys[i] != family[i + 1]) {
            driving.keys[i] = family[i + 1];
            driving.weights[i] = 0.0f;
            driving.times[i] = 0.0f;
        }
        bool active = reverse ? (i == 2) : (i == 0 && car.steer > 0.0f) || (i == 1 && car.steer < 0.0f);
        if (active) {
            driving.weights[i] = reverse ? std::min(1.0f, driving.weights[i] + 4.0f * dt) : angle;
            auto it = clips.find(family[i + 1]);
            float dur = (it != clips.end()) ? it->second.duration() : 1.0f;
            driving.times[i] = std::min(dur, driving.times[i] + dt);
        } else if (!reverse) {
            driving.weights[i] = (i < 2 && car.steer != 0.0f) ? 0.0f : std::max(0.0f, driving.weights[i] - 4.0f * dt);
            if (driving.weights[i] == 0.0f) driving.times[i] = 0.0f;
        }
    }
}

std::optional<Animation> Cj::driving_animation() const {
    if (motion_key != "driving") return std::nullopt;
    auto it = clips.find(clip);
    if (it == clips.end()) return std::nullopt;
    const Animation& base = it->second;

    Animation blended;
    blended.name = "driving blend";
    blended.bones.reserve(base.bones.size());

    for (const auto& bone : base.bones) {
        auto k_opt = sample_bone(bone, t);
        if (!k_opt) continue;
        Keyframe k = *k_opt;

        for (size_t i = 0; i < 3; ++i) {
            float weight = driving.weights[i];
            if (weight <= 0.0f) continue;
            auto over_it = clips.find(driving.keys[i]);
            if (over_it == clips.end()) continue;

            const BoneTrack* track = nullptr;
            for (const auto& b : over_it->second.bones) {
                if (b.bone_id == bone.bone_id) {
                    track = &b;
                    break;
                }
            }
            if (!track) continue;

            auto over_k_opt = sample_bone(*track, driving.times[i]);
            if (!over_k_opt) continue;

            auto slerp_rot = slerp(k.rotation, over_k_opt->rotation, weight);
            if (slerp_rot) k.rotation = *slerp_rot;

            if (k.translation && over_k_opt->translation) {
                k.translation = Vec3{
                    k.translation->x + (over_k_opt->translation->x - k.translation->x) * weight,
                    k.translation->y + (over_k_opt->translation->y - k.translation->y) * weight,
                    k.translation->z + (over_k_opt->translation->z - k.translation->z) * weight
                };
            }
        }
        k.time = 0.0f;
        BoneTrack bt;
        bt.name = bone.name;
        bt.bone_id = bone.bone_id;
        bt.keyframes.push_back(k);
        blended.bones.push_back(std::move(bt));
    }
    return blended;
}

bool Cj::request_jump(bool grounded) {
    if (!grounded || action.has_value() || jump_pending) return false;
    float phase = 0.0f;
    if (clip == "walk" || clip == "run" || clip == "sprint") {
        auto it = clips.find(clip);
        if (it != clips.end()) {
            float dur = std::max(0.001f, it->second.duration());
            float frac = (t / dur) + 0.367f;
            phase = frac - std::floor(frac);
        }
    }
    const char* key = (phase >= 0.5f && clips.find("jump_launch_r") != clips.end()) ? "jump_launch_r" : "jump_launch";
    if (!act(key)) return false;
    jump_pending = true;
    return true;
}

bool Cj::take_jump_launch(bool grounded, float dt) {
    if (!jump_pending) return false;
    if (!grounded) {
        jump_pending = false;
        action = std::nullopt;
        return false;
    }
    if (!action.has_value() || action->rfind("jump_launch", 0) != 0) {
        jump_pending = false;
        return false;
    }
    auto it = clips.find(*action);
    float dur = (it != clips.end()) ? it->second.duration() : 0.0f;
    if (action_t + std::max(0.0f, dt) + 1e-6f >= dur) {
        jump_pending = false;
        jump_launched = true;
        return true;
    }
    return false;
}

Mat4 Cj::matrix(Vec3 feet) const {
    float a = heading - (3.14159265f * 0.5f);
    float c = std::cos(a);
    float s = std::sin(a);

    Mat4 m = Mat4::identity();
    m.m[0] = c;
    m.m[1] = s;
    m.m[2] = 0.0f;
    m.m[3] = 0.0f;

    m.m[4] = -s;
    m.m[5] = c;
    m.m[6] = 0.0f;
    m.m[7] = 0.0f;

    m.m[8] = 0.0f;
    m.m[9] = 0.0f;
    m.m[10] = 1.0f;
    m.m[11] = 0.0f;

    m.m[12] = feet.x;
    m.m[13] = feet.y;
    m.m[14] = feet.z + lift;
    m.m[15] = 1.0f;
    return m;
}

Mat4 Cj::seated_matrix(const Car& car) const {
    Mat4 c = car.matrix();
    Vec3 s = car.model.seat;
    Mat4 m = c;
    for (int k = 0; k < 3; ++k) {
        m.m[12 + k] = c.m[12 + k] + c.m[k] * s.x + c.m[4 + k] * s.y + c.m[8 + k] * s.z;
    }
    return m;
}

std::vector<std::vector<Vec3>> Cj::raw_posed() const {
    auto driving_anim = driving_animation();
    const Animation* base_anim = nullptr;
    float base_time = 0.0f;
    if (driving_anim) {
        base_anim = &*driving_anim;
        base_time = 0.0f;
    } else {
        auto anim_it = clips.find(clip);
        if (anim_it != clips.end()) {
            base_anim = &anim_it->second;
            base_time = t;
        }
    }
    std::optional<std::pair<const Animation*, float>> base_opt;
    if (base_anim) base_opt = std::make_pair(base_anim, base_time);

    std::optional<std::pair<const Animation*, float>> over_opt;
    if (aim_overlay.has_value()) {
        auto over_it = clips.find(*aim_overlay);
        if (over_it != clips.end()) {
            over_opt = std::make_pair(&over_it->second, aim_time);
        }
    }

    auto aim_adj = handgun_adjustment();

    std::vector<std::vector<Vec3>> out;
    out.reserve(parts.size());
    for (const auto& p : parts) {
        out.push_back(p.ped.pose_aim(base_opt, over_opt, aim_adj));
    }
    return out;
}

std::vector<std::vector<Vec3>> Cj::posed() {
    auto all_parts = raw_posed();
    std::vector<Vec3> flat;
    for (const auto& part_verts : all_parts) {
        flat.insert(flat.end(), part_verts.begin(), part_verts.end());
    }

    if (motion_key != "driving" && clip != "car_sit" && clip != "car_lsit" && !clip.ends_with("_pedal")) {
        if (clip.rfind("car_getout_", 0) == 0) {
            Vec3 root{0.0f, 0.0f, 0.0f};
            auto it = clips.find(clip);
            if (it != clips.end()) {
                for (const auto& bone : it->second.bones) {
                    if (bone.bone_id == 0 || str_iequals(bone.name, "root")) {
                        auto kf = sample_bone(bone, 0.0f);
                        if (kf && kf->translation) root = *kf->translation;
                        break;
                    }
                }
            }
            for (auto& part_verts : all_parts) {
                for (auto& v : part_verts) {
                    v.x -= root.x;
                    v.y -= root.y;
                }
            }
        } else if (!clip.starts_with("ledge_")) {
            Vec2 c = centroid_xy(flat);
            Vec2 shift{c.x - bind_xy.x, c.y - bind_xy.y};
            for (auto& part_verts : all_parts) {
                for (auto& v : part_verts) {
                    v.x -= shift.x;
                    v.y -= shift.y;
                }
            }
        }
    }

    if (clip == "crouch" || clip == "crouch_walk" || clip == "die" || clip == "climb_pull" || clip == "climb_stand") {
        float floor_z = 1e9f;
        for (const auto& part_verts : all_parts) {
            for (const auto& v : part_verts) {
                if (v.z < floor_z) floor_z = v.z;
            }
        }
        if (floor_z < 1e8f) {
            for (auto& part_verts : all_parts) {
                for (auto& v : part_verts) {
                    v.z -= floor_z + lift;
                }
            }
        }
    }

    if (blend_from.has_value() && blend_from->size() == all_parts.size()) {
        float x = std::clamp(blend_t / MOVE_BLEND_TIME, 0.0f, 1.0f);
        float amount = x * x * (3.0f - 2.0f * x);
        for (size_t p_idx = 0; p_idx < all_parts.size(); ++p_idx) {
            const auto& old_part = (*blend_from)[p_idx];
            auto& cur_part = all_parts[p_idx];
            if (old_part.size() == cur_part.size()) {
                for (size_t v_idx = 0; v_idx < cur_part.size(); ++v_idx) {
                    cur_part[v_idx].x = old_part[v_idx].x + (cur_part[v_idx].x - old_part[v_idx].x) * amount;
                    cur_part[v_idx].y = old_part[v_idx].y + (cur_part[v_idx].y - old_part[v_idx].y) * amount;
                    cur_part[v_idx].z = old_part[v_idx].z + (cur_part[v_idx].z - old_part[v_idx].z) * amount;
                }
            }
        }
    }

    return all_parts;
}

void Cj::render(Vec3 feet) {
    auto current_pose = posed();

    glPushMatrix();
    Mat4 m = matrix(feet);
    glMultMatrixf(m.data());

    glEnable(GL_TEXTURE_2D);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

    for (size_t p_idx = 0; p_idx < parts.size(); ++p_idx) {
        const auto& part = parts[p_idx];
        const auto& verts = current_pose[p_idx];
        glBindTexture(GL_TEXTURE_2D, part.texture_id);

        for (size_t g_idx = 0; g_idx < part.ped.geometries.size(); ++g_idx) {
            const auto& g = part.ped.geometries[g_idx];
            size_t start_off = part.offsets[g_idx];

            for (const auto& tri_strip : g.parts) {
                glBegin(GL_TRIANGLES);
                for (uint32_t idx : tri_strip) {
                    size_t global_idx = start_off + idx;
                    if (global_idx < verts.size() && idx < g.uv.size()) {
                        glTexCoord2f(g.uv[idx].x, g.uv[idx].y);
                        glVertex3f(verts[global_idx].x, verts[global_idx].y, verts[global_idx].z);
                    }
                }
                glEnd();
            }
        }
    }

    glDisable(GL_ALPHA_TEST);
    glPopMatrix();
}

void Cj::render_seated(const Car& car) {
    auto current_pose = posed();

    glPushMatrix();
    Mat4 m = seated_matrix(car);
    glMultMatrixf(m.data());

    glEnable(GL_TEXTURE_2D);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

    for (size_t p_idx = 0; p_idx < parts.size(); ++p_idx) {
        const auto& part = parts[p_idx];
        const auto& verts = current_pose[p_idx];
        glBindTexture(GL_TEXTURE_2D, part.texture_id);

        for (size_t g_idx = 0; g_idx < part.ped.geometries.size(); ++g_idx) {
            const auto& g = part.ped.geometries[g_idx];
            size_t start_off = part.offsets[g_idx];

            for (const auto& tri_strip : g.parts) {
                glBegin(GL_TRIANGLES);
                for (uint32_t idx : tri_strip) {
                    size_t global_idx = start_off + idx;
                    if (global_idx < verts.size() && idx < g.uv.size()) {
                        glTexCoord2f(g.uv[idx].x, g.uv[idx].y);
                        glVertex3f(verts[global_idx].x, verts[global_idx].y, verts[global_idx].z);
                    }
                }
                glEnd();
            }
        }
    }

    glDisable(GL_ALPHA_TEST);
    glPopMatrix();
}

}
