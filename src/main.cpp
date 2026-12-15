#include <Geode/Geode.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>
#include <algorithm>

using namespace geode::prelude;

namespace {
    using Clock = std::chrono::steady_clock;

    struct GDRInput {
        uint64_t frame = 0;
        uint8_t button = 1;
        bool player2 = false;
        bool down = false;
    };

    struct GDRMacro {
        std::string author;
        std::string description;
        std::string bot;
        std::string level;
        uint64_t durationFrames = 0;
        double tickRate = 240.0;
        bool platformer = false;
        std::vector<GDRInput> inputs;
        std::vector<uint64_t> pressFrames;
    };

    class Reader {
    public:
        explicit Reader(const std::vector<uint8_t>& bytes) : m_bytes(bytes) {}
        bool readVar(uint64_t& out) {
            out = 0;
            unsigned shift = 0;
            for (unsigned i = 0; i < 10; ++i) {
                if (m_pos >= m_bytes.size() || shift >= 64) return false;
                const uint8_t b = m_bytes[m_pos++];
                out |= static_cast<uint64_t>(b & 0x7f) << shift;
                if (!(b & 0x80)) return true;
                shift += 7;
            }
            return false;
        }
        bool readString(std::string& out) {
            uint64_t n = 0;
            if (!readVar(n) || n > m_bytes.size() - m_pos) return false;
            out.assign(reinterpret_cast<const char*>(m_bytes.data() + m_pos), static_cast<size_t>(n));
            m_pos += static_cast<size_t>(n);
            return true;
        }
        bool readBool(bool& out) {
            if (m_pos >= m_bytes.size()) return false;
            out = m_bytes[m_pos++] != 0;
            return true;
        }
        bool readFloat(float& out) {
            if (m_bytes.size() - m_pos < 4) return false;
            uint32_t bits = (uint32_t(m_bytes[m_pos]) << 24) | (uint32_t(m_bytes[m_pos + 1]) << 16) |
                            (uint32_t(m_bytes[m_pos + 2]) << 8) | uint32_t(m_bytes[m_pos + 3]);
            m_pos += 4;
            std::memcpy(&out, &bits, sizeof(out));
            return true;
        }
        bool readDouble(double& out) {
            if (m_bytes.size() - m_pos < 8) return false;
            uint64_t bits = 0;
            for (int i = 0; i < 8; ++i) bits = (bits << 8) | m_bytes[m_pos++];
            std::memcpy(&out, &bits, sizeof(out));
            return true;
        }
        bool skip(size_t n) {
            if (n > m_bytes.size() - m_pos) return false;
            m_pos += n;
            return true;
        }
        bool readMagic() {
            if (m_bytes.size() < 3 || m_bytes[0] != 'G' || m_bytes[1] != 'D' || m_bytes[2] != 'R') return false;
            m_pos = 3;
            return true;
        }
        size_t remaining() const { return m_bytes.size() - m_pos; }
    private:
        const std::vector<uint8_t>& m_bytes;
        size_t m_pos = 0;
    };

