// Update check: asks GitHub for the latest release once per launch and installs it on request.

#include "App.hpp"
#include <Geode/utils/web.hpp>

namespace tc {

namespace {

constexpr char const* kLatestUrl = "https://api.github.com/repos/KirmGG/TrycsCounter/releases/latest";

#if GEODE_COMP_GD_VERSION >= 22091
constexpr char const* kGdVersion = "2.2091";
#else
constexpr char const* kGdVersion = "2.2081";
#endif

#if defined(GEODE_IS_WINDOWS)
constexpr char const* kPlatform = "windows";
#elif defined(GEODE_IS_ANDROID)
constexpr char const* kPlatform = "android";
#elif defined(GEODE_IS_IOS)
constexpr char const* kPlatform = "ios";
#else
constexpr char const* kPlatform = "";
#endif

struct Release {
    std::string version;
    std::string changes;
    std::string pageUrl;
    std::string assetUrl;   // empty: no file for this GD version and platform
};

std::optional<arc::TaskHandle<void>> g_task;

// The list of changes of the release notes, without the table of files and the markdown marks.
std::string changesOf(std::string notes) {
    if (auto const end = notes.find("Pick the file"); end != std::string::npos) notes.resize(end);
    // Plain text: no bold, code or heading marks.
    std::string out;
    bool afterHash = false;
    for (char c : notes) {
        bool const skip = c == '*' || c == '`' || c == '\r' || c == '#' || (afterHash && c == ' ');
        afterHash = c == '#';
        if (!skip) out += c;
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
    return out;
}

void showRestart() {
    createQuickPopup("TrycsCounter", "The update is installed. It starts after a restart of the game.", "Later", "Restart now",
        [](FLAlertLayer*, bool now) {
            if (now) utils::game::restart(true);
        });
}

void install(Release const& release) {
    Notification::create("Downloading TrycsCounter " + release.version, NotificationIcon::Loading)->show();
    auto request = web::WebRequest();
    request.userAgent("TrycsCounter");
    g_task = async::spawn(request.get(release.assetUrl), [](web::WebResponse response) {
        if (!response.ok()) {
            FLAlertLayer::create("TrycsCounter", fmt::format("The download failed (HTTP {}).", response.code()), "OK")->show();
            return;
        }
        auto const path = stdPath(Mod::get()->getPackagePath());
        if (!utils::file::writeBinarySafe(geodePath(path), response.data())) {
            FLAlertLayer::create("TrycsCounter", "Could not write the update to " + pathString(path) + ".", "OK")->show();
            return;
        }
        log::info("Update written to {}", pathString(path));
        showRestart();
    });
}

class UpdatePrompt : public CCObject, public FLAlertLayerProtocol {
public:
    Release info;

    void FLAlert_Clicked(FLAlertLayer*, bool update) override {
        if (update) {
            if (info.assetUrl.empty()) web::openLinkInBrowser(info.pageUrl);
            else install(info);
        }
        this->release();
    }
};

void showUpdate(Release release) {
    auto* prompt = new UpdatePrompt();
    prompt->info = std::move(release);
    auto const& r = prompt->info;
    std::string text = r.changes.empty() ? "" : r.changes + "\n\n";
    text += r.assetUrl.empty() ? fmt::format("There is no file for GD {} on this platform. Open the release page?", kGdVersion)
                               : "Install it now?";
    FLAlertLayer::create(prompt, fmt::format("TrycsCounter {} is out", r.version).c_str(), text, "Later",
        r.assetUrl.empty() ? "Open page" : "Update", 420.f, true, 280.f, 0.9f)->show();
}

} // namespace

void checkForUpdates() {
    static bool checked = false;
    if (checked || !cfg::flag("check-updates")) return;
    checked = true;
    auto request = web::WebRequest();
    request.userAgent("TrycsCounter");
    request.header("Accept", "application/vnd.github+json");
    g_task = async::spawn(request.get(kLatestUrl), [](web::WebResponse response) {
        if (!response.ok()) {
            log::info("Update check: HTTP {}", response.code());
            return;
        }
        auto json = response.json();
        if (!json) return;
        auto const& root = json.unwrap();
        std::string const tag = root["tag_name"].asString().unwrapOr("");
        auto const latest = VersionInfo::parse(tag);
        if (!latest || !(Mod::get()->getVersion() < latest.unwrap())) return;

        Release release;
        release.version = tag;
        release.changes = changesOf(root["body"].asString().unwrapOr(""));
        release.pageUrl = root["html_url"].asString().unwrapOr("https://github.com/KirmGG/TrycsCounter/releases");
        auto const wanted = fmt::format("trycs.counter-{}-{}.geode", kGdVersion, kPlatform);
        if (auto assets = root["assets"].asArray(); assets && *kPlatform) {
            for (auto const& asset : assets.unwrap()) {
                if (asset["name"].asString().unwrapOr("") == wanted)
                    release.assetUrl = asset["browser_download_url"].asString().unwrapOr("");
            }
        }
        log::info("Update check: {} is out", tag);
        showUpdate(std::move(release));
    });
}

} // namespace tc
