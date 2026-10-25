#pragma once

#include "sa/math.hpp"
#include <cstdint>
#include <vector>
#include <string>
#include <string_view>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <mutex>
#include <atomic>
#include <thread>
#include <filesystem>

namespace sa {

constexpr uint32_t AUDIO_RATE = 44100;

enum class Sfx : uint8_t {
    Pistol,
    Silenced,
    Deagle,
    Mp5,
    Ak,
    Shotgun,
    Sniper,
    Minigun,
    Explosion,
    Punch,
    Swing,
    BatHit,
    Stab,
    Impact,
    Crash,
    Pickup,
    Money,
    DoorOpen,
    DoorClose,
    TireScreech
};

Sfx gun_sfx(std::string_view name);
Sfx melee_sfx(std::string_view name);

struct BankLookupEntry {
    size_t pak{0};
    uint64_t offset{0};
    size_t len{0};

    bool operator==(const BankLookupEntry& o) const = default;
};

std::vector<BankLookupEntry> parse_lookup(std::span<const uint8_t> data);
std::optional<std::tuple<size_t, uint32_t, size_t>> sound_range(std::span<const uint8_t> head, size_t sound, size_t len);
std::optional<size_t> sound_loop_start(std::span<const uint8_t> head, size_t sound);
std::vector<float> synth(Sfx s);

struct SoundData {
    std::vector<float> samples;
    uint32_t rate{AUDIO_RATE};
    std::optional<size_t> loop_start{std::nullopt};
};

using Snd = std::shared_ptr<SoundData>;

struct SoundLoop {
    Snd snd;
    float pos{0.0f};
    size_t loop_start{0};

    SoundLoop() = default;
    explicit SoundLoop(Snd s);
    float next(float pitch);
};

struct Voice {
    Snd snd;
    float pos{0.0f};
    float step{1.0f};
    float vol{1.0f};
};

struct Bed {
    SoundLoop sound;
    float target{0.0f};
    float level{0.0f};
};

struct AmbientVoice {
    int32_t model{0};
    SoundLoop rev;
    SoundLoop idle;
    std::optional<SoundLoop> siren;
    float pitch{1.0f};
    float rev_mix{0.0f};
    float target{0.0f};
    float level{0.0f};
    float siren_target{0.0f};
    float siren_level{0.0f};
};

struct CarAudioState {
    int32_t model{0};
    Vec3 pos;
    bool contact{false};
    float vertical_speed{0.0f};
};

std::optional<float> car_landing_speed(
    const std::optional<CarAudioState>& previous,
    int32_t model,
    const Vec3& pos,
    bool contact,
    float vertical_speed
);

class Banks {
public:
    std::filesystem::path dir;
    std::vector<std::string> paks;
    std::vector<BankLookupEntry> lookup;

    bool open(const std::filesystem::path& root);
    std::optional<std::tuple<std::vector<float>, uint32_t, std::optional<size_t>>> load(size_t bank, size_t sound) const;
};

class AudioMixer {
public:
    std::vector<Voice> voices;
    std::optional<Voice> dialogue;
    bool dialogue_paused{false};

    std::optional<std::tuple<SoundLoop, SoundLoop, float, std::optional<SoundLoop>, float>> car;
    std::unordered_map<size_t, AmbientVoice> ambient;
    std::unordered_map<uint8_t, Bed> beds;
    std::optional<Voice> speech;

    std::optional<std::pair<float, float>> control;
    bool horn{false};
    float level{0.0f};
    float horn_level{0.0f};
    float rev_smooth{0.0f};

    void mix(std::span<float> out);
};

class AudioEngine {
public:
    explicit AudioEngine(const std::filesystem::path& root, bool enable_output = true);
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    void play(Sfx s, float vol = 1.0f);
    void play_at(Sfx s, const Vec3& pos, const Vec3& listener, float range = 50.0f, float vol = 1.0f);

    void set_vehicle(std::optional<int32_t> model_id);
    void set_engine_state(std::optional<std::pair<float, float>> state);
    void set_horn(bool on);

    void footstep(uint8_t material, bool swimming, bool is_running, const Vec3& pos, const Vec3& listener);
    void tire_skid(const Vec3& pos, const Vec3& listener, float intensity);
    void crash(const Vec3& pos, const Vec3& listener, float intensity);

    bool is_original() const { return original; }

    AudioMixer& mixer_ref() { return mixer; }
    std::mutex& mutex_ref() { return mixer_mutex; }

private:
    Snd get_sound(size_t bank, size_t sound);
    void play_sample_at(Snd snd, const Vec3& pos, const Vec3& listener, float range, float volume);

    Banks banks;
    std::mutex mixer_mutex;
    AudioMixer mixer;

    std::unordered_map<Sfx, std::vector<Snd>> sounds;
    std::unordered_map<Sfx, Snd> tails;
    std::unordered_map<uint64_t, Snd> cache;
    std::unordered_map<int8_t, Snd> horns;
    std::unordered_map<uint8_t, std::vector<Snd>> steps;
    std::optional<Snd> siren;

    std::optional<int32_t> current_vehicle;
    uint32_t seed{99};
    bool original{false};

    std::atomic<bool> running{false};
    std::thread output_thread;
    void* wave_out_handle{nullptr};
};

}
