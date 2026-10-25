#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace sa {

struct VehicleAudioDef {
    uint8_t kind;
    int16_t player_bank;
    int16_t dummy_bank;
    float pitch;
    int8_t horn;
    float horn_pitch;
};

extern const VehicleAudioDef VEHICLE_AUDIO[232];

const VehicleAudioDef* get_vehicle_audio(int32_t model_id);

}
