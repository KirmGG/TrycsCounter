// Errors a player can read, with the exact text for a bug report; the TPS the game really runs at.

#include "App.hpp"

namespace tc {

namespace {

// Game time of one TPS measurement.
constexpr double kTpsWindowSeconds = 2.0;

struct TpsMeter {
    double ticks = 0.0;
    double seconds = 0.0;
    int last = 0;
} g_tps;

} // namespace

void noteGameUpdate(int rawTicks, float dt, float timeWarp) {
    // A lag spike: GD caps the steps of a long frame, so it would read as a lower TPS.
    if (rawTicks <= 0 || rawTicks > 100000 || dt <= 0.f || dt > 1.f / 20.f) return;
    // A slow time warp makes the game take more steps: they do not count as a higher TPS.
    g_tps.ticks += rawTicks * std::clamp(timeWarp, 0.01f, 1.f);
    g_tps.seconds += dt;
    if (g_tps.seconds < kTpsWindowSeconds) return;
    g_tps.last = static_cast<int>(std::lround(g_tps.ticks / cfg::kRawTicksPerPhysicsFrame / g_tps.seconds));
    g_tps.ticks = 0.0;
    g_tps.seconds = 0.0;
}

int measuredTps() {
    return g_tps.last;
}

// A TPS bypass changes the TPS a lot (240 to 360, 60 to 240); the measurement can be a few percent off.
bool sameTps(int a, int b) {
    return a > 0 && b > 0 && std::abs(a - b) <= std::max(2, b / 10);
}

std::string tpsMismatch(int recordedTps) {
    int const setting = cfg::tps();
    int const now = measuredTps();
    if (recordedTps > 0 && now > 0 && !sameTps(now, recordedTps)) {
        return fmt::format("This attempt was played at <cy>{} TPS</c>, but the game runs at <cy>{} TPS</c> now. "
            "Set your TPS bypass back to {}, or record the attempt again.", recordedTps, now, recordedTps);
    }
    int const real = recordedTps > 0 ? recordedTps : now;
    if (real > 0 && !sameTps(real, setting)) {
        return fmt::format("The game runs at <cy>{} TPS</c>, but <cy>Physics TPS</c> in the TrycsCounter settings is {}. "
            "Set it to <cy>{}</c> and count again.", real, setting, real);
    }
    return {};
}

namespace {

// "<cy>240 TPS</c>" -> "240 TPS"
std::string withoutTags(std::string text) {
    for (size_t at = text.find('<'); at != std::string::npos; at = text.find('<', at)) {
        size_t const end = text.find('>', at);
        if (end == std::string::npos || end - at > 3) {
            ++at;
            continue;
        }
        text.erase(at, end - at + 1);
    }
    return text;
}

} // namespace

std::string errorReport(std::string const& details) {
    auto* play = PlayLayer::get();
    std::string level = "none";
    if (play && play->m_level)
        level = fmt::format("{} (ID {})", std::string(play->m_level->m_levelName), currentLevelID(play));
    std::string mods;
    for (auto* mod : Loader::get()->getAllMods()) {
        if (!mod->isLoaded()) continue;
        if (!mods.empty()) mods += ", ";
        mods += fmt::format("{} {}", std::string(mod->getID()), mod->getVersion().toNonVString());
    }
    return fmt::format("TrycsCounter {} | GD {} | Geode {} | {}\nLevel: {}\nPhysics TPS setting {}, game runs at {} TPS\n"
        "Error: {}\nMods: {}", Mod::get()->getVersion().toNonVString(), Loader::get()->getGameVersion(),
        Loader::get()->getVersion().toNonVString(), GEODE_PLATFORM_NAME, level, cfg::tps(), measuredTps(), details, mods);
}

void warnAboutTps(int recordedTps) {
    auto const text = withoutTags(tpsMismatch(recordedTps));
    if (text.empty()) return;
    log::warn("{}", text);
    Notification::create(text, NotificationIcon::Warning, 6.f)->show();
}

void showError(std::string const& text, std::string const& details) {
    auto report = errorReport(withoutTags(details.empty() ? text : details));
    createQuickPopup("TrycsCounter", text, "OK", "Copy error", 400.f, [report = std::move(report)](FLAlertLayer*, bool copy) {
        if (!copy) return;
        geode::utils::clipboard::write(report);
        Notification::create("Error copied", NotificationIcon::Success)->show();
    });
}

} // namespace tc
