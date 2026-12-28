#include "audio_capture.hpp"

#include <SFML/Graphics.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

void fft(std::vector<std::complex<float>>& a) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        float ang = -2.0f * std::numbers::pi_v<float> / static_cast<float>(len);
        std::complex<float> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.0f, 0.0f);
            for (std::size_t j = 0; j < len / 2; ++j) {
                auto u = a[i + j];
                auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

struct BgStar {
    sf::Vector2f pos;
    float radius;
    float phase;
};

struct BgTree {
    float x;
    float height;
    float half_width;
    int tiers;
    bool far_layer;
};

struct SmokePuff {
    sf::Vector2f pos;
    float age;
    float max_age;
    float start_radius;
    float drift_offset;
};

enum class BurstType { Chrysanthemum, Willow, Ring };

struct Rocket {
    sf::Vector2f pos;
    sf::Vector2f prev_pos;
    sf::Vector2f vel;
    float target_y;
    sf::Color color;
    float power;
    BurstType type;
};

struct Spark {
    sf::Vector2f pos;
    sf::Vector2f prev_pos;
    sf::Vector2f vel;
    sf::Color color;
    float life;
    float max_life;
    float drag;
    float gravity_scale;
    bool crackle;
};

std::string make_screenshot_filename() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &t);
#else
    localtime_r(&t, &tm_buf);
#endif
    char buf[64];
    std::snprintf(
        buf, sizeof(buf),
        "screenshot_%04d%02d%02d_%02d%02d%02d.png",
        tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
        tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec
    );
    return buf;
}

} // namespace

void process_audio_block(const float* samples, std::size_t count, AudioData& audio) {
    if (!samples || count < 16) return;

    std::size_t fft_size = 1;
    while ((fft_size << 1) <= count) {
        fft_size <<= 1;
    }

    static std::vector<float> hann_window;
    if (hann_window.size() != fft_size) {
        hann_window.resize(fft_size);
        for (std::size_t i = 0; i < fft_size; ++i) {
            hann_window[i] = 0.5f * (1.0f - std::cos(2.0f * std::numbers::pi_v<float> * i / (fft_size - 1)));
        }
    }

    std::vector<std::complex<float>> spectrum(fft_size);
    for (std::size_t i = 0; i < fft_size; ++i) {
        spectrum[i] = {samples[i] * hann_window[i], 0.0f};
    }

    fft(spectrum);

    auto band_energy = [&](std::size_t start_bin, std::size_t end_bin) {
        end_bin = std::min(end_bin, fft_size / 2 - 1);
        float sum = 0.0f;
        for (std::size_t b = start_bin; b <= end_bin; ++b) {
            sum += std::abs(spectrum[b]);
        }
        return sum / static_cast<float>(end_bin - start_bin + 1);
    };

    float raw_b = band_energy(1, 4);
    float raw_m = band_energy(5, 42);
    float raw_t = band_energy(43, 256);

    static float peak_b = 0.05f;
    static float peak_m = 0.05f;
    static float peak_t = 0.02f;
    static float peak_spec = 0.05f;

    peak_b = std::max(raw_b, peak_b * 0.992f + 0.0005f);
    peak_m = std::max(raw_m, peak_m * 0.992f + 0.0005f);
    peak_t = std::max(raw_t, peak_t * 0.992f + 0.0002f);

    audio.bass.store(std::clamp(raw_b / peak_b, 0.0f, 1.0f));
    audio.mid.store(std::clamp(raw_m / peak_m, 0.0f, 1.0f));
    audio.treble.store(std::clamp(raw_t / peak_t, 0.0f, 1.0f));

    std::array<float, AURORA_POINTS> local_wave{};
    std::array<float, AURORA_POINTS> local_spec{};

    float max_mag = 0.001f;
    for (std::size_t i = 0; i < AURORA_POINTS; ++i) {
        std::size_t sample_idx = (i * (fft_size - 1)) / (AURORA_POINTS - 1);
        local_wave[i] = std::clamp(samples[sample_idx] * 2.8f, -1.0f, 1.0f);

        float norm = static_cast<float>(i) / static_cast<float>(AURORA_POINTS - 1);
        std::size_t bin = std::min(
            fft_size / 2 - 1,
            1 + static_cast<std::size_t>(std::pow(norm, 1.7f) * 210.0f)
        );
        float mag = std::abs(spectrum[bin]);
        local_spec[i] = mag;
        if (mag > max_mag) max_mag = mag;
    }

    peak_spec = std::max(max_mag, peak_spec * 0.99f + 0.001f);
    for (float& v : local_spec) {
        v = std::clamp(v / peak_spec, 0.0f, 1.0f);
    }

    {
        std::scoped_lock lock(audio.wave_mtx);
        audio.waveform = local_wave;
        audio.spectrum_env = local_spec;
    }
}

