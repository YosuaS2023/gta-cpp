#include "sa/audio.hpp"
#include "sa/dat.hpp"
#include "sa/vehaudio.hpp"
#include "sa/surface.hpp"

#include <windows.h>
#include <mmsystem.h>

#include <fstream>
#include <cmath>
#include <algorithm>
#include <iostream>

namespace sa {

static std::vector<uint8_t> read_binary_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::vector<BankLookupEntry> parse_lookup(std::span<const uint8_t> data) {
    std::vector<BankLookupEntry> out;
    size_t count = data.size() / 12;
    out.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const uint8_t* p = data.data() + i * 12;
        uint8_t pak = p[0];
        uint32_t off = static_cast<uint32_t>(p[4]) | (static_cast<uint32_t>(p[5]) << 8) |
                       (static_cast<uint32_t>(p[6]) << 16) | (static_cast<uint32_t>(p[7]) << 24);
        uint32_t len = static_cast<uint32_t>(p[8]) | (static_cast<uint32_t>(p[9]) << 8) |
                       (static_cast<uint32_t>(p[10]) << 16) | (static_cast<uint32_t>(p[11]) << 24);
        out.push_back({static_cast<size_t>(pak), static_cast<uint64_t>(off), static_cast<size_t>(len)});
    }
    return out;
}

std::optional<std::tuple<size_t, uint32_t, size_t>> sound_range(std::span<const uint8_t> head, size_t sound, size_t len) {
    if (head.size() < 4) return std::nullopt;
    uint16_t n = static_cast<uint16_t>(head[0]) | (static_cast<uint16_t>(head[1]) << 8);
    if (sound >= n || n > 400) return std::nullopt;
    auto get_entry = [&](size_t i) -> std::optional<std::pair<size_t, uint32_t>> {
        size_t o = 4 + i * 12;
        if (o + 12 > head.size()) return std::nullopt;
        const uint8_t* p = head.data() + o;
        uint32_t off = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
        uint16_t rate = static_cast<uint16_t>(p[8]) | (static_cast<uint16_t>(p[9]) << 8);
        return std::make_pair(static_cast<size_t>(off), static_cast<uint32_t>(rate));
    };
    auto cur = get_entry(sound);
    if (!cur.has_value()) return std::nullopt;
    size_t start = cur->first;
    uint32_t rate = cur->second;
    size_t end = len;
    if (sound + 1 < n) {
        auto nxt = get_entry(sound + 1);
        if (!nxt.has_value()) return std::nullopt;
        end = nxt->first;
    }
    if (start < end && end <= len && rate >= 4000) {
        return std::make_tuple(start, rate, end & ~static_cast<size_t>(1));
    }
    return std::nullopt;
}