    bool parseGDR2(const std::filesystem::path& path, GDRMacro& out, std::string& error) {
        std::ifstream file(path, std::ios::binary);
        if (!file) { error = "Cannot open macro file"; return false; }
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (bytes.size() < 8) { error = "File is too small"; return false; }
        Reader r(bytes);
        if (!r.readMagic()) { error = "Not a GDR replay"; return false; }

        uint64_t version = 0;
        std::string inputTag;
        if (!r.readVar(version) || version < 2 || !r.readString(inputTag) ||
            !r.readString(out.author) || !r.readString(out.description)) {
            error = "Invalid GDR2 header/metadata"; return false;
        }

        float durationSeconds = 0.f;
        uint64_t gameVersion = 0, seed = 0, coins = 0;
        double tickRate = 240.0;
        bool ldm = false;
        uint64_t botVersion = 0;
        if (!r.readFloat(durationSeconds) || !r.readVar(gameVersion) || !r.readDouble(tickRate) ||
            !r.readVar(seed) || !r.readVar(coins) || !r.readBool(ldm) || !r.readBool(out.platformer) ||
            !r.readString(out.bot) || !r.readVar(botVersion)) {
            error = "Invalid GDR2 metadata"; return false;
        }
        // Continue with level metadata.
        uint64_t levelID = 0, extensionSize = 0;
        if (!r.readVar(levelID) || !r.readString(out.level) || !r.readVar(extensionSize) || extensionSize > r.remaining()) {
            error = "Invalid GDR2 level metadata"; return false;
        }
        if (!r.skip(static_cast<size_t>(extensionSize))) { error = "Invalid replay extension"; return false; }
        uint64_t deathCount = 0;
        if (!r.readVar(deathCount) || deathCount > 1000000) { error = "Invalid death-frame list"; return false; }
        for (uint64_t i = 0, v = 0; i < deathCount; ++i) if (!r.readVar(v)) { error = "Truncated death-frame list"; return false; }

        uint64_t inputCount = 0, p1Count = 0;
        if (!r.readVar(inputCount) || !r.readVar(p1Count) || inputCount > 2000000 || p1Count > inputCount) {
            error = "Invalid input count"; return false;
        }
        out.tickRate = (std::isfinite(tickRate) && tickRate > 0.0) ? tickRate : 240.0;
        out.inputs.reserve(static_cast<size_t>(inputCount));
        uint64_t frame = 0;
        for (uint64_t i = 0; i < inputCount; ++i) {
            uint64_t packed = 0;
            if (!r.readVar(packed)) { error = "Truncated input data"; return false; }
            GDRInput input;
            input.player2 = i >= p1Count;
            if (out.platformer) {
                const uint64_t delta = packed >> 3;
                input.button = static_cast<uint8_t>((packed >> 1) & 0x3);
                input.down = (packed & 1) != 0;
                if (i == p1Count) frame = 0;
                frame += delta;
            } else {
                const uint64_t delta = packed >> 1;
                input.button = 1;
                input.down = (packed & 1) != 0;
                if (i == p1Count) frame = 0;
                frame += delta;
            }
            input.frame = frame;
            out.inputs.push_back(input);
            if (!inputTag.empty()) {
                uint64_t inputExt = 0;
                if (!r.readVar(inputExt) || inputExt > r.remaining() || !r.skip(static_cast<size_t>(inputExt))) {
                    error = "Invalid per-input extension"; return false;
                }
            }
            if (input.down) out.pressFrames.push_back(input.frame);
        }
        if (out.pressFrames.empty()) { error = "Macro has no press events"; return false; }
        return true;
    }

    static CCLabelBMFont* s_hud = nullptr;
    static int s_liveClicks = 0;
    static Clock::time_point s_lastPress{};
    static bool s_hasLastPress = false;
    static double s_liveIntervalMs = 0.0;
    static GDRMacro s_macro;
    static bool s_macroLoaded = false;
    static std::string s_macroStatus = "No GDR2 macro loaded";
    static int s_aligned240 = 0, s_aligned360 = 0, s_aligned480 = 0;
    static double s_lastAdvance240 = 0.0, s_lastDelay240 = 0.0;
    static double s_lastAdvance360 = 0.0, s_lastDelay360 = 0.0;
    static double s_lastAdvance480 = 0.0, s_lastDelay480 = 0.0;

    void analyzeMacro() {
        s_aligned240 = s_aligned360 = s_aligned480 = 0;
        s_lastAdvance240 = s_lastDelay240 = s_lastAdvance360 = s_lastDelay360 = 0.0;
        s_lastAdvance480 = s_lastDelay480 = 0.0;
        if (!s_macroLoaded || s_macro.pressFrames.empty()) return;
        const double targets[] = {240.0, 360.0, 480.0};
        int* aligned[] = {&s_aligned240, &s_aligned360, &s_aligned480};
        double* advances[] = {&s_lastAdvance240, &s_lastAdvance360, &s_lastAdvance480};
        double* delays[] = {&s_lastDelay240, &s_lastDelay360, &s_lastDelay480};
        for (uint64_t frame : s_macro.pressFrames) {
            for (int j = 0; j < 3; ++j) {
                double pos = std::fmod(static_cast<double>(frame) * targets[j] / s_macro.tickRate, 1.0);
                if (pos < 0.0) pos += 1.0;
                const double advance = pos;
                const double delay = 1.0 - pos;
                if (std::min(advance, delay) <= 0.10) ++(*aligned[j]);
                if (frame == s_macro.pressFrames.back()) {
                    *advances[j] = advance;
                    *delays[j] = delay;
                }
            }
        }
    }