int main() {
    AudioData audio_data;
    std::jthread audio_thread(audio_capture_worker, std::ref(audio_data));

    constexpr unsigned int W = 960;
    constexpr unsigned int H = 760;

    sf::ContextSettings settings;
    settings.antialiasingLevel = 8;

    bool is_fullscreen = false;
    auto create_window = [&](sf::RenderWindow& win, bool fullscreen) {
        if (fullscreen) {
            win.create(
                sf::VideoMode::getDesktopMode(),
                "C++23 & SFML Happy New Year Fireworks (F11 / F12 / Space / Esc)",
                sf::Style::Fullscreen,
                settings
            );
        } else {
            win.create(
                sf::VideoMode(W, H),
                "C++23 & SFML Happy New Year Fireworks (F11 / F12 / Space / Esc)",
                sf::Style::Titlebar | sf::Style::Close,
                settings
            );
        }
        win.setView(sf::View(sf::FloatRect(0.f, 0.f, static_cast<float>(W), static_cast<float>(H))));
        win.setFramerateLimit(60);
    };

    sf::RenderWindow window;
    create_window(window, is_fullscreen);

    std::mt19937 rng{std::random_device{}()};
    std::uniform_real_distribution<float> dist01(0.0f, 1.0f);
    std::uniform_real_distribution<float> phase_dist(0.0f, 2.0f * std::numbers::pi_v<float>);

    // Taivas
    sf::VertexArray sky(sf::Quads, 4);
    sky[0] = {{0.f, 0.f}, {4, 7, 20}};
    sky[1] = {{static_cast<float>(W), 0.f}, {4, 7, 20}};
    sky[2] = {{static_cast<float>(W), static_cast<float>(H)}, {14, 24, 52}};
    sky[3] = {{0.f, static_cast<float>(H)}, {14, 24, 52}};

    // Tähdet
    std::vector<BgStar> bg_stars(95);
    for (auto& st : bg_stars) {
        st.pos = {dist01(rng) * W, dist01(rng) * (H * 0.72f)};
        st.radius = 0.9f + dist01(rng) * 1.4f;
        st.phase = phase_dist(rng);
    }

    auto snow_surface_y = [&](float x) -> float {
        return 660.f + 10.f * std::sin(x * 0.0085f) + 5.f * std::cos(x * 0.021f);
    };

    // Horisontin siluettikuuset
    const std::vector<BgTree> bg_trees = {
        {75.f,  118.f, 36.f, 4, true},
        {135.f, 148.f, 46.f, 4, false},
        {765.f, 134.f, 42.f, 4, true},
        {825.f, 178.f, 56.f, 5, false},
        {892.f, 142.f, 44.f, 4, false}
    };

    // Talvimökki
    constexpr float cabin_x = 185.f;
    constexpr float cabin_w = 96.f;
    constexpr float cabin_h = 50.f;
    const float cabin_base_y = snow_surface_y(cabin_x + cabin_w * 0.5f) + 6.f;
    const float cabin_top_y = cabin_base_y - cabin_h;
    const float roof_peak_x = cabin_x + cabin_w * 0.5f;
    const float roof_peak_y = cabin_top_y - 30.f;
    const sf::Vector2f chimney_top{cabin_x + cabin_w * 0.72f, roof_peak_y + 2.f};

    std::vector<SmokePuff> smoke_puffs;
    float smoke_spawn_timer = 0.f;

    // Väripaletti ilotulituksille
    const std::vector<sf::Color> firework_palette = {
        {255, 210, 80},   // Kulta
        {255, 75, 95},    // Rubiini
        {80, 200, 255},   // Sähkönsininen
        {90, 255, 165},   // Smaragdi
        {240, 100, 255},  // Violetti
        {255, 140, 55},   // Oranssi
        {255, 248, 220}   // Hopea / valkoinen
    };
    std::uniform_int_distribution<std::size_t> pal_dist(0, firework_palette.size() - 1);

    std::vector<Rocket> rockets;
    std::vector<Spark> sparks;
    sparks.reserve(3500);

    float flash_intensity = 0.f;
    sf::Vector2f flash_pos{W * 0.5f, 220.f};
    sf::Color flash_color{255, 220, 160};

    auto spawn_rocket = [&](float power, bool force_big = false) {
        if (rockets.size() >= 10) return;

        float launch_x = 120.f + dist01(rng) * (W - 240.f);
        float start_y = snow_surface_y(launch_x) - 6.f;
        float target_y = 115.f + dist01(rng) * 235.f;
        float travel_dist = std::max(140.f, start_y - target_y);
        float gravity = 240.f;
        float vy = -std::sqrt(2.0f * gravity * travel_dist) * (0.98f + dist01(rng) * 0.06f);
        float vx = (dist01(rng) - 0.5f) * 85.f;

        BurstType type = BurstType::Chrysanthemum;
        float r = dist01(rng);
        if (force_big || r < 0.55f)      type = BurstType::Chrysanthemum;
        else if (r < 0.82f)              type = BurstType::Willow;
        else                             type = BurstType::Ring;

        sf::Color col = (type == BurstType::Willow)
            ? sf::Color{255, 205, 95}
            : firework_palette[pal_dist(rng)];

        rockets.push_back(Rocket{
            .pos = {launch_x, start_y},
            .prev_pos = {launch_x, start_y},
            .vel = {vx, vy},
            .target_y = target_y,
            .color = col,
            .power = std::clamp(power, 0.55f, 1.35f),
            .type = type
        });
    };

    auto explode_rocket = [&](const Rocket& rk, float treble_level) {
        int count = static_cast<int>(
            (rk.type == BurstType::Ring ? 72 : 115) * rk.power
        );
        float base_speed = (rk.type == BurstType::Willow ? 165.f : 230.f) * rk.power;
        bool has_crackle = (treble_level > 0.45f) || (dist01(rng) < 0.35f);

        for (int i = 0; i < count; ++i) {
            float angle = (rk.type == BurstType::Ring)
                ? (2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(count))
                : phase_dist(rng);

            float speed = (rk.type == BurstType::Ring)
                ? base_speed * (0.96f + dist01(rng) * 0.08f)
                : base_speed * (0.25f + 0.78f * std::sqrt(dist01(rng)));

            float life = (rk.type == BurstType::Willow)
                ? (1.75f + dist01(rng) * 0.95f)
                : (1.05f + dist01(rng) * 0.75f);

            sf::Color c = rk.color;
            if (rk.type == BurstType::Chrysanthemum && dist01(rng) < 0.25f) {
                c = firework_palette[pal_dist(rng)];
            }

            sparks.push_back(Spark{
                .pos = rk.pos,
                .prev_pos = rk.pos,
                .vel = {std::cos(angle) * speed, std::sin(angle) * speed},
                .color = c,
                .life = life,
                .max_life = life,
                .drag = (rk.type == BurstType::Willow) ? 0.965f : 0.972f,
                .gravity_scale = (rk.type == BurstType::Willow) ? 0.75f : 1.0f,
                .crackle = has_crackle && (dist01(rng) < 0.45f)
            });
        }

        // Välähdys taivaalle ja lumeen
        flash_intensity = std::max(flash_intensity, 0.55f * rk.power);
        flash_pos = rk.pos;
        flash_color = rk.color;
    };

    constexpr int snow_segments = 128;
    sf::VertexArray snow_drift(sf::TriangleStrip, (snow_segments + 1) * 2);
    sf::VertexArray snow_reflection(sf::TriangleStrip, (snow_segments + 1) * 2);
    sf::VertexArray snow_rim(sf::LineStrip, snow_segments + 1);

    float smooth_bass = 0.0f, smooth_mid = 0.0f, smooth_treble = 0.0f;
    float prev_bass = 0.0f;
    float rocket_cooldown = 0.0f;
    float idle_launch_timer = 0.7f;

    std::array<float, AURORA_POINTS> smooth_wave{};
    std::array<float, AURORA_POINTS> smooth_spec{};

    sf::Clock clock;

    // Fontin lataus alustakohtaisesti (Happy New Year 2027! -tekstille)
    sf::Font title_font;
    const std::vector<std::string> font_paths = {
#ifdef _WIN32
        "C:/Windows/Fonts/georgia.ttf",
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/arial.ttf"
#elif defined(__APPLE__)
        "/System/Library/Fonts/Supplemental/Georgia.ttf",
        "/System/Library/Fonts/Helvetica.ttc"
#else
        "/usr/share/fonts/google-noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Bold.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf"
#endif
    };

    bool font_loaded = false;
    for (const auto& path : font_paths) {
        if (title_font.loadFromFile(path)) {
            font_loaded = true;
            break;
        }
    }

    sf::Text greeting_text("Happy New Year 2027!", title_font, 58);
    greeting_text.setStyle(sf::Text::Bold);
    if (font_loaded) {
        sf::FloatRect bounds = greeting_text.getLocalBounds();
        greeting_text.setOrigin(bounds.left + bounds.width * 0.5f, bounds.top + bounds.height * 0.5f);
        greeting_text.setPosition(W * 0.5f, 240.f);
    }

    float silence_timer = 0.f;
    bool had_music = false;
    float text_alpha = 0.f;

    while (window.isOpen()) {
        sf::Event event{};
        while (window.pollEvent(event)) {
            if (event.type == sf::Event::Closed) {
                window.close();
            } else if (event.type == sf::Event::KeyPressed) {
                if (event.key.code == sf::Keyboard::Escape || event.key.code == sf::Keyboard::Q) {
                    window.close();
                } else if (event.key.code == sf::Keyboard::Space) {
                    spawn_rocket(1.25f, true);
                } else if (event.key.code == sf::Keyboard::F11) {
                    is_fullscreen = !is_fullscreen;
                    create_window(window, is_fullscreen);
                } else if (event.key.code == sf::Keyboard::F12) {
                    sf::Texture tex;
                    tex.create(window.getSize().x, window.getSize().y);
                    tex.update(window);
                    std::string fname = make_screenshot_filename();
                    if (tex.copyToImage().saveToFile(fname)) {
                        std::printf("Saved screenshot: %s\n", fname.c_str());
                    }
                }
            }
        }

        float dt = std::min(clock.restart().asSeconds(), 0.05f);
        static float total_time = 0.f;
        total_time += dt;

        float target_b = audio_data.bass.load();
        float target_m = audio_data.mid.load();
        float target_t = audio_data.treble.load();

        auto smooth = [](float current, float target, float attack, float release) {
            float k = (target > current) ? attack : release;
            return current + (target - current) * k;
        };

        prev_bass     = smooth_bass;
        smooth_bass   = smooth(smooth_bass, target_b, 0.60f, 0.16f);
        smooth_mid    = smooth(smooth_mid, target_m, 0.48f, 0.16f);
        smooth_treble = smooth(smooth_treble, target_t, 0.68f, 0.22f);

        {
            std::scoped_lock lock(audio_data.wave_mtx);
            for (std::size_t i = 0; i < AURORA_POINTS; ++i) {
                smooth_wave[i] = smooth(smooth_wave[i], audio_data.waveform[i], 0.60f, 0.25f);
                smooth_spec[i] = smooth(smooth_spec[i], audio_data.spectrum_env[i], 0.50f, 0.15f);
            }
        }

        float total_energy = smooth_bass + smooth_mid + smooth_treble;
        bool has_music = audio_data.active.load() && (total_energy > 0.06f);

        // Rakettien laukaisu basson iskujen tai lepoajastimen mukaan
        rocket_cooldown -= dt;
        if (has_music) {
            float bass_delta = smooth_bass - prev_bass;
            bool beat_hit = (smooth_bass > 0.58f && bass_delta > 0.06f) || (smooth_bass > 0.84f);
            if (beat_hit && rocket_cooldown <= 0.f) {
                spawn_rocket(0.75f + 0.55f * smooth_mid);
                if (smooth_bass > 0.82f && dist01(rng) < 0.45f) {
                    spawn_rocket(0.70f + 0.45f * smooth_mid);
                }
                rocket_cooldown = 0.24f + dist01(rng) * 0.16f;
            }
        } /* else {
            idle_launch_timer -= dt;
            if (idle_launch_timer <= 0.f) {
                spawn_rocket(0.85f + dist01(rng) * 0.3f);
                idle_launch_timer = 1.15f + dist01(rng) * 1.15f;
            }
        } */

        // Tunnista kappaleen loppuminen ja häivytä "Happy New Year 2027!"
        if (has_music) {
            had_music = true;
            silence_timer = 0.f;
            text_alpha = std::max(0.f, text_alpha - dt * 1.4f); // Himmenee pois musiikin alkaessa
        } else if (had_music) {
            silence_timer += dt;
            if (silence_timer >= 2.0f) {
                text_alpha = std::min(1.0f, text_alpha + dt * 0.65f); // Pehmeä ilmestyminen
            }
        }

        // Fysiikka: raketit
        constexpr float rocket_gravity = 240.f;
        for (auto it = rockets.begin(); it != rockets.end(); ) {
            it->prev_pos = it->pos;
            it->vel.y += rocket_gravity * dt;
            it->pos += it->vel * dt;

            if (it->vel.y >= -15.f || it->pos.y <= it->target_y) {
                explode_rocket(*it, smooth_treble);
                it = rockets.erase(it);
            } else {
                ++it;
            }
        }

        // Fysiikka: kipinät
        constexpr float spark_gravity = 135.f;
        float drag_pow = dt * 60.f;
        for (auto& sp : sparks) {
            sp.prev_pos = sp.pos;
            float d = std::pow(sp.drag, drag_pow);
            sp.vel *= d;
            sp.vel.y += spark_gravity * sp.gravity_scale * dt;
            sp.pos += sp.vel * dt;
            sp.life -= dt;
        }
        std::erase_if(sparks, [](const Spark& sp) { return sp.life <= 0.f; });

        flash_intensity = std::max(0.f, flash_intensity - dt * 1.9f);

        // Savupiipun savu
        smoke_spawn_timer += dt;
        if (smoke_spawn_timer >= 0.24f) {
            smoke_spawn_timer = 0.f;
            smoke_puffs.push_back(SmokePuff{
                .pos = {chimney_top.x + 6.f, chimney_top.y - 2.f},
                .age = 0.f,
                .max_age = 4.4f + dist01(rng) * 1.2f,
                .start_radius = 4.2f + dist01(rng) * 1.8f,
                .drift_offset = phase_dist(rng)
            });
        }
        for (auto& p : smoke_puffs) {
            p.age += dt;
            p.pos.y -= 24.f * dt;
            p.pos.x += (10.f + 5.f * std::sin(total_time * 1.4f + p.drift_offset)) * dt;
        }
        std::erase_if(smoke_puffs, [](const SmokePuff& p) { return p.age >= p.max_age; });

        // --- Piirto ---
        window.clear();
        window.draw(sky);

        // Tähdet
        for (const auto& st : bg_stars) {
            float twinkle = 0.45f + 0.55f * std::sin(total_time * 2.1f + st.phase);
            sf::CircleShape dot(st.radius);
            dot.setOrigin(st.radius, st.radius);
            dot.setPosition(st.pos);
            dot.setFillColor({235, 242, 255, static_cast<std::uint8_t>(twinkle * 205)});
            window.draw(dot);
        }

        // Revontulet taivaalla
        sf::VertexArray aurora_curtain(sf::TriangleStrip, AURORA_POINTS * 2);
        sf::VertexArray aurora_edge(sf::LineStrip, AURORA_POINTS);
        for (std::size_t i = 0; i < AURORA_POINTS; ++i) {
            float norm_x = static_cast<float>(i) / static_cast<float>(AURORA_POINTS - 1);
            float x = norm_x * static_cast<float>(W);

            float sky_arc = 155.f
                          + 28.f * std::sin(norm_x * 4.2f + total_time * 0.45f)
                          + 14.f * std::cos(norm_x * 9.0f - total_time * 0.7f);
            float wave_offset = has_music
                ? (smooth_wave[i] * 42.f)
                : (7.f * std::sin(norm_x * 14.0f + total_time * 1.8f));
            float bottom_y = sky_arc + wave_offset;
            float spec_boost = has_music ? (smooth_spec[i] * 95.f + smooth_bass * 25.f) : 22.f;
            float top_y = std::max(10.f, bottom_y - (50.f + spec_boost));

            float edge_fade = std::sin(norm_x * std::numbers::pi_v<float>);
            float intensity = has_music
                ? std::clamp(0.28f + 0.55f * smooth_spec[i], 0.22f, 0.85f)
                : 0.24f;

            aurora_curtain[i * 2] = {{x, top_y}, {
                static_cast<std::uint8_t>(140 + 110 * smooth_treble), 50, 220,
                static_cast<std::uint8_t>(10 * intensity * edge_fade)
            }};
            aurora_curtain[i * 2 + 1] = {{x, bottom_y}, {
                static_cast<std::uint8_t>(30 + 60 * smooth_treble), 245,
                static_cast<std::uint8_t>(145 + 80 * smooth_mid),
                static_cast<std::uint8_t>(115 * intensity * edge_fade)
            }};
            aurora_edge[i] = {{x, bottom_y}, {
                120, 255, 200,
                static_cast<std::uint8_t>(165 * intensity * edge_fade)
            }};
        }
        window.draw(aurora_curtain, sf::BlendAdd);
        window.draw(aurora_edge, sf::BlendAdd);

        // Räjähdysvälähdys taivaalle
        if (flash_intensity > 0.01f) {
            float fr = 240.f * (0.85f + 0.35f * flash_intensity);
            sf::CircleShape glow(fr);
            glow.setOrigin(fr, fr);
            glow.setPosition(flash_pos);
            glow.setFillColor({
                flash_color.r, flash_color.g, flash_color.b,
                static_cast<std::uint8_t>(55.f * flash_intensity)
            });
            window.draw(glow, sf::BlendAdd);
        }

        // Ilotulitus: rakettien nousuviivat
        if (!rockets.empty()) {
            sf::VertexArray r_lines(sf::Lines, rockets.size() * 2);
            for (std::size_t i = 0; i < rockets.size(); ++i) {
                const auto& rk = rockets[i];
                sf::Vector2f tail = rk.pos - (rk.pos - rk.prev_pos) * 5.0f;
                r_lines[i * 2]     = {tail, {255, 200, 120, 25}};
                r_lines[i * 2 + 1] = {rk.pos, {255, 245, 210, 245}};
            }
            window.draw(r_lines, sf::BlendAdd);
        }

        // Ilotulitus: kipinät ja hännät
        if (!sparks.empty()) {
            sf::VertexArray s_lines(sf::Lines, sparks.size() * 2);
            for (std::size_t i = 0; i < sparks.size(); ++i) {
                const auto& sp = sparks[i];
                float life_ratio = std::clamp(sp.life / sp.max_life, 0.f, 1.f);
                float alpha = std::pow(life_ratio, 0.75f);

                sf::Color head = sp.color;
                if (sp.crackle && life_ratio < 0.45f) {
                    float twinkle = (dist01(rng) < 0.55f) ? 1.0f : 0.25f;
                    alpha *= twinkle;
                    if (twinkle > 0.8f) head = {255, 255, 255};
                }

                sf::Vector2f tail = sp.pos - (sp.pos - sp.prev_pos) * 4.5f;
                s_lines[i * 2] = {tail, {
                    head.r, head.g, head.b,
                    static_cast<std::uint8_t>(20.f * alpha)
                }};
                s_lines[i * 2 + 1] = {sp.pos, {
                    head.r, head.g, head.b,
                    static_cast<std::uint8_t>(255.f * alpha)
                }};
            }
            window.draw(s_lines, sf::BlendAdd);
        }

        // Horisontin siluettikuuset
        for (const auto& bt : bg_trees) {
            float base_y = snow_surface_y(bt.x) + (bt.far_layer ? 2.f : 8.f);
            float top_y = base_y - bt.height;
            sf::Color sil_col = bt.far_layer ? sf::Color{12, 24, 46} : sf::Color{8, 17, 34};
            sf::Color rim_col = bt.far_layer ? sf::Color{120, 155, 195, 95} : sf::Color{145, 180, 215, 130};

            for (int t = bt.tiers - 1; t >= 0; --t) {
                float f0 = static_cast<float>(t) / bt.tiers;
                float f1 = static_cast<float>(t + 1) / bt.tiers;
                float ty = top_y + f0 * (bt.height * 0.80f);
                float by = top_y + f1 * (bt.height * 0.94f);
                float hw = f1 * bt.half_width;

                sf::ConvexShape snow_cap(3);
                snow_cap.setPoint(0, {bt.x, ty - 2.f});
                snow_cap.setPoint(1, {bt.x - hw * 1.02f, by - 1.f});
                snow_cap.setPoint(2, {bt.x + hw * 1.02f, by - 1.f});
                snow_cap.setFillColor(rim_col);
                window.draw(snow_cap);

                sf::ConvexShape b_tier(3);
                b_tier.setPoint(0, {bt.x, ty + 1.5f});
                b_tier.setPoint(1, {bt.x - hw, by + 1.5f});
                b_tier.setPoint(2, {bt.x + hw, by + 1.5f});
                b_tier.setFillColor(sil_col);
                window.draw(b_tier);
            }
        }

        // Talvimökki ja savupiipun savu
        for (const auto& p : smoke_puffs) {
            float life = p.age / p.max_age;
            float r = p.start_radius * (1.0f + life * 2.6f);
            float alpha = std::sin(std::min(1.0f, life * 4.0f) * (std::numbers::pi_v<float> * 0.5f))
                        * (1.0f - life) * 75.f;
            sf::CircleShape puff(r);
            puff.setOrigin(r, r);
            puff.setPosition(p.pos);
            puff.setFillColor({205, 218, 238, static_cast<std::uint8_t>(alpha)});
            window.draw(puff);
        }

        sf::RectangleShape chimney({11.f, 22.f});
        chimney.setPosition(chimney_top);
        chimney.setFillColor({64, 40, 36});
        window.draw(chimney);

        sf::RectangleShape cabin_body({cabin_w, cabin_h});
        cabin_body.setPosition(cabin_x, cabin_top_y);
        cabin_body.setFillColor({92, 26, 26});
        window.draw(cabin_body);

        sf::ConvexShape gable(3);
        gable.setPoint(0, {roof_peak_x, roof_peak_y});
        gable.setPoint(1, {cabin_x, cabin_top_y});
        gable.setPoint(2, {cabin_x + cabin_w, cabin_top_y});
        gable.setFillColor({80, 22, 22});
        window.draw(gable);

        sf::ConvexShape roof_snow(6);
        roof_snow.setPoint(0, {roof_peak_x, roof_peak_y - 7.f});
        roof_snow.setPoint(1, {cabin_x + cabin_w + 10.f, cabin_top_y + 1.f});
        roof_snow.setPoint(2, {cabin_x + cabin_w + 9.f, cabin_top_y + 5.f});
        roof_snow.setPoint(3, {roof_peak_x, roof_peak_y - 2.f});
        roof_snow.setPoint(4, {cabin_x - 9.f, cabin_top_y + 5.f});
        roof_snow.setPoint(5, {cabin_x - 10.f, cabin_top_y + 1.f});
        roof_snow.setFillColor({228, 240, 255});
        window.draw(roof_snow);

        for (float wx : {cabin_x + 40.f, cabin_x + 68.f}) {
            sf::RectangleShape win({16.f, 16.f});
            win.setPosition(wx, cabin_top_y + 16.f);
            win.setFillColor({255, 220, 110});
            window.draw(win);
        }

        // Lumikinos ja heijastukset ilotulituksista + revontulista
        for (int i = 0; i <= snow_segments; ++i) {
            float norm_x = static_cast<float>(i) / static_cast<float>(snow_segments);
            float x = norm_x * static_cast<float>(W);
            float top_y = snow_surface_y(x);

            std::size_t spec_idx = std::min(AURORA_POINTS - 1,
                static_cast<std::size_t>(norm_x * (AURORA_POINTS - 1)));
            float local_aurora = has_music ? smooth_spec[spec_idx] : 0.2f;

            snow_drift[i * 2]     = {{x, top_y}, {205, 222, 244}};
            snow_drift[i * 2 + 1] = {{x, static_cast<float>(H)}, {150, 178, 212}};

            float fx_dist = std::abs(x - flash_pos.x) / (W * 0.5f);
            float fx_refl = flash_intensity * std::exp(-fx_dist * fx_dist * 4.0f);

            float r = std::min(255.f, flash_color.r * fx_refl * 0.65f);
            float g = std::min(255.f, 65.f * local_aurora + flash_color.g * fx_refl * 0.65f);
            float b = std::min(255.f, 55.f * local_aurora + flash_color.b * fx_refl * 0.65f);
            float a = std::clamp(28.f + 95.f * fx_refl + 40.f * local_aurora, 20.f, 145.f);

            snow_reflection[i * 2] = {{x, top_y}, {
                static_cast<std::uint8_t>(r),
                static_cast<std::uint8_t>(g),
                static_cast<std::uint8_t>(b),
                static_cast<std::uint8_t>(a)
            }};
            snow_reflection[i * 2 + 1] = {{x, top_y + 42.f}, {0, 0, 0, 0}};
            snow_rim[i] = {{x, top_y}, {210, 232, 255, static_cast<std::uint8_t>(110.f + 100.f * fx_refl)}};
        }
        window.draw(snow_drift);
        window.draw(snow_reflection, sf::BlendAdd);
        window.draw(snow_rim, sf::BlendAdd);

        // "Happy New Year 2027!" -teksti kappaleen päätyttyä
        if (font_loaded && text_alpha > 0.01f) {
            float float_y = 240.f + std::sin(total_time * 1.4f) * 6.f; // Kevyt leijunta
            float shimmer = 0.88f + 0.12f * std::sin(total_time * 3.0f);

            // Pehmeä kultainen hehkukerros taustalle
            greeting_text.setPosition(W * 0.5f, float_y);
            greeting_text.setFillColor({
                255, 195, 70,
                static_cast<std::uint8_t>(95.f * text_alpha * shimmer)
            });
            for (const sf::Vector2f& offset : {
                    sf::Vector2f{-3.f, 0.f}, {3.f, 0.f}, {0.f, -3.f}, {0.f, 3.f},
                    {-2.f, -2.f}, {2.f, 2.f}, {-2.f, 2.f}, {2.f, -2.f}}) {
                greeting_text.setPosition(W * 0.5f + offset.x, float_y + offset.y);
                window.draw(greeting_text, sf::BlendAdd);
            }

            // Varsinainen terävä teksti
            greeting_text.setPosition(W * 0.5f, float_y);
            greeting_text.setFillColor({
                255, 244, 210,
                static_cast<std::uint8_t>(255.f * text_alpha)
            });
            window.draw(greeting_text);
        }
        
        window.display();
    }

    return 0;
}