std::optional<size_t> sound_loop_start(std::span<const uint8_t> head, size_t sound) {
    if (head.size() < 4) return std::nullopt;
    uint16_t n = static_cast<uint16_t>(head[0]) | (static_cast<uint16_t>(head[1]) << 8);
    if (sound >= n || n > 400) return std::nullopt;
    size_t o = 4 + sound * 12 + 4;
    if (o + 4 > head.size()) return std::nullopt;
    const uint8_t* p = head.data() + o;
    uint32_t val = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                   (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    if (val != 0xFFFFFFFFu) {
        return static_cast<size_t>(val);
    }
    return std::nullopt;
}

std::vector<float> synth(Sfx s) {
    uint32_t seed = 0x2545F491u ^ (static_cast<uint32_t>(s) * 7919u);
    auto noise = [&seed]() -> float {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
    };
    float dur = 0.35f, tau = 0.07f, low = 0.12f;
    switch (s) {
        case Sfx::Explosion: dur = 2.4f; tau = 0.6f; low = 0.03f; break;
        case Sfx::Shotgun:
        case Sfx::Sniper: dur = 0.5f; tau = 0.12f; low = 0.08f; break;
        case Sfx::Pistol:
        case Sfx::Deagle:
        case Sfx::Silenced: dur = 0.35f; tau = 0.07f; low = 0.12f; break;
        case Sfx::Mp5:
        case Sfx::Ak:
        case Sfx::Minigun: dur = 0.25f; tau = 0.05f; low = 0.15f; break;
        case Sfx::Punch:
        case Sfx::BatHit:
        case Sfx::Stab:
        case Sfx::Impact: dur = 0.18f; tau = 0.04f; low = 0.2f; break;
        case Sfx::Crash:
        case Sfx::DoorOpen:
        case Sfx::DoorClose:
        case Sfx::TireScreech: dur = 0.5f; tau = 0.14f; low = 0.06f; break;
        case Sfx::Swing: dur = 0.2f; tau = 0.08f; low = 0.3f; break;
        case Sfx::Pickup:
        case Sfx::Money: dur = 0.3f; tau = 0.1f; low = 1.0f; break;
    }
    size_t n = static_cast<size_t>(dur * static_cast<float>(AUDIO_RATE));
    std::vector<float> out(n, 0.0f);
    float lp = 0.0f;
    const float TAU = 6.283185307179586f;
    for (size_t i = 0; i < n; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(AUDIO_RATE);
        if (s == Sfx::Pickup || s == Sfx::Money) {
            float freq = (t < 0.12f) ? 880.0f : 1318.5f;
            out[i] = std::sin(TAU * freq * t) * std::exp(-std::fmod(t, 0.12f) / 0.1f);
            continue;
        }
        float n_val = noise();
        lp += (n_val - lp) * low;
        out[i] = (lp * 2.0f + n_val * 0.3f * std::exp(-t / 0.01f)) * std::exp(-t / tau);
    }
    float peak = 0.0f;
    for (float v : out) {
        float av = std::abs(v);
        if (av > peak) peak = av;
    }
    if (peak < 1e-6f) peak = 1e-6f;
    for (float& v : out) v *= (0.85f / peak);
    return out;
}

SoundLoop::SoundLoop(Snd s)
    : snd(std::move(s)), pos(0.0f), loop_start(0) {
    if (snd && snd->loop_start.has_value()) {
        loop_start = *snd->loop_start;
    }
}

float SoundLoop::next(float pitch) {
    if (!snd || snd->samples.empty()) return 0.0f;
    const auto& s = snd->samples;
    size_t len = s.size();
    if (static_cast<size_t>(pos) >= len) {
        pos = static_cast<float>(loop_start);
    }
    size_t i = std::min(static_cast<size_t>(pos), len - 1);
    float v = s[i];
    pos += (static_cast<float>(snd->rate) / static_cast<float>(AUDIO_RATE)) * pitch;
    if (static_cast<size_t>(pos) >= len) {
        size_t loop_len = (len > loop_start) ? (len - loop_start) : 1;
        float excess = pos - static_cast<float>(len);
        float wrapped = std::fmod(excess, static_cast<float>(loop_len));
        if (wrapped < 0.0f) wrapped += static_cast<float>(loop_len);
        pos = static_cast<float>(loop_start) + wrapped;
    }
    return v;
}

void AudioMixer::mix(std::span<float> out) {
    std::fill(out.begin(), out.end(), 0.0f);

    if (!dialogue_paused && dialogue.has_value()) {
        auto& v = *dialogue;
        if (v.snd) {
            const auto& s = v.snd->samples;
            for (float& o : out) {
                size_t i = static_cast<size_t>(v.pos);
                if (i >= s.size()) break;
                o += s[i] * v.vol;
                v.pos += v.step;
            }
        }
    }

    for (auto& v : voices) {
        if (!v.snd || v.snd->samples.empty()) continue;
        const auto& s = v.snd->samples;
        for (float& o : out) {
            size_t i = static_cast<size_t>(v.pos);
            if (i >= s.size()) break;
            float a = s[i];
            float b = (i + 1 < s.size()) ? s[i + 1] : 0.0f;
            float frac = v.pos - static_cast<float>(i);
            o += (a + (b - a) * frac) * v.vol;
            v.pos += v.step;
        }
    }
    voices.erase(
        std::remove_if(voices.begin(), voices.end(), [](const Voice& v) {
            return !v.snd || static_cast<size_t>(v.pos) >= v.snd->samples.size();
        }),
        voices.end()
    );

    float rev = control.has_value() ? control->first : 0.0f;
    float throttle = control.has_value() ? control->second : 0.0f;
    float target = control.has_value() ? (0.55f + 0.25f * throttle) : 0.0f;

    if (car.has_value()) {
        auto& [revl, idle, pitch, horn_loop, hp] = *car;
        for (float& o : out) {
            level += (target - level) * 0.0008f;
            rev_smooth += (rev - rev_smooth) * 0.0005f;
            horn_level += ((horn ? 0.7f : 0.0f) - horn_level) * 0.004f;
            float r = std::clamp(rev_smooth, 0.0f, 1.0f);
            if (level > 0.002f) {
                float a = idle.next(pitch * (1.0f + r * 0.3f)) * std::max(1.0f - r, 0.15f);
                float b = revl.next(pitch * (0.75f + r * 0.85f)) * std::max(r, 0.2f);
                o += (a + b) * level;
            }
            if (horn_level > 0.002f && horn_loop.has_value()) {
                o += horn_loop->next(hp) * horn_level;
            }
        }
    }

    for (auto it = ambient.begin(); it != ambient.end();) {
        auto& voice = it->second;
        for (float& o : out) {
            voice.level += (voice.target - voice.level) * 0.00025f;
            voice.siren_level += (voice.siren_target - voice.siren_level) * 0.00025f;
            if (voice.level > 0.001f) {
                float rev_s = voice.rev.next(voice.pitch);
                float idle_s = voice.idle.next(voice.pitch * 0.92f);
                o += (idle_s * (1.0f - voice.rev_mix) + rev_s * voice.rev_mix) * voice.level;
            }
            if (voice.siren_level > 0.001f && voice.siren.has_value()) {
                o += voice.siren->next(1.0f) * voice.siren_level;
            }
        }
        if (voice.target <= 0.0f && voice.siren_target <= 0.0f && voice.level <= 0.001f && voice.siren_level <= 0.001f) {
            it = ambient.erase(it);
        } else {
            ++it;
        }
    }

    for (auto it = beds.begin(); it != beds.end();) {
        auto& bed = it->second;
        for (float& o : out) {
            bed.level += (bed.target - bed.level) * 0.00012f;
            o += bed.sound.next(1.0f) * bed.level;
        }
        if (bed.target <= 0.0f && bed.level <= 0.0001f) {
            it = beds.erase(it);
        } else {
            ++it;
        }
    }

    if (speech.has_value()) {
        auto& v = *speech;
        if (v.snd) {
            const auto& s = v.snd->samples;
            for (float& o : out) {
                size_t i = static_cast<size_t>(v.pos);
                if (i >= s.size()) break;
                o += s[i] * v.vol;
                v.pos += v.step;
            }
            if (static_cast<size_t>(v.pos) >= s.size()) {
                speech.reset();
            }
        }
    }

    for (float& o : out) {
        o = std::clamp(o, -1.0f, 1.0f);
    }
}

bool Banks::open(const std::filesystem::path& root) {
    auto pak_path = resolve_path(root, "audio/CONFIG/PakFiles.dat");
    auto lkup_path = resolve_path(root, "audio/CONFIG/BankLkup.dat");
    auto genrl_path = resolve_path(root, "audio/SFX/GENRL");
    if (!pak_path || !lkup_path || !genrl_path) return false;

    dir = genrl_path->parent_path();
    auto pak_bytes = read_binary_file(*pak_path);
    auto lkup_bytes = read_binary_file(*lkup_path);
    if (pak_bytes.empty() || lkup_bytes.empty()) return false;

    paks.clear();
    size_t pak_count = pak_bytes.size() / 52;
    for (size_t i = 0; i < pak_count; ++i) {
        const char* p = reinterpret_cast<const char*>(pak_bytes.data() + i * 52);
        size_t len = 0;
        while (len < 52 && p[len] != '\0') ++len;
        paks.emplace_back(p, len);
    }
    lookup = parse_lookup(lkup_bytes);
    return !paks.empty() && !lookup.empty();
}

std::optional<std::tuple<std::vector<float>, uint32_t, std::optional<size_t>>> Banks::load(size_t bank, size_t sound) const {
    if (bank >= lookup.size()) return std::nullopt;
    const auto& entry = lookup[bank];
    if (entry.pak >= paks.size()) return std::nullopt;

    std::filesystem::path file_path = dir / paks[entry.pak];
    std::ifstream f(file_path, std::ios::binary);
    if (!f.is_open()) return std::nullopt;

    f.seekg(static_cast<std::streamoff>(entry.offset));
    if (!f.good()) return std::nullopt;

    std::vector<uint8_t> head(4804, 0);
    f.read(reinterpret_cast<char*>(head.data()), 4804);
    if (f.gcount() != 4804) return std::nullopt;

    auto range = sound_range(head, sound, entry.len);
    if (!range.has_value()) return std::nullopt;

    auto [start, rate, end] = *range;
    if (end < start) return std::nullopt;

    f.seekg(static_cast<std::streamoff>(entry.offset + 4804 + start));
    if (!f.good()) return std::nullopt;

    size_t byte_len = end - start;
    std::vector<uint8_t> pcm(byte_len);
    f.read(reinterpret_cast<char*>(pcm.data()), byte_len);
    if (static_cast<size_t>(f.gcount()) != byte_len) return std::nullopt;

    auto loop_offset = sound_loop_start(head, sound);
    size_t num_samples = byte_len / 2;
    std::vector<float> samples(num_samples);
    for (size_t i = 0; i < num_samples; ++i) {
        int16_t sample_i16 = static_cast<int16_t>(
            static_cast<uint16_t>(pcm[i * 2]) | (static_cast<uint16_t>(pcm[i * 2 + 1]) << 8)
        );
        samples[i] = static_cast<float>(sample_i16) / 32768.0f;
    }

    std::optional<size_t> valid_loop;
    if (loop_offset.has_value() && *loop_offset < num_samples) {
        valid_loop = loop_offset;
    }
    return std::make_tuple(std::move(samples), rate, valid_loop);
}

std::optional<float> car_landing_speed(
    const std::optional<CarAudioState>& previous,
    int32_t model,
    const Vec3& pos,
    bool contact,
    float vertical_speed
) {
    if (!previous.has_value()) return std::nullopt;
    float dx = pos.x - previous->pos.x;
    float dy = pos.y - previous->pos.y;
    float dz = pos.z - previous->pos.z;
    float displacement = dx * dx + dy * dy + dz * dz;
    bool struck_ground = contact || (vertical_speed > 0.5f);
    if (model == previous->model && !previous->contact && struck_ground &&
        displacement < 100.0f && previous->vertical_speed < -2.5f) {
        return -previous->vertical_speed;
    }
    return std::nullopt;
}

Sfx gun_sfx(std::string_view name) {
    if (name == "PISTOL_SILENCED") return Sfx::Silenced;
    if (name == "DESERT_EAGLE") return Sfx::Deagle;
    if (name.find("SHOTGUN") != std::string_view::npos || name == "SAWNOFF" || name == "SPAS12") return Sfx::Shotgun;
    if (name == "MICRO_UZI" || name == "MP5" || name == "TEC9") return Sfx::Mp5;
    if (name == "AK47" || name == "M4") return Sfx::Ak;
    if (name == "SNIPERRIFLE" || name == "COUNTRYRIFLE") return Sfx::Sniper;
    if (name == "MINIGUN") return Sfx::Minigun;
    return Sfx::Pistol;
}

Sfx melee_sfx(std::string_view name) {
    if (name == "BASEBALLBAT" || name == "GOLFCLUB" || name == "NIGHTSTICK" || name == "SHOVEL" || name == "POOLCUE") return Sfx::BatHit;
    if (name == "KNIFE" || name == "KATANA" || name == "CHAINSAW") return Sfx::Stab;
    return Sfx::Punch;
}

static std::pair<size_t, std::vector<size_t>> sfx_source(Sfx s) {
    switch (s) {
        case Sfx::Pistol: return {143, {0}};
        case Sfx::Silenced: return {143, {24}};
        case Sfx::Deagle: return {143, {6}};
        case Sfx::Mp5: return {143, {17}};
        case Sfx::Ak: return {143, {3}};
        case Sfx::Shotgun: return {143, {21}};
        case Sfx::Sniper: return {143, {26}};
        case Sfx::Minigun: return {143, {11}};
        case Sfx::Explosion: return {52, {3}};
        case Sfx::Punch: return {143, {36, 37, 38, 39}};
        case Sfx::Swing: return {143, {87}};
        case Sfx::BatHit: return {143, {35}};
        case Sfx::Stab: return {143, {81}};
        case Sfx::Impact: return {27, {7, 8, 9}};
        case Sfx::Crash: return {39, {20, 21, 22, 23}};
        case Sfx::Pickup: return {59, {27}};
        case Sfx::Money: return {59, {16}};
        case Sfx::DoorOpen: return {138, {40}};
        case Sfx::DoorClose: return {138, {33}};
        case Sfx::TireScreech: return {138, {24}};
    }
    return {143, {0}};
}

static std::optional<size_t> sfx_tail(Sfx s) {
    switch (s) {
        case Sfx::Pistol:
        case Sfx::Mp5: return 2;
        case Sfx::Deagle: return 8;
        case Sfx::Ak: return 5;
        case Sfx::Shotgun:
        case Sfx::Sniper: return 23;
        case Sfx::Minigun: return 13;
        default: return std::nullopt;
    }
}

static constexpr Sfx ALL_SFX[] = {
    Sfx::Pistol, Sfx::Silenced, Sfx::Deagle, Sfx::Mp5, Sfx::Ak, Sfx::Shotgun, Sfx::Sniper,
    Sfx::Minigun, Sfx::Explosion, Sfx::Punch, Sfx::Swing, Sfx::BatHit, Sfx::Stab, Sfx::Impact,
    Sfx::Crash, Sfx::Pickup, Sfx::Money, Sfx::DoorOpen, Sfx::DoorClose, Sfx::TireScreech
};

AudioEngine::AudioEngine(const std::filesystem::path& root, bool enable_output) {
    banks.open(root);

    size_t loaded_count = 0;
    for (Sfx s : ALL_SFX) {
        auto [bank, ids] = sfx_source(s);
        std::vector<Snd> list;
        for (size_t id : ids) {
            if (Snd snd = get_sound(bank, id)) {
                list.push_back(snd);
            }
        }
        if (list.empty()) {
            auto synth_data = std::make_shared<SoundData>();
            synth_data->samples = synth(s);
            synth_data->rate = AUDIO_RATE;
            sounds[s] = {synth_data};
        } else {
            ++loaded_count;
            sounds[s] = std::move(list);
        }

        if (auto t = sfx_tail(s)) {
            if (Snd tail_snd = get_sound(143, *t)) {
                tails[s] = tail_snd;
            }
        }
    }

    original = (loaded_count == std::size(ALL_SFX));

    siren = get_sound(74, 10);

    for (size_t bank = 0; bank <= 6; ++bank) {
        std::vector<Snd> bank_steps;
        size_t start_id = (bank == 0) ? 1 : 0;
        size_t end_id = (bank == 0) ? 6 : 4;
        for (size_t id = start_id; id <= end_id; ++id) {
            if (Snd snd = get_sound(bank, id)) {
                bank_steps.push_back(snd);
            }
        }
        steps[static_cast<uint8_t>(bank)] = std::move(bank_steps);
    }
    std::vector<Snd> swim_steps;
    for (size_t id = 0; id <= 4; ++id) {
        if (Snd snd = get_sound(128, id)) {
            swim_steps.push_back(snd);
        }
    }
    steps[128] = std::move(swim_steps);

    if (enable_output) {
        running.store(true, std::memory_order_relaxed);
        output_thread = std::thread([this]() {
            WAVEFORMATEX wfx = {};
            wfx.wFormatTag = WAVE_FORMAT_PCM;
            wfx.nChannels = 1;
            wfx.nSamplesPerSec = AUDIO_RATE;
            wfx.nAvgBytesPerSec = AUDIO_RATE * 2;
            wfx.nBlockAlign = 2;
            wfx.wBitsPerSample = 16;
            wfx.cbSize = 0;

            HWAVEOUT h_wave = nullptr;
            if (waveOutOpen(&h_wave, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
                return;
            }
            wave_out_handle = h_wave;

            constexpr size_t FRAMES = 1024;
            int16_t bufs[4][FRAMES] = {};
            WAVEHDR hdrs[4] = {};
            for (size_t i = 0; i < 4; ++i) {
                hdrs[i].lpData = reinterpret_cast<LPSTR>(bufs[i]);
                hdrs[i].dwBufferLength = static_cast<DWORD>(FRAMES * sizeof(int16_t));
                waveOutPrepareHeader(h_wave, &hdrs[i], sizeof(WAVEHDR));
                waveOutWrite(h_wave, &hdrs[i], sizeof(WAVEHDR));
            }

            std::vector<float> mix_buf(FRAMES, 0.0f);
            while (running.load(std::memory_order_relaxed)) {
                for (size_t i = 0; i < 4; ++i) {
                    if (hdrs[i].dwFlags & WHDR_DONE) {
                        {
                            std::lock_guard<std::mutex> lock(mixer_mutex);
                            mixer.mix(mix_buf);
                        }
                        for (size_t j = 0; j < FRAMES; ++j) {
                            bufs[i][j] = static_cast<int16_t>(mix_buf[j] * 30000.0f);
                        }
                        hdrs[i].dwFlags &= ~WHDR_DONE;
                        waveOutWrite(h_wave, &hdrs[i], sizeof(WAVEHDR));
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
            }

            waveOutReset(h_wave);
            for (size_t i = 0; i < 4; ++i) {
                waveOutUnprepareHeader(h_wave, &hdrs[i], sizeof(WAVEHDR));
            }
            waveOutClose(h_wave);
            wave_out_handle = nullptr;
        });
    }
}

AudioEngine::~AudioEngine() {
    running.store(false, std::memory_order_relaxed);
    if (output_thread.joinable()) {
        output_thread.join();
    }
}

Snd AudioEngine::get_sound(size_t bank, size_t sound) {
    uint64_t key = (static_cast<uint64_t>(bank) << 32) | static_cast<uint64_t>(sound);
    auto it = cache.find(key);
    if (it != cache.end()) {
        return it->second;
    }
    auto loaded = banks.load(bank, sound);
    if (!loaded.has_value()) {
        cache[key] = nullptr;
        return nullptr;
    }
    auto [samples, rate, loop_start] = std::move(*loaded);
    auto snd = std::make_shared<SoundData>();
    snd->samples = std::move(samples);
    snd->rate = rate;
    snd->loop_start = loop_start;
    cache[key] = snd;
    return snd;
}

void AudioEngine::play_sample_at(Snd snd, const Vec3& pos, const Vec3& listener, float range, float volume) {
    if (!snd || volume <= 0.005f) return;
    float dx = pos.x - listener.x;
    float dy = pos.y - listener.y;
    float dz = pos.z - listener.z;
    float d = std::sqrt(dx * dx + dy * dy + dz * dz);
    float att = std::clamp(1.0f - d / range, 0.0f, 1.0f);
    float vol = volume * att * att;
    if (vol <= 0.005f) return;

    seed = seed * 1664525u + 1013904223u;
    float pitch_var = 0.97f + (static_cast<float>(seed >> 24) / 255.0f) * 0.06f;
    float step = (static_cast<float>(snd->rate) / static_cast<float>(AUDIO_RATE)) * pitch_var;

    std::lock_guard<std::mutex> lock(mixer_mutex);
    if (mixer.voices.size() < 32) {
        mixer.voices.push_back({snd, 0.0f, step, std::min(vol, 1.0f)});
    }
}

void AudioEngine::play(Sfx s, float vol) {
    if (vol <= 0.01f) return;
    auto it = sounds.find(s);
    if (it == sounds.end() || it->second.empty()) return;

    seed = seed * 1664525u + 1013904223u;
    size_t idx = (seed >> 16) % it->second.size();
    Snd snd = it->second[idx];
    if (!snd) return;

    float pitch_var = 0.96f + (static_cast<float>(seed >> 24) / 255.0f) * 0.08f;
    float step = (static_cast<float>(snd->rate) / static_cast<float>(AUDIO_RATE)) * pitch_var;
    Snd tail_snd;
    auto tail_it = tails.find(s);
    if (tail_it != tails.end()) tail_snd = tail_it->second;

    std::lock_guard<std::mutex> lock(mixer_mutex);
    if (mixer.voices.size() < 32) {
        mixer.voices.push_back({snd, 0.0f, step, std::min(vol, 1.0f)});
    }
    if (tail_snd && mixer.voices.size() < 32) {
        float tail_step = static_cast<float>(tail_snd->rate) / static_cast<float>(AUDIO_RATE);
        mixer.voices.push_back({tail_snd, 0.0f, tail_step, std::min(vol * 0.8f, 1.0f)});
    }
}

void AudioEngine::play_at(Sfx s, const Vec3& pos, const Vec3& listener, float range, float vol) {
    float dx = pos.x - listener.x;
    float dy = pos.y - listener.y;
    float dz = pos.z - listener.z;
    float d = std::sqrt(dx * dx + dy * dy + dz * dz);
    float att = std::clamp(1.0f - d / range, 0.0f, 1.0f);
    play(s, vol * att * att);
}

void AudioEngine::set_vehicle(std::optional<int32_t> model_id) {
    if (model_id == current_vehicle) return;
    current_vehicle = model_id;
    std::optional<std::tuple<SoundLoop, SoundLoop, float, std::optional<SoundLoop>, float>> car_audio;
    if (model_id.has_value()) {
        const VehicleAudioDef* def = get_vehicle_audio(*model_id);
        if (def && def->kind <= 1 && def->dummy_bank >= 0) {
            Snd rev = get_sound(static_cast<size_t>(def->dummy_bank), 0);
            Snd idle = get_sound(static_cast<size_t>(def->dummy_bank), 1);
            if (rev && idle) {
                std::optional<SoundLoop> horn_loop;
                if (def->horn >= 0) {
                    Snd horn_snd = get_sound(74, static_cast<size_t>(def->horn));
                    if (horn_snd) horn_loop = SoundLoop(horn_snd);
                }
                car_audio = std::make_tuple(
                    SoundLoop(rev),
                    SoundLoop(idle),
                    std::max(def->pitch, 0.3f),
                    horn_loop,
                    std::max(def->horn_pitch, 0.3f)
                );
            }
        }
    }
    std::lock_guard<std::mutex> lock(mixer_mutex);
    mixer.car = std::move(car_audio);
    mixer.level = 0.0f;
}

void AudioEngine::set_engine_state(std::optional<std::pair<float, float>> state) {
    std::lock_guard<std::mutex> lock(mixer_mutex);
    mixer.control = state;
}

void AudioEngine::set_horn(bool on) {
    std::lock_guard<std::mutex> lock(mixer_mutex);
    mixer.horn = on;
}

void AudioEngine::tire_skid(const Vec3& pos, const Vec3& listener, float intensity) {
    if (intensity < 0.05f) return;
    play_at(Sfx::TireScreech, pos, listener, 50.0f, std::clamp(intensity, 0.0f, 0.5f));
}

void AudioEngine::crash(const Vec3& pos, const Vec3& listener, float intensity) {
    if (intensity < 0.1f) return;
    play_at(Sfx::Crash, pos, listener, 60.0f, std::clamp(intensity, 0.1f, 1.0f));
}

void AudioEngine::footstep(uint8_t material, bool swimming, bool is_running, const Vec3& pos, const Vec3& listener) {
    uint8_t bank = swimming ? 128 : audio_footstep_bank(material);
    auto it = steps.find(bank);
    if (it == steps.end() || it->second.empty()) return;
    seed = seed * 1664525u + 1013904223u;
    Snd snd = it->second[(seed >> 16) % it->second.size()];
    float vol = swimming ? 0.08f : (is_running ? 0.12f : 0.075f);
    play_sample_at(snd, pos, listener, 45.0f, vol);
}

}
