#pragma once

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace ub {

inline float exp_decay(float current, float target, float speed, float dt) {
    if (std::fabs(current - target) < 0.0005f) {
        return target;
    }
    return target + (current - target) * std::exp(-speed * dt);
}

inline float ease_out_cubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

struct SpringFloat {
    float value = 0.0f;
    float velocity = 0.0f;

    bool step(float target, float stiffness, float damping, float dt) {
        if (std::fabs(value - target) < 0.0005f && std::fabs(velocity) < 0.001f) {
            value = target;
            velocity = 0.0f;
            return false;
        }
        float force = (target - value) * stiffness;
        float damp = velocity * damping;
        velocity += (force - damp) * dt;
        value += velocity * dt;
        return true;
    }
};

inline ImVec4 lerp_color(const ImVec4& a, const ImVec4& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return ImVec4(
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
        a.w + (b.w - a.w) * t
    );
}

inline ImU32 color_to_u32(const ImVec4& c) {
    return ImGui::ColorConvertFloat4ToU32(c);
}

struct Toast {
    std::string message;
    ImVec4 accent;
    float age = 0.0f;
    float lifetime = 3.8f;
    SpringFloat anim;
};

} // namespace ub
