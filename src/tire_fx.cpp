#include "sa/tire_fx.hpp"
#include <windows.h>
#include <GL/gl.h>
#include <cmath>
#include <algorithm>

namespace sa {

TireFxSystem::TireFxSystem() {
    ribbons.reserve(64);
    particles.reserve(MAX_PARTICLES);
}

float TireFxSystem::random_f32() {
    m_rand_seed = m_rand_seed * 1664525u + 1013904223u;
    return static_cast<float>(m_rand_seed & 0x00FFFFFFu) / static_cast<float>(0x00FFFFFFu);
}

void TireFxSystem::add_wheel_sample(
    uint64_t track_id,
    const Vec3& contact_pt,
    const Vec3& ground_normal,
    const Vec3& wheel_right,
    float half_width,
    float slip,
    float speed,
    float dt
) {
    if (track_id >= ribbons.size()) {
        ribbons.resize(track_id + 1);
        m_wheel_timers.resize(track_id + 1, 0.0f);
    }

    auto& ribbon = ribbons[track_id];

    if (slip > 0.22f) {
        float slip_norm = std::clamp((slip - 0.22f) / 0.58f, 0.0f, 1.0f);

        if (!ribbon.active) {
            ribbon.active = true;
            ribbon.last_pos = contact_pt;
        }

        Vec3 d = contact_pt - ribbon.last_pos;
        float dist_sq = d.x * d.x + d.y * d.y + d.z * d.z;

        if (ribbon.points.empty() || dist_sq >= 0.12f) {
            Vec3 norm = ground_normal;
            float n_len = std::sqrt(norm.x * norm.x + norm.y * norm.y + norm.z * norm.z);
            if (n_len > 1e-4f) norm = norm / n_len; else norm = Vec3{0.0f, 0.0f, 1.0f};

            Vec3 r = wheel_right;
            float r_len = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
            if (r_len > 1e-4f) r = r / r_len; else r = Vec3{1.0f, 0.0f, 0.0f};

            Vec3 offset = norm * 0.025f;
            Vec3 p1 = contact_pt - r * half_width + offset;
            Vec3 p2 = contact_pt + r * half_width + offset;

            float alpha = 0.25f + 0.65f * slip_norm;
            ribbon.points.push_back(SkidPoint{p1, p2, alpha, 0.0f, 25.0f});
            ribbon.last_pos = contact_pt;

            size_t total_pts = active_skid_points();
            if (total_pts > MAX_SKID_POINTS) {
                size_t longest_idx = 0;
                size_t max_len = 0;
                for (size_t i = 0; i < ribbons.size(); ++i) {
                    if (ribbons[i].points.size() > max_len) {
                        max_len = ribbons[i].points.size();
                        longest_idx = i;
                    }
                }
                if (max_len > 2) {
                    ribbons[longest_idx].points.pop_front();
                }
            }
        }

        if (slip > 0.32f && particles.size() < MAX_PARTICLES) {
            m_wheel_timers[track_id] += dt;
            float interval = std::clamp(0.06f - 0.04f * slip_norm, 0.015f, 0.06f);

            while (m_wheel_timers[track_id] >= interval && particles.size() < MAX_PARTICLES) {
                m_wheel_timers[track_id] -= interval;

                float r1 = random_f32() - 0.5f;
                float r2 = random_f32() - 0.5f;
                float r3 = random_f32();

                Vec3 spawn_pos = contact_pt + wheel_right * (r1 * half_width) + Vec3{0.0f, 0.0f, 0.12f};
                float speed_factor = std::clamp(std::abs(speed) / 25.0f, 0.0f, 1.0f);
                Vec3 vel{
                    r1 * 0.8f - d.x * speed_factor * 0.2f,
                    r2 * 0.8f - d.y * speed_factor * 0.2f,
                    0.5f + r3 * 0.9f
                };

                SmokeParticle sp;
                sp.pos = spawn_pos;
                sp.vel = vel;
                sp.size = 0.28f + random_f32() * 0.16f;
                sp.growth = 1.3f + random_f32() * 0.8f;
                sp.max_alpha = 0.35f + 0.40f * slip_norm;
                sp.alpha = sp.max_alpha;
                sp.life = 0.0f;
                sp.max_life = 1.1f + random_f32() * 0.7f;
                sp.rot = random_f32() * 6.2831853f;
                sp.rot_speed = (random_f32() - 0.5f) * 2.5f;

                particles.push_back(sp);
            }
        }
    } else {
        ribbon.active = false;
        if (track_id < m_wheel_timers.size()) {
            m_wheel_timers[track_id] = 0.0f;
        }
    }
}

void TireFxSystem::update(float dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) return;

    for (auto& ribbon : ribbons) {
        for (auto& pt : ribbon.points) {
            pt.life += dt;
        }
        while (!ribbon.points.empty() && ribbon.points.front().life >= ribbon.points.front().max_life) {
            ribbon.points.pop_front();
        }
    }