    void loadMacro() {
        s_macroLoaded = false;
        s_macro = {};
        auto path = Mod::get()->getSettingValue<std::filesystem::path>("macro-file");
        if (path.empty()) { s_macroStatus = "Choose a .gdr2 in mod settings"; return; }
        std::string error;
        if (!parseGDR2(path, s_macro, error)) { s_macroStatus = "GDR2 error: " + error; return; }
        s_macroLoaded = true;
        s_macroStatus = fmt::format("{} by {} ({}) | {} presses | {:.0f} TPS", s_macro.level, s_macro.author, s_macro.bot, s_macro.pressFrames.size(), s_macro.tickRate);
        analyzeMacro();
    }

    void ensureHUD() {
        if (s_hud || !Mod::get()->getSettingValue<bool>("show-hud")) return;
        auto layer = PlayLayer::get();
        if (!layer) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        s_hud = CCLabelBMFont::create("Frame Timing Analyzer", "bigFont.fnt");
        if (!s_hud) return;
        s_hud->setAnchorPoint({0.f, 1.f});
        s_hud->setPosition({8.f, win.height - 8.f});
        s_hud->setScale(0.27f);
        s_hud->setZOrder(10000);
        layer->addChild(s_hud);
    }

    void updateHUD() {
        if (!Mod::get()->getSettingValue<bool>("show-hud")) {
            if (s_hud) s_hud->setVisible(false);
            return;
        }
        ensureHUD();
        if (!s_hud) return;
        s_hud->setVisible(true);
        std::string macroLines = s_macroStatus;
        if (s_macroLoaded) {
            macroLines += fmt::format("\nGDR2 clicks: {} | 240 aligned: {} | 360: {} | 480: {}",
                s_macro.pressFrames.size(), s_aligned240, s_aligned360, s_aligned480);
            macroLines += "\nCLICK LIST (advance to previous / delay to next target frame):";
            size_t clickIndex = 0;
            for (uint64_t frame : s_macro.pressFrames) {
                auto phase = [frame](double targetFPS) {
                    double p = std::fmod(static_cast<double>(frame) * targetFPS / s_macro.tickRate, 1.0);
                    return p < 0.0 ? p + 1.0 : p;
                };
                const double p240 = phase(240.0), p360 = phase(360.0), p480 = phase(480.0);
                macroLines += fmt::format("\n#{:02} F{} | 240 {:.2f}/{:.2f} | 360 {:.2f}/{:.2f} | 480 {:.2f}/{:.2f}",
                    ++clickIndex, frame, p240, 1.0 - p240, p360, 1.0 - p360, p480, 1.0 - p480);
            }
        }
        auto text = fmt::format("FRAME TIMING ANALYZER | Live clicks: {} | Last interval: {:.2f} ms\n{}",
            s_liveClicks, s_liveIntervalMs, macroLines);
        s_hud->setString(text.c_str());
    }

    void recordPress() {
        ++s_liveClicks;
        const auto now = Clock::now();
        if (s_hasLastPress) s_liveIntervalMs = std::chrono::duration<double, std::milli>(now - s_lastPress).count();
        else s_liveIntervalMs = 0.0;
        s_lastPress = now;
        s_hasLastPress = true;
        updateHUD();
    }

    void resetStats() {
        s_liveClicks = 0;
        s_liveIntervalMs = 0.0;
        s_hasLastPress = false;
        loadMacro();
        updateHUD();
    }
}

// Analyzer only: observes real inputs and never delays, injects, or replays them.
class $modify(FPAPlayerObject, PlayerObject) {
    void pushButton(PlayerButton button, bool isPush, bool isPlayer1) {
        if (isPush && PlayLayer::get() && !PlayLayer::get()->m_isPaused) recordPress();
        PlayerObject::pushButton(button, isPush, isPlayer1);
    }
};

class $modify(FPAPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;
        resetStats();
        return true;
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        if (s_hud) { s_hud->removeFromParentAndCleanup(true); s_hud = nullptr; }
        resetStats();
    }
    void onQuit() {
        if (s_hud) { s_hud->removeFromParentAndCleanup(true); s_hud = nullptr; }
        s_macroLoaded = false;
        s_macro = {};
        PlayLayer::onQuit();
    }
};