    size_t alive = 0;
    for (size_t i = 0; i < particles.size(); ++i) {
        auto& p = particles[i];
        p.life += dt;
        if (p.life < p.max_life) {
            p.pos = p.pos + p.vel * dt;
            p.vel.z += 0.35f * dt;
            p.vel.x *= std::max(0.0f, 1.0f - 1.2f * dt);
            p.vel.y *= std::max(0.0f, 1.0f - 1.2f * dt);
            p.size += p.growth * dt;
            p.rot += p.rot_speed * dt;

            float norm_life = p.life / p.max_life;
            p.alpha = p.max_alpha * (1.0f - norm_life);

            if (alive != i) {
                particles[alive] = p;
            }
            ++alive;
        }
    }
    particles.resize(alive);
}

void TireFxSystem::render(const Vec3& cam_pos, const Vec3& ambient_light) const {
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FOG);
    glShadeModel(GL_SMOOTH);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    for (const auto& ribbon : ribbons) {
        if (ribbon.points.size() < 2) continue;

        glBegin(GL_TRIANGLE_STRIP);
        for (const auto& pt : ribbon.points) {
            float fade = std::clamp(1.0f - (pt.life / pt.max_life), 0.0f, 1.0f);
            float a = pt.alpha * fade * 0.88f;

            glColor4f(0.05f, 0.05f, 0.05f, a);
            glVertex3f(pt.p1.x, pt.p1.y, pt.p1.z);
            glVertex3f(pt.p2.x, pt.p2.y, pt.p2.z);
        }
        glEnd();
    }

    if (!particles.empty()) {
        Vec3 light_col{
            std::clamp(ambient_light.x, 0.35f, 1.0f),
            std::clamp(ambient_light.y, 0.35f, 1.0f),
            std::clamp(ambient_light.z, 0.35f, 1.0f)
        };

        for (const auto& p : particles) {
            Vec3 to_cam = cam_pos - p.pos;
            float dist_sq = to_cam.x * to_cam.x + to_cam.y * to_cam.y + to_cam.z * to_cam.z;
            if (dist_sq < 1e-4f) continue;
            float dist = std::sqrt(dist_sq);
            Vec3 cam_dir = to_cam / dist;

            Vec3 cam_up{0.0f, 0.0f, 1.0f};
            Vec3 cam_r{
                cam_up.y * cam_dir.z - cam_up.z * cam_dir.y,
                cam_up.z * cam_dir.x - cam_up.x * cam_dir.z,
                cam_up.x * cam_dir.y - cam_up.y * cam_dir.x
            };
            float r_len = std::sqrt(cam_r.x * cam_r.x + cam_r.y * cam_r.y + cam_r.z * cam_r.z);
            if (r_len > 1e-4f) cam_r = cam_r / r_len; else cam_r = {1.0f, 0.0f, 0.0f};
            cam_up = Vec3{
                cam_dir.y * cam_r.z - cam_dir.z * cam_r.y,
                cam_dir.z * cam_r.x - cam_dir.x * cam_r.z,
                cam_dir.x * cam_r.y - cam_dir.y * cam_r.x
            };

            float cr = std::cos(p.rot);
            float sr = std::sin(p.rot);
            Vec3 axis_u = cam_up * cr - cam_r * sr;
            Vec3 axis_r = cam_r * cr + cam_up * sr;

            constexpr int SEGS = 8;
            constexpr float TAU = 6.2831853f;

            glBegin(GL_TRIANGLE_FAN);
            glColor4f(light_col.x * 0.92f, light_col.y * 0.92f, light_col.z * 0.95f, p.alpha * 0.42f);
            glVertex3f(p.pos.x, p.pos.y, p.pos.z);

            glColor4f(light_col.x * 0.92f, light_col.y * 0.92f, light_col.z * 0.95f, 0.0f);
            for (int k = 0; k <= SEGS; ++k) {
                float ang = static_cast<float>(k) * (TAU / static_cast<float>(SEGS));
                float ca = std::cos(ang) * p.size;
                float sa = std::sin(ang) * p.size;
                Vec3 v = p.pos + axis_r * ca + axis_u * sa;
                glVertex3f(v.x, v.y, v.z);
            }
            glEnd();
        }
    }

    glEnable(GL_FOG);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);
    glShadeModel(GL_FLAT);
}

void TireFxSystem::clear() {
    ribbons.clear();
    particles.clear();
    m_wheel_timers.clear();
}

size_t TireFxSystem::active_skid_points() const {
    size_t count = 0;
    for (const auto& r : ribbons) {
        count += r.points.size();
    }
    return count;
}

size_t TireFxSystem::active_particles() const {
    return particles.size();
}

}
