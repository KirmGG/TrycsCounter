// The library of counted runs.

#include "App.hpp"
#include "MenuStyle.hpp"
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#ifdef TC_ARGON_V1
#include <argon/argon.hpp>
#else
#include <dankmeme.argon/argon.hpp>
#endif
#if GEODE_COMP_GD_VERSION >= 22091
#include <Geode/loader/EventExport.hpp>
#else
#include <Geode/loader/Dispatch.hpp>
#endif
#include <memory>
#include <numeric>

// Server API (km7dev.server_api, used by the GDPS switchers) tells which server GD talks to. This is the one call
// of its header: without the mod it gives an empty server, so it is not a dependency.
#define MY_MOD_ID "km7dev.server_api"
namespace ServerAPIEvents {
struct Server {
    int id;
    std::string url;
    int priority;
};
#if GEODE_COMP_GD_VERSION >= 22091
GEODE_EVENT_EXPORT(Server, getCurrentServer, (), ());
#else
inline Server getCurrentServer() GEODE_EVENT_EXPORT_NORES(&getCurrentServer, ());
#endif
}
#undef MY_MOD_ID

namespace tc {

namespace {

// A run started from the library while no level was open: replayed or counted again once its level starts.
struct PendingReplay {
    std::string key;
    std::filesystem::path path;
    bool recount = false;
    bool saved = false;   // a saved run, not the last count: the new count replaces it
    bool show = false;    // only its windows, back from the run editor
};
std::optional<PendingReplay> g_pendingReplay;

// The level of a key on this device, nullptr when it is not here.
GJGameLevel* findLevel(std::string const& key) {
    if (key.starts_with("local-")) {
        auto* local = LocalLevelManager::sharedState();
        if (!local || !local->m_localLevels) return nullptr;
        for (auto* level : CCArrayExt<GJGameLevel*>(local->m_localLevels)) {
            if (saved::levelKeyOf(level) == key) return level;
        }
        return nullptr;
    }
    auto const id = utils::numFromString<int>(key);
    if (id.isErr()) return nullptr;
    auto* manager = GameLevelManager::sharedState();
    if (auto* level = manager->getSavedLevel(id.unwrap()); level && !std::string(level->m_levelString).empty())
        return level;
    // The official levels are not saved like online ones (online IDs start at 128).
    int const n = id.unwrap();
    if (n < 128 || n == 3001 || (n > 5000 && n < 5100)) return manager->getMainLevel(n, false);
    return nullptr;
}

void closeAllPopups() {
    std::vector<Ref<FLAlertLayer>> popups;
    if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
        for (auto* node : CCArrayExt<CCNode*>(scene->getChildren())) {
            if (auto* popup = typeinfo_cast<FLAlertLayer*>(node)) popups.push_back(popup);
        }
    }
    for (auto& popup : popups) {
        // Closing a question counts as its first button: it would answer again what the player just answered.
        popup->m_alertProtocol = nullptr;
        popup->keyBackClicked();
        // The button that led here can still be running in it.
        popup->retain();
        popup->autorelease();
    }
}

// Replays a saved run: in its level right away, from the main menu by opening the level.
void playRun(std::string const& key, std::filesystem::path const& path) {
    auto& s = Session::get();
    if (auto* play = PlayLayer::get()) {
        if (key != s.levelKey) {
            Notification::create("This run belongs to another level", NotificationIcon::Warning)->show();
            return;
        }
        if (s.drivesInput() || !loadSavedRun(play, path)) return;
        closeAllPopups();
        afterEndScreen([] { beginReplay(PlayLayer::get()); });
        return;
    }
    auto* level = findLevel(key);
    if (!level) {
        FLAlertLayer::create("TrycsCounter",
            "The level of this run is not on this device. Download or open it once, then try again.", "OK")->show();
        return;
    }
    g_pendingReplay = PendingReplay{key, path};
    closeAllPopups();
    CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(0.5f, levelScene(level)));
}

// Counts a run again with this version of the mod; Deep Count follows if the run had one.
void startRecount(PlayLayer* play, std::filesystem::path const& path, bool saved) {
    auto& s = Session::get();
    if (s.drivesInput() || !loadSavedRun(play, path)) return;
    s.deepAfterCount = s.deepCounted;
    if (saved) {
        s.recountPath = path;
        s.recountName = s.resultsName;
    }
    RunRecord run = s.source;
    if (s.resultsEdited == 2) {
        // With other clicks nobody knows where the run ends: counted like a macro.
        run.endTick = std::numeric_limits<int>::max() / 2;
        run.endKind = RunEnd::Completed;
        run.fromMacro = true;
        run.openEnd = true;
    }
    if (auto const error = beginCount(play, std::move(run)); !error.empty()) {
        s.deepAfterCount = false;
        s.recountPath.reset();
        showError(error);
        return;
    }
    resumeFromPause();
}

void recountRun(std::string const& key, std::filesystem::path const& path, bool saved) {
    auto& s = Session::get();
    if (auto* play = PlayLayer::get()) {
        if (key != s.levelKey) {
            Notification::create("This run belongs to another level", NotificationIcon::Warning)->show();
            return;
        }
        if (s.drivesInput()) return;
        closeAllPopups();
        startRecount(play, path, saved);
        return;
    }
    auto* level = findLevel(key);
    if (!level) {
        FLAlertLayer::create("TrycsCounter",
            "The level of this run is not on this device. Download or open it once, then try again.", "OK")->show();
        return;
    }
    g_pendingReplay = PendingReplay{key, path, true, saved};
    closeAllPopups();
    CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(0.5f, levelScene(level)));
}

// Opens the run editor. A level that is open is left for it and opens again afterwards.
void openEditor(EditRequest request) {
    closeAllPopups();
    auto* play = PlayLayer::get();
    request.fromLevel = play != nullptr;
    if (play) leaveLevelThen(play, [request = std::move(request)] { openRunEditor(request); });
    else openRunEditor(std::move(request));
}

void editRun(std::string const& key, std::filesystem::path const& path, std::string const& title) {
    auto& s = Session::get();
    auto* play = PlayLayer::get();
    if (play && (key != s.levelKey || s.drivesInput())) {
        Notification::create("This run belongs to another level", NotificationIcon::Warning)->show();
        return;
    }
    EditRequest request;
    request.level = play ? play->m_level : findLevel(key);
    if (!request.level) {
        FLAlertLayer::create("TrycsCounter",
            "The level of this run is not on this device. Download or open it once, then try again.", "OK")->show();
        return;
    }
    auto loaded = saved::load(path);
    if (loaded.isErr()) {
        Notification::create("Could not load the run: " + loaded.unwrapErr(), NotificationIcon::Error)->show();
        return;
    }
    request.key = key;
    request.path = path;
    request.title = title;
    request.data = std::move(loaded).unwrap();
    openEditor(std::move(request));
}

std::string levelLabel(std::string const& key) {
    return key.starts_with("local-") ? "Local level" : "ID " + key;
}

class RunStatsPopup;

// A run opened from a list, with what its stats and graph need.
struct OpenedRun {
    std::string key;
    std::filesystem::path path;
    std::string title;
    saved::SavedRun data;
    std::vector<int> swift;
    std::vector<double> lstar;   // per input, NaN for the clicks that are not shown
    double lstarTotal = 0.0;
    double linkedTotal = 0.0;
    double nervesTotal = 0.0;
    bool lstarReady = false;
    int lstarGeneration = 0;
    RunStatsPopup* popup = nullptr;   // the stats on screen, told when L* is ready

    RunView view() const { return RunView(data, swift); }
};

// L* of every click in the background, like computeLStar for the current results.
void computeRunLStar(std::shared_ptr<OpenedRun> const& run);

// Stats of one run: what it is, its hardest clicks, precision and marks; Graph and Play.
class RunStatsPopup : public MenuPopup {
    static constexpr float kWidth = 380.f;
    static constexpr float kHeight = 250.f;

    std::shared_ptr<OpenedRun> m_run;
    CCNode* m_lines = nullptr;

public:
    static RunStatsPopup* create(std::shared_ptr<OpenedRun> run) {
        auto* popup = new RunStatsPopup();
        if (popup->setup(std::move(run))) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

    ~RunStatsPopup() override {
        if (m_run && m_run->popup == this) m_run->popup = nullptr;
    }

    void refresh() {
        if (m_lines) m_lines->removeFromParent();
        m_lines = CCNode::create();
        m_mainLayer->addChild(m_lines);
        float y = kHeight - 52.f;
        for (auto const& line : statsLines()) {
            auto* label = CCLabelBMFont::create(line.c_str(), "chatFont.fnt");
            label->setAnchorPoint({0.f, 0.5f});
            label->setPosition({20.f, y});
            label->limitLabelWidth(kWidth - 40.f, 0.7f, 0.3f);
            m_lines->addChild(label);
            y -= 18.f;
        }
    }

protected:
    bool setup(std::shared_ptr<OpenedRun> run) {
        if (!this->initWindow(kWidth, kHeight)) return false;
        m_run = std::move(run);
        m_run->popup = this;
        this->setTitle(m_run->title.c_str());
        auto* card = darkCard({kWidth - 20.f, kHeight - 84.f});
        card->setPosition({10.f, 44.f});
        m_mainLayer->addChild(card);

        auto* menu = CCMenu::create();
        menu->setContentSize({kWidth - 40.f, 30.f});
        menu->ignoreAnchorPointForPosition(false);
        menu->setPosition({kWidth / 2.f, 24.f});
        menu->setLayout(RowLayout::create()->setGap(8.f));
        for (auto [text, tone, selector] : {
                 std::tuple{"Graph", Tone::Plain, menu_selector(RunStatsPopup::onGraph)},
                 std::tuple{"L*", Tone::Plain, menu_selector(RunStatsPopup::onLStar)},
                 std::tuple{"NaNDL", Tone::Plain, menu_selector(RunStatsPopup::onNandl)},
                 std::tuple{"Play", Tone::Blue, menu_selector(RunStatsPopup::onPlay)},
             }) {
            auto* sprite = toneButton(text, tone);
            sprite->setScale(0.7f);
            menu->addChild(CCMenuItemSpriteExtra::create(sprite, this, selector));
        }
        menu->updateLayout();
        m_mainLayer->addChild(menu);
        this->refresh();
        return true;
    }

    std::vector<std::string> statsLines() const {
        auto const& run = *m_run;
        auto const& data = run.data;
        auto const view = run.view();
        std::vector<std::string> lines;
        lines.push_back(fmt::format("{}  |  {}", data.levelName.empty() ? levelLabel(run.key) : data.levelName,
            levelLabel(run.key)));
        char const* end = data.run.endKind == RunEnd::Completed ? "completed"
            : data.run.endKind == RunEnd::Death                  ? "ended with a death"
                                                                 : "ended paused";
        lines.push_back(fmt::format("Counted {} ({}), {}, {:.1f} s", saved::formatTime(data.created),
            saved::versionLabel(data.modVersion), end, data.run.endTick / static_cast<double>(cfg::rawTps())));

        std::vector<double> windows;
        size_t hardest = 0;
        double hardestFrames = 0.0;
        int oneFrame = 0;
        for (size_t i = 0; i < data.run.events.size() && i < data.windows.size(); ++i) {
            if (!overlay::isShown(data.run.events[i], data.windows[i])) continue;
            double const frames = shownWindow(view, i);
            if (windows.empty() || frames < hardestFrames) {
                hardest = i;
                hardestFrames = frames;
            }
            if (frames <= 1.0 + 1e-9) ++oneFrame;
            windows.push_back(frames);
        }
        bool const deep = std::any_of(data.deep.begin(), data.deep.end(),
            [](DeepRange const& d) { return d.ranged() || d.broken || d.disconnected() || d.easier > 0.0; });
        lines.push_back(fmt::format("{} inputs, {} counted clicks{}", data.run.events.size(), windows.size(),
            deep ? ", with Deep Count" : ""));
        if (windows.empty()) return lines;

        auto const& event = data.run.events[hardest];
        std::string where = fmt::format("{:.2f} s", event.tick / static_cast<double>(cfg::rawTps()));
        if (data.levelLength > 0.f) where = fmt::format("{:.1f}%, {}", 100.0 * event.x / data.levelLength, where);
        lines.push_back(fmt::format("Hardest: {}{} (click #{}, {})", cfg::windowLabel(hardestFrames, cfg::digits(data.windows[hardest]), false),
            resultMarks(view, hardest), hardest + 1, where));

        auto sorted = windows;
        std::sort(sorted.begin(), sorted.end());
        double const average = std::accumulate(sorted.begin(), sorted.end(), 0.0) / static_cast<double>(sorted.size());
        lines.push_back(fmt::format("Average {} frames, median {}, {} of 1 frame or less", shortNumber(average, 2),
            shortNumber(sorted[sorted.size() / 2], 2), oneFrame));

        if (!run.lstarReady) lines.push_back("Precision L*: computing...");
        else if (run.lstarTotal > 0.0) lines.push_back(fmt::format("Precision L*: {:.2f} sigma/s, w/ Nerves {:.2f}, linked {:.2f}",
            run.lstarTotal, run.nervesTotal, run.linkedTotal));

        int dependent = 0, uncertain = 0, easier = 0, disconnected = 0, swift = 0, antiCbf = 0;
        for (size_t i = 0; i < data.run.events.size() && i < data.windows.size(); ++i) {
            if (!overlay::isShown(data.run.events[i], data.windows[i])) continue;
            if (i < data.dependent.size() && data.dependent[i]) ++dependent;
            if ((i < data.uncertain.size() && data.uncertain[i]) || data.windows[i].shortCheck) ++uncertain;
            if (hasEasierApproach(view, i)) ++easier;
            if (i < data.deep.size() && data.deep[i].disconnected()) ++disconnected;
            if (i < run.swift.size() && run.swift[i] > 0) ++swift;
            if (i < data.antiCbf.size() && data.antiCbf[i]) ++antiCbf;
        }
        std::string marks;
        auto add = [&](int count, char const* symbol) {
            if (count == 0) return;
            if (!marks.empty()) marks += ", ";
            marks += fmt::format("{}: {}", symbol, count);
        };
        add(dependent, "~");
        add(disconnected, "-");
        add(easier, "^");
        add(swift, "!");
        add(antiCbf, "* (anti-CBF)");
        add(uncertain, "?");
        if (!marks.empty()) lines.push_back("Marks: " + marks);
        return lines;
    }

    void onGraph(CCObject*) {
        auto const& run = *m_run;
        openGraph(run.view(), run.data.levelLength, run.lstarReady ? &run.lstar : nullptr, run.lstarTotal,
            run.data.precise);
    }

    void onLStar(CCObject*) {
        openLStar(lstarInputs(m_run->view()), [run = m_run] {
            computeRunLStar(run);
            if (run->popup) run->popup->refresh();
        });
    }

    // A file the calculator of the NaN GD demon list imports.
    void onNandl(CCObject*) {
        auto const inputs = lstarInputs(m_run->view());
        if (inputs.empty()) {
            Notification::create("This run has no counted clicks to export", NotificationIcon::Warning)->show();
            return;
        }
        auto rows = matjson::Value::array();
        for (auto const& input : inputs) {
            auto row = matjson::Value::object();
            row["input"] = input.number;
            row["timePosition"] = input.time;
            // The last click ends the attempt; when it is too easy to be shown its window is left out.
            if (input.window > 1e6) row["frameWindow"] = "-";
            else row["frameWindow"] = std::round(input.window * cfg::windowFps() * 1000.0) / 1000.0;
            rows.push(std::move(row));
        }
        auto settings = matjson::Value::object();
        settings["gameFps"] = static_cast<double>(cfg::windowFps());
        settings["windowFps"] = static_cast<double>(cfg::windowFps());
        settings["respawnSeconds"] = lstarParameters().respawn;
        settings["timeUnit"] = "seconds";
        auto root = matjson::Value::object();
        root["format"] = "nandl-calculator";
        root["version"] = 1;
        root["settings"] = std::move(settings);
        root["frameWindows"] = std::move(rows);

        utils::file::FilePickOptions options;
        options.defaultPath = geodePath(std::filesystem::path("nandl-calculator.json"));
        options.filters.push_back({"NaNDL calculator", {"*.json"}});
        static std::optional<arc::TaskHandle<void>> task;
        task = async::spawn(utils::file::pick(utils::file::PickMode::SaveFile, std::move(options)),
            [text = root.dump()](utils::file::PickResult result) {
                if (!result) {
                    showError("The file dialog failed: " + result.unwrapErr());
                    return;
                }
                if (!result.unwrap()) return;
                auto to = stdPath(*result.unwrap());
                if (to.extension() != ".json") to += ".json";
                if (!utils::file::writeStringSafe(geodePath(to), text)) {
                    Notification::create("Could not export to " + pathString(to), NotificationIcon::Error)->show();
                    return;
                }
                Notification::create("Exported for the NaNDL calculator", NotificationIcon::Success)->show();
            });
    }

    void onPlay(CCObject*) {
        playRun(m_run->key, m_run->path);
    }
};

void computeRunLStar(std::shared_ptr<OpenedRun> const& run) {
    std::vector<size_t> owners;
    auto inputs = lstarInputs(run->view(), &owners);
    int const generation = ++run->lstarGeneration;
    run->lstarReady = false;
    run->lstar.assign(run->data.run.events.size(), std::numeric_limits<double>::quiet_NaN());
    if (inputs.empty()) {
        run->lstarReady = true;
        return;
    }
    std::weak_ptr<OpenedRun> weak = run;
    std::thread([weak, generation, parameters = lstarParameters(), inputs = std::move(inputs), owners = std::move(owners)]() mutable {
        auto const base = precision::modelInputs(inputs, parameters);
        auto values = precision::prefixLStar(base, parameters.target);
        double const linked = precision::prefixLinkedLStar(base, values, precision::kLinkSeconds, parameters.target).back();
        double const nerves = precision::totalLStar(inputs, parameters, {.nerve = true});
        Loader::get()->queueInMainThread([weak, generation, values = std::move(values), linked, nerves, owners = std::move(owners)] {
            auto run = weak.lock();
            if (!run || generation != run->lstarGeneration) return;
            for (size_t j = 0; j < owners.size() && j < values.size(); ++j) {
                if (owners[j] < run->lstar.size()) run->lstar[owners[j]] = values[j];
            }
            run->lstarTotal = values.empty() ? 0.0 : values.back();
            run->linkedTotal = linked;
            run->nervesTotal = nerves;
            run->lstarReady = true;
            if (run->popup) run->popup->refresh();
        });
    }).detach();
}

void openRunStats(std::string const& key, std::filesystem::path const& path, std::string const& title) {
    auto loaded = saved::load(path);
    if (loaded.isErr()) {
        Notification::create("Could not load the run: " + loaded.unwrapErr(), NotificationIcon::Error)->show();
        return;
    }
    auto run = std::make_shared<OpenedRun>();
    run->key = key;
    run->path = path;
    run->title = title;
    run->data = std::move(loaded).unwrap();
    run->swift = swiftLevelsOf(run->data.run.events);
    computeRunLStar(run);
    if (auto* popup = RunStatsPopup::create(run)) popup->show();
}

// A row of a list: title, detail line and buttons on the right.
CCMenu* listRow(CCNode* list, float width, std::string const& title, std::string const& detail) {
    auto* row = CCNode::create();
    row->setContentSize({width, 40.f});
    row->setAnchorPoint({0.f, 0.f});
    row->addChild(darkCard({width, 40.f}));

    auto* name = CCLabelBMFont::create(title.c_str(), "goldFont.fnt");
    name->setAnchorPoint({0.f, 0.5f});
    name->setPosition({8.f, 28.f});
    name->limitLabelWidth(width - 230.f, 0.5f, 0.2f);
    row->addChild(name);

    auto* info = CCLabelBMFont::create(detail.c_str(), "chatFont.fnt");
    info->setAnchorPoint({0.f, 0.5f});
    info->setPosition({8.f, 11.f});
    info->limitLabelWidth(width - 230.f, 0.5f, 0.2f);
    row->addChild(info);

    // Laid out (and shrunk if needed) by the menu.
    auto* menu = CCMenu::create();
    menu->ignoreAnchorPointForPosition(false);
    menu->setAnchorPoint({1.f, 0.5f});
    menu->setContentSize({214.f, 30.f});
    menu->setPosition({width - 6.f, 20.f});
    menu->setLayout(RowLayout::create()->setGap(5.f)->setAxisAlignment(AxisAlignment::End)->setAutoScale(true));
    row->addChild(menu);
    list->addChild(row);
    return menu;
}

void rowButton(CCMenu* menu, char const* text, Tone tone, CCObject* target, SEL_MenuHandler selector, int tag) {
    auto* sprite = toneButton(text, tone);
    sprite->setScale(0.62f);
    auto* item = CCMenuItemSpriteExtra::create(sprite, target, selector);
    item->setTag(tag);
    menu->addChild(item);
}

// A round button of the game in a row.
void rowIcon(CCMenu* menu, char const* frame, CCObject* target, SEL_MenuHandler selector, int tag) {
    auto* sprite = CCSprite::createWithSpriteFrameName(frame);
    sprite->setScale(22.f / sprite->getContentSize().height);
    auto* item = CCMenuItemSpriteExtra::create(sprite, target, selector);
    item->setTag(tag);
    menu->addChild(item);
}

ScrollLayer* createList(CCNode* parent, float popupWidth, float rowWidth, float height, float y) {
    auto* list = ScrollLayer::create(CCSize{rowWidth, height});
    // Placed by its bottom left corner (Geode 6 anchors it at its centre).
    list->ignoreAnchorPointForPosition(false);
    list->setAnchorPoint({0.f, 0.f});
    list->setPosition({(popupWidth - rowWidth) / 2.f, y});
    list->m_contentLayer->setLayout(ScrollLayer::createDefaultListLayout(4.f));
    parent->addChild(list);
    return list;
}

// The level database on the site: counts other players uploaded, checked by the admin.

constexpr char const* kDatabaseUrl = "https://gdps.trycsmine.fun/tc/api/";

#if GEODE_COMP_GD_VERSION >= 22091
constexpr char const* kGdLabel = "2.2091";
#else
constexpr char const* kGdLabel = "2.2081";
#endif

// The error the site sent, or what went wrong on the way.
std::string webError(web::WebResponse& response) {
    if (auto json = response.json(); json && json.unwrap()["error"].isString()) return json.unwrap()["error"].asString().unwrap();
    if (response.code() <= 0) return "No connection to the database";
    return fmt::format("The database answered HTTP {}", response.code());
}

// The GDPS GD is connected to, as the database keeps it: its address without "https://" and "www.".
// Empty for the official servers. The site cuts it the same way.
std::string currentServer() {
    std::string url = ServerAPIEvents::getCurrentServer().url;
    for (auto& c : url) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (std::string_view prefix : {"https://", "http://", "www."}) {
        if (url.starts_with(prefix)) url.erase(0, prefix.size());
    }
    while (!url.empty() && url.back() == '/') url.pop_back();
    if (url.substr(0, url.find('/')) == "boomlings.com") return "";
    return url;
}

// The narrowest window of a run in frames, 0: none.
double hardestOf(saved::SavedRun const& data) {
    double hardest = 0.0;
    for (auto const& w : data.windows) {
        if (!w.valid) continue;
        double const f = cfg::frames(w);
        if (f > 0.0 && (hardest <= 0.0 || f < hardest)) hardest = f;
    }
    return hardest;
}

void sendUpload(matjson::Value body, bool retried);

// Two handles: a callback never replaces the task that is running it.
std::optional<arc::TaskHandle<void>> g_uploadAuth;
std::optional<arc::TaskHandle<void>> g_uploadPost;

void postUpload(matjson::Value body, bool retried) {
    auto request = web::WebRequest();
    request.userAgent("TrycsCounter");
    request.bodyJSON(body);
    g_uploadPost = async::spawn(request.post(std::string(kDatabaseUrl) + "upload.php"),
        [body = std::move(body), retried](web::WebResponse response) mutable {
            if (response.code() == 401 && !retried) {
                argon::clearToken();
                sendUpload(std::move(body), true);
                return;
            }
            if (!response.ok()) {
                showError("The upload failed: " + webError(response));
                return;
            }
            Notification::create("Uploaded: it shows for everyone once it is checked", NotificationIcon::Success)->show();
        });
}

// Gets an Argon token and sends the upload. A token Argon kept from before can be one its server no longer
// takes: then it is cleared and the account confirmed again, once.
void sendUpload(matjson::Value body, bool retried) {
    g_uploadAuth = async::spawn(argon::startAuth(), [body = std::move(body), retried](Result<std::string> token) mutable {
        if (token.isErr()) {
            showError("Could not confirm your GD account (Argon): " + token.unwrapErr());
            return;
        }
        body["token"] = token.unwrap();
        postUpload(std::move(body), retried);
    });
}

// Uploads a saved run after a GD account check. The admin accepts it before others see it.
void uploadRun(std::string const& key, std::filesystem::path const& path) {
    auto loaded = saved::load(path);
    if (loaded.isErr()) {
        showError("Could not read the run: " + loaded.unwrapErr());
        return;
    }
    auto data = std::move(loaded).unwrap();
    if (data.edited > 0) {
        showError("This run was changed in the run editor. Count it again before you upload it.");
        return;
    }
    data.borders = {};
    data.path1.clear();
    data.path2.clear();
    auto body = matjson::Value::object();
    body["level"] = std::stoi(key);
    body["levelName"] = data.levelName;
    body["name"] = data.name;
    body["gd"] = kGdLabel;
    body["modVersion"] = data.modVersion;
    body["summary"] = data.summary;
    body["hardest"] = hardestOf(data);
    body["run"] = saved::toJson(data);
    std::string const server = currentServer();
    if (!server.empty()) {
        // Argon checks accounts only on the official servers: a GDPS count goes with the name not confirmed.
        auto* account = GJAccountManager::sharedState();
        std::string name = account->m_username;
        if (name.empty()) name = GameManager::sharedState()->m_playerName;
        body["server"] = server;
        body["username"] = name;
        body["accountId"] = account->m_accountID;
        Notification::create("Uploading...", NotificationIcon::Loading)->show();
        postUpload(std::move(body), true);
        return;
    }
    Notification::create("Checking your GD account...", NotificationIcon::Loading)->show();
    sendUpload(std::move(body), false);
}

// This level's saved runs, to pick the one to upload.
class UploadPickPopup : public MenuPopup {
    static constexpr float kWidth = 420.f;
    static constexpr float kRowWidth = 380.f;
    std::string m_key;
    std::vector<saved::SavedRunInfo> m_runs;

public:
    static UploadPickPopup* create(std::string key) {
        auto* popup = new UploadPickPopup();
        if (popup->setup(std::move(key))) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

protected:
    bool setup(std::string key) {
        if (!this->initWindow(kWidth, 240.f)) return false;
        m_key = std::move(key);
        this->setTitle("Upload a saved run");
        m_runs = saved::list(m_key);
        auto* list = createList(m_mainLayer, kWidth, kRowWidth, 160.f, 30.f);
        for (size_t i = 0; i < m_runs.size(); ++i) {
            auto const& run = m_runs[i];
            auto* menu = listRow(list->m_contentLayer, kRowWidth, saved::titleOf(run),
                run.summary.empty() ? fmt::format("{} inputs", run.inputs) : run.summary);
            rowButton(menu, "Upload", Tone::Plain, this, menu_selector(UploadPickPopup::onUpload), static_cast<int>(i));
            menu->updateLayout();
        }
        list->m_contentLayer->updateLayout();
        list->scrollToTop();
        if (m_runs.empty()) {
            auto* empty = CCLabelBMFont::create("Save a counted run first", "goldFont.fnt");
            empty->setScale(0.55f);
            empty->setPosition({kWidth / 2.f, 110.f});
            m_mainLayer->addChild(empty);
        }
        return true;
    }

    void onUpload(CCObject* sender) {
        auto const index = static_cast<size_t>(static_cast<CCNode*>(sender)->getTag());
        if (index >= m_runs.size()) return;
        auto const path = m_runs[index].path;
        auto const key = m_key;
        Ref<UploadPickPopup> self = this;
        createQuickPopup("Upload run",
            fmt::format("Upload <cy>{}</c> to the TrycsCounter database? It shows with your GD name once it is checked.",
                saved::titleOf(m_runs[index])),
            "Cancel", "Upload", [self, key, path](FLAlertLayer*, bool yes) {
                if (!yes) return;
                uploadRun(key, path);
                self->onClose(nullptr);
            });
    }
};

// The counts of a level in the database: download one as a saved run, or upload your own.
class OnlineRunsPopup : public MenuPopup {
    static constexpr float kWidth = 440.f;
    static constexpr float kRowWidth = 400.f;
    std::string m_key;
    std::string m_levelName;
    std::string m_server;   // empty: the official servers
    std::function<void()> m_saved;
    ScrollLayer* m_list = nullptr;
    CCLabelBMFont* m_status = nullptr;
    matjson::Value m_counts;
    std::optional<arc::TaskHandle<void>> m_task;

public:
    static OnlineRunsPopup* create(std::string key, std::string levelName, std::function<void()> saved) {
        auto* popup = new OnlineRunsPopup();
        popup->m_saved = std::move(saved);
        if (popup->setup(std::move(key), std::move(levelName))) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

protected:
    bool setup(std::string key, std::string levelName) {
        if (!this->initWindow(kWidth, 285.f)) return false;
        m_key = std::move(key);
        m_levelName = std::move(levelName);
        m_server = currentServer();
        this->setTitle(m_server.empty() ? "Level database" : "Level database: GDPS");
        m_list = createList(m_mainLayer, kWidth, kRowWidth, 185.f, 50.f);
        m_status = CCLabelBMFont::create("Loading...", "goldFont.fnt");
        m_status->setScale(0.55f);
        m_status->setPosition({kWidth / 2.f, 143.f});
        m_mainLayer->addChild(m_status);
        auto* menu = CCMenu::create();
        menu->setPosition({kWidth / 2.f, 26.f});
        m_mainLayer->addChild(menu);
        rowButton(menu, "Upload a run", Tone::Plain, this, menu_selector(OnlineRunsPopup::onUploadPick), 0);
        this->load();
        return true;
    }

    void load() {
        auto request = web::WebRequest();
        request.userAgent("TrycsCounter");
        request.param("level", m_key);
        if (!m_server.empty()) request.param("server", m_server);
        Ref<OnlineRunsPopup> self = this;
        m_task = async::spawn(request.get(std::string(kDatabaseUrl) + "levels.php"), [self](web::WebResponse response) {
            if (!response.ok()) {
                self->m_status->setString(webError(response).c_str());
                self->m_status->limitLabelWidth(kRowWidth, 0.55f, 0.2f);
                return;
            }
            auto json = response.json();
            self->m_counts = json ? json.unwrap()["counts"] : matjson::Value::array();
            self->fillList();
        });
    }

    void fillList() {
        auto* content = m_list->m_contentLayer;
        content->removeAllChildrenWithCleanup(true);
        auto const counts = m_counts.asArray();
        size_t const size = counts ? counts.unwrap().size() : 0;
        m_status->setString("No counts for this level yet");
        m_status->setVisible(size == 0);
        for (size_t i = 0; i < size; ++i) {
            auto const& c = counts.unwrap()[i];
            std::string title = c["name"].asString().unwrapOr("");
            if (title.empty()) title = fmt::format("Count #{}", c["id"].as<int>().unwrapOr(0));
            if (c["pinned"].asBool().unwrapOr(false)) title += "  (main)";
            std::string const mode = c["clickMode"].asString().unwrapOr("");
            std::string by = "by " + c["author"].asString().unwrapOr("?");
            if (!c["confirmed"].asBool().unwrapOr(true)) by += " (not confirmed)";
            if (!mode.empty()) by += mode == "none" ? ", no CBF/CBS" : ", " + mode;
            by += fmt::format(", v{}, GD {}", c["modVersion"].asString().unwrapOr("?"), c["gd"].asString().unwrapOr("?"));
            double const hardest = c["hardest"].asDouble().unwrapOr(0.0);
            std::string stats = fmt::format("{} clicks", c["clicks"].as<int>().unwrapOr(0));
            if (hardest > 0.0) stats += fmt::format(", hardest {}f", rowNumber(hardest));
            if (auto summary = c["summary"].asString().unwrapOr(""); !summary.empty()) stats += ", " + summary;
            this->addRow(content, title, by, stats, static_cast<int>(i));
        }
        content->updateLayout();
        m_list->scrollToTop();
    }

    // Name, then author and click mode, then the numbers: two lines big enough to read.
    void addRow(CCNode* list, std::string const& title, std::string const& by, std::string const& stats, int tag) {
        constexpr float kHeight = 56.f;
        constexpr float kTextWidth = kRowWidth - 90.f;
        auto* row = CCNode::create();
        row->setContentSize({kRowWidth, kHeight});
        row->setAnchorPoint({0.f, 0.f});
        row->addChild(darkCard({kRowWidth, kHeight}));
        auto line = [&](std::string const& text, char const* font, float y, float scale) {
            auto* label = CCLabelBMFont::create(text.c_str(), font);
            label->setAnchorPoint({0.f, 0.5f});
            label->setPosition({8.f, y});
            label->limitLabelWidth(kTextWidth, scale, 0.3f);
            row->addChild(label);
        };
        line(title, "goldFont.fnt", 43.f, 0.6f);
        line(by, "chatFont.fnt", 25.f, 0.65f);
        line(stats, "chatFont.fnt", 10.f, 0.65f);
        auto* menu = CCMenu::create();
        menu->setPosition({kRowWidth - 42.f, kHeight / 2.f});
        row->addChild(menu);
        rowButton(menu, "Get", Tone::Plain, this, menu_selector(OnlineRunsPopup::onGet), tag);
        list->addChild(row);
    }

    // Saves the count as a saved run of this level, under its name and author.
    void onGet(CCObject* sender) {
        auto const counts = m_counts.asArray();
        auto const index = static_cast<size_t>(static_cast<CCNode*>(sender)->getTag());
        if (!counts || index >= counts.unwrap().size()) return;
        auto const& c = counts.unwrap()[index];
        int const id = c["id"].as<int>().unwrapOr(0);
        std::string const author = c["author"].asString().unwrapOr("?");
        auto request = web::WebRequest();
        request.userAgent("TrycsCounter");
        Ref<OnlineRunsPopup> self = this;
        Notification::create("Downloading the count...", NotificationIcon::Loading)->show();
        m_task = async::spawn(request.get(fmt::format("{}count.php?id={}", kDatabaseUrl, id)), [self, author](web::WebResponse response) {
            if (!response.ok()) {
                showError("The download failed: " + webError(response));
                return;
            }
            auto json = response.json();
            auto data = json ? saved::fromJson(json.unwrap()) : Err(std::string("not valid JSON"));
            if (data.isErr()) {
                showError("The downloaded count could not be read: " + data.unwrapErr());
                return;
            }
            auto run = std::move(data).unwrap();
            run.name = (run.name.empty() ? author : run.name + " - " + author) + " (database)";
            if (!self->m_levelName.empty()) run.levelName = self->m_levelName;
            if (auto saved = saved::save(self->m_key, std::move(run)); saved.isErr()) {
                showError("Could not save the count: " + saved.unwrapErr());
                return;
            }
            Notification::create("Saved: it is in Saved Runs", NotificationIcon::Success)->show();
            if (self->m_saved) self->m_saved();
        });
    }

    void onUploadPick(CCObject*) {
        if (auto* popup = UploadPickPopup::create(m_key)) popup->show();
    }
};

// The runs of one level: the last count and the saved runs.
class SavedRunsPopup : public MenuPopup {
    static constexpr float kWidth = 440.f;
    static constexpr float kRowWidth = 400.f;
    // Tag of the last count row (saved runs are tagged by their index).
    static constexpr int kLastCountTag = -1;

    std::string m_key;
    std::string m_levelName;
    std::optional<saved::SavedRunInfo> m_last;
    std::vector<saved::SavedRunInfo> m_runs;
    ScrollLayer* m_list = nullptr;
    CCLabelBMFont* m_empty = nullptr;
    std::function<void()> m_changed;   // a run was saved, renamed or deleted

public:
    static SavedRunsPopup* create(std::string key, std::string levelName, std::function<void()> changed = {}) {
        auto* popup = new SavedRunsPopup();
        popup->m_changed = std::move(changed);
        if (popup->setup(std::move(key), std::move(levelName))) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

protected:
    bool setup(std::string key, std::string levelName) {
        if (!this->initWindow(kWidth, 285.f)) return false;
        m_key = std::move(key);
        m_levelName = std::move(levelName);
        this->setTitle(m_levelName.empty() ? "Saved Runs" : m_levelName.c_str());
        m_list = createList(m_mainLayer, kWidth, kRowWidth, 185.f, 50.f);
        auto* menu = CCMenu::create();
        menu->setPosition({kWidth / 2.f, 26.f});
        m_mainLayer->addChild(menu);
        rowButton(menu, "Import .tfwc", Tone::Plain, this, menu_selector(SavedRunsPopup::onImport), 0);
        // Online levels only: the database knows levels by their ID.
        if (!m_key.starts_with("local-") && m_key != "unknown")
            rowButton(menu, "Level database", Tone::Plain, this, menu_selector(SavedRunsPopup::onDatabase), 0);
        menu->ignoreAnchorPointForPosition(false);
        menu->setContentSize({kWidth - 40.f, 30.f});
        menu->setLayout(RowLayout::create()->setGap(8.f));
        m_empty = CCLabelBMFont::create("No runs for this level", "goldFont.fnt");
        m_empty->setScale(0.55f);
        m_empty->setPosition({kWidth / 2.f, 143.f});
        m_mainLayer->addChild(m_empty);
        this->refresh();
        return true;
    }

    // The results of this level are on screen: a run can be shown there.
    bool inLevel() const {
        return PlayLayer::get() && Session::get().levelKey == m_key;
    }

    // The files changed: the list and whoever opened it.
    void changed() {
        this->refresh();
        if (m_changed) m_changed();
    }

    void refresh() {
        m_last = saved::lastCount(m_key);
        m_runs = saved::list(m_key);
        auto* content = m_list->m_contentLayer;
        content->removeAllChildrenWithCleanup(true);
        m_empty->setVisible(m_runs.empty() && !m_last);
        if (m_last) {
            auto* menu = listRow(content, kRowWidth, "Last count", detailOf(*m_last, false));
            if (countsOtherwise(*m_last))
                rowButton(menu, "Recount", Tone::Green, this, menu_selector(SavedRunsPopup::onRecount), kLastCountTag);
            rowButton(menu, "Stats", Tone::Plain, this, menu_selector(SavedRunsPopup::onStats), kLastCountTag);
            rowButton(menu, "Play", Tone::Blue, this, menu_selector(SavedRunsPopup::onPlay), kLastCountTag);
            rowButton(menu, "Save", Tone::Plain, this, menu_selector(SavedRunsPopup::onKeep), kLastCountTag);
            rowButton(menu, "Export", Tone::Plain, this, menu_selector(SavedRunsPopup::onExport), kLastCountTag);
            rowIcon(menu, "GJ_editBtn_001.png", this, menu_selector(SavedRunsPopup::onEdit), kLastCountTag);
            rowIcon(menu, "GJ_deleteBtn_001.png", this, menu_selector(SavedRunsPopup::onDelete), kLastCountTag);
            menu->updateLayout();
        }
        for (size_t i = 0; i < m_runs.size(); ++i) {
            auto const& run = m_runs[i];
            auto* menu = listRow(content, kRowWidth, saved::titleOf(run), detailOf(run, !run.name.empty()));
            int const tag = static_cast<int>(i);
            if (countsOtherwise(run))
                rowButton(menu, "Recount", Tone::Green, this, menu_selector(SavedRunsPopup::onRecount), tag);
            if (inLevel()) rowButton(menu, "Show", Tone::Plain, this, menu_selector(SavedRunsPopup::onShow), tag);
            rowButton(menu, "Stats", Tone::Plain, this, menu_selector(SavedRunsPopup::onStats), tag);
            rowButton(menu, "Play", Tone::Blue, this, menu_selector(SavedRunsPopup::onPlay), tag);
            rowButton(menu, "Name", Tone::Plain, this, menu_selector(SavedRunsPopup::onRename), tag);
            rowButton(menu, "Export", Tone::Plain, this, menu_selector(SavedRunsPopup::onExport), tag);
            rowIcon(menu, "GJ_editBtn_001.png", this, menu_selector(SavedRunsPopup::onEdit), tag);
            rowIcon(menu, "GJ_deleteBtn_001.png", this, menu_selector(SavedRunsPopup::onDelete), tag);
            menu->updateLayout();
        }
        content->updateLayout();
        m_list->scrollToTop();
    }

    // Edited by hand, counted by an older version, or with other Decimals than the ones picked now.
    static bool countsOtherwise(saved::SavedRunInfo const& run) {
        return run.edited > 0 || saved::olderVersion(run.modVersion) ||
            run.digits != cfg::digits(cfg::countStep(), cfg::countUnits());
    }

    static std::string detailOf(saved::SavedRunInfo const& run, bool withDate) {
        std::string detail = run.summary.empty() ? fmt::format("{} inputs", run.inputs) : run.summary;
        if (withDate || run.path.extension() != ".json") detail = saved::formatTime(run.created) + "  " + detail;
        if (run.deep) detail += ", deep";
        if (run.edited > 0) detail += ", edited";
        return detail + ", " + saved::versionLabel(run.modVersion);
    }

    saved::SavedRunInfo const* runOf(CCObject* sender) const {
        int const tag = static_cast<CCNode*>(sender)->getTag();
        if (tag == kLastCountTag) return m_last ? &*m_last : nullptr;
        auto const index = static_cast<size_t>(tag);
        return index < m_runs.size() ? &m_runs[index] : nullptr;
    }

    std::string titleOf(CCObject* sender) const {
        int const tag = static_cast<CCNode*>(sender)->getTag();
        auto const* run = runOf(sender);
        return tag == kLastCountTag || !run ? "Last count" : saved::titleOf(*run);
    }

    // Makes the run the current results: its markers show in attempts.
    void onShow(CCObject* sender) {
        auto const* run = runOf(sender);
        auto* play = PlayLayer::get();
        if (!run || !play || !inLevel() || Session::get().drivesInput()) return;
        if (loadSavedRun(play, run->path))
            Notification::create(fmt::format("Showing {}", saved::titleOf(*run)), NotificationIcon::Success)->show();
    }

    void onStats(CCObject* sender) {
        if (auto const* run = runOf(sender)) openRunStats(m_key, run->path, titleOf(sender));
    }

    void onPlay(CCObject* sender) {
        if (auto const* run = runOf(sender)) playRun(m_key, run->path);
    }

    void onRecount(CCObject* sender) {
        auto const* run = runOf(sender);
        if (!run) return;
        auto const path = run->path;
        bool const savedRun = static_cast<CCNode*>(sender)->getTag() != kLastCountTag;
        auto const key = m_key;
        createQuickPopup("Recount",
            fmt::format("Count <cy>{}</c> again with v{} and <cg>{}</c>{}? {}", titleOf(sender), saved::currentModVersion(),
                cfg::countDecimals() == 0 ? std::string("whole frames") : fmt::format("{} decimals", cfg::countDecimals()),
                run->deep ? ", then Deep Count" : "",
                savedRun ? "The new count replaces the saved run." : ""),
            "Cancel", "Recount", [key, path, savedRun](FLAlertLayer*, bool go) {
                if (go) recountRun(key, path, savedRun);
            });
    }

    // The last count becomes a saved run under a name.
    void onEdit(CCObject* sender) {
        if (auto const* run = runOf(sender)) editRun(m_key, run->path, titleOf(sender));
    }

    void onKeep(CCObject*) {
        if (!m_last) return;
        auto const path = m_last->path;
        auto const key = m_key;
        Ref<SavedRunsPopup> self = this;
        askName("Save run", "Run " + saved::formatTime(m_last->created), [self, path, key](std::string name) {
            auto loaded = saved::load(path);
            if (loaded.isErr()) {
                Notification::create("Could not load the run: " + loaded.unwrapErr(), NotificationIcon::Error)->show();
                return;
            }
            auto data = std::move(loaded).unwrap();
            data.name = name;
            data.created = 0;
            if (auto saved = saved::save(key, std::move(data)); saved.isErr()) {
                Notification::create("Could not save the run: " + saved.unwrapErr(), NotificationIcon::Error)->show();
                return;
            }
            saved::removeLastCount(key);
            auto& s = Session::get();
            if (s.resultsKey == key && !s.resultsSaved) {
                s.resultsSaved = true;
                s.resultsName = name;
            }
            Notification::create("Run saved", NotificationIcon::Success)->show();
            self->changed();
        });
    }

    // A run as a .tfwc file, to share it or to use it on a copy of the level.
    void onExport(CCObject* sender) {
        auto const* run = runOf(sender);
        if (!run) return;
        auto const from = run->path;
        std::string name = (m_levelName.empty() ? std::string("run") : m_levelName) + " - " + titleOf(sender);
        for (auto& c : name) {
            if (std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos) c = '_';
        }
        utils::file::FilePickOptions options;
        options.defaultPath = geodePath(std::filesystem::path(std::u8string(reinterpret_cast<char8_t const*>(name.data()), name.size()) + u8".tfwc"));
        options.filters.push_back({"TrycsCounter runs", {"*.tfwc"}});
        static std::optional<arc::TaskHandle<void>> task;
        task = async::spawn(utils::file::pick(utils::file::PickMode::SaveFile, std::move(options)),
            [from](utils::file::PickResult result) {
                if (!result) {
                    showError("The file dialog failed: " + result.unwrapErr());
                    return;
                }
                if (!result.unwrap()) return;
                auto to = stdPath(*result.unwrap());
                if (to.extension() != ".tfwc") to += ".tfwc";
                auto text = utils::file::readString(geodePath(from));
                if (!text || !utils::file::writeStringSafe(geodePath(to), text.unwrap())) {
                    Notification::create("Could not export the run to " + pathString(to), NotificationIcon::Error)->show();
                    return;
                }
                Notification::create("Run exported", NotificationIcon::Success)->show();
            });
    }

    void onDatabase(CCObject*) {
        Ref<SavedRunsPopup> self = this;
        if (auto* popup = OnlineRunsPopup::create(m_key, m_levelName, [self] { self->changed(); })) popup->show();
    }

    // A .tfwc file becomes a saved run of this level, also when it was made on another copy of it.
    void onImport(CCObject*) {
        utils::file::FilePickOptions options;
        options.filters.push_back({"TrycsCounter runs", {"*.tfwc"}});
        Ref<SavedRunsPopup> self = this;
        static std::optional<arc::TaskHandle<void>> task;
        task = async::spawn(utils::file::pick(utils::file::PickMode::OpenFile, std::move(options)),
            [self](utils::file::PickResult result) {
                if (!result) {
                    showError("The file dialog failed: " + result.unwrapErr());
                    return;
                }
                if (!result.unwrap()) return;
                auto loaded = saved::load(stdPath(*result.unwrap()));
                if (loaded.isErr()) {
                    showError("This is not a run of TrycsCounter: " + loaded.unwrapErr());
                    return;
                }
                auto data = std::move(loaded).unwrap();
                if (!self->m_levelName.empty()) data.levelName = self->m_levelName;
                if (auto saved = saved::save(self->m_key, std::move(data)); saved.isErr()) {
                    Notification::create("Could not save the run: " + saved.unwrapErr(), NotificationIcon::Error)->show();
                    return;
                }
                Notification::create("Run imported", NotificationIcon::Success)->show();
                self->changed();
            });
    }

    void onRename(CCObject* sender) {
        auto const* run = runOf(sender);
        if (!run) return;
        auto const path = run->path;
        Ref<SavedRunsPopup> self = this;
        askName("Rename run", run->name, [self, path](std::string name) {
            auto const result = saved::rename(path, name);
            if (result.isErr()) {
                Notification::create("Could not rename the run: " + result.unwrapErr(), NotificationIcon::Error)->show();
                return;
            }
            // The shown results are this run: keep the name for the replay intro.
            auto& s = Session::get();
            if (s.resultsSaved && s.resultsKey == self->m_key) s.resultsName = name;
            self->changed();
        });
    }

    void onDelete(CCObject* sender) {
        auto const* run = runOf(sender);
        if (!run) return;
        auto const path = run->path;
        bool const last = static_cast<CCNode*>(sender)->getTag() == kLastCountTag;
        Ref<SavedRunsPopup> self = this;
        createQuickPopup("Delete run", fmt::format("Delete <cy>{}</c>? This cannot be undone.", titleOf(sender)),
            "Cancel", "Delete", [self, path, last](FLAlertLayer*, bool remove) {
                if (!remove) return;
                // The last count on screen goes with its file.
                auto& s = Session::get();
                if (last && self->inLevel() && s.resultsKey == self->m_key && !s.resultsSaved) {
                    clearResults(PlayLayer::get());
                    self->changed();
                    return;
                }
                std::error_code ec;
                saved::removeRun(path, ec);
                if (ec) {
                    Notification::create("Could not delete the run: " + ec.message(), NotificationIcon::Error)->show();
                    return;
                }
                self->changed();
            });
    }
};

// One level of the library.
struct LevelEntry {
    std::string key;
    std::string name;
    size_t saved = 0;
    bool lastCount = false;
    int64_t newest = 0;
    std::filesystem::path newestPath;   // the run shown when the level opens
};

std::vector<LevelEntry> libraryLevels() {
    std::vector<LevelEntry> levels;
    for (auto const& key : saved::levelKeys()) {
        auto const runs = saved::list(key);
        auto const last = saved::lastCount(key);
        if (runs.empty() && !last) continue;
        LevelEntry entry;
        entry.key = key;
        entry.saved = runs.size();
        entry.lastCount = last.has_value();
        // The same choice as loadLevelResults: the last count when it is newer.
        auto const& newest = last && (runs.empty() || last->created > runs.front().created) ? *last : runs.front();
        entry.newest = newest.created;
        entry.newestPath = newest.path;
        entry.name = newest.levelName;
        for (auto const& run : runs) {
            if (!entry.name.empty()) break;
            entry.name = run.levelName;
        }
        if (entry.name.empty()) entry.name = levelLabel(key);
        levels.push_back(std::move(entry));
    }
    std::sort(levels.begin(), levels.end(), [](LevelEntry const& a, LevelEntry const& b) { return a.newest > b.newest; });
    return levels;
}

// Every level with counted runs, newest first.
class LibraryPopup : public MenuPopup {
    static constexpr float kWidth = 440.f;
    static constexpr float kHeight = 280.f;
    static constexpr float kRowWidth = 400.f;

    std::vector<LevelEntry> m_levels;
    ScrollLayer* m_list = nullptr;
    CCLabelBMFont* m_summary = nullptr;
    CCLabelBMFont* m_empty = nullptr;

public:
    static LibraryPopup* create() {
        auto* popup = new LibraryPopup();
        if (popup->setup()) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

protected:
    bool setup() {
        if (!this->initWindow(kWidth, kHeight)) return false;
        this->setTitle("TrycsCounter");
        m_summary = CCLabelBMFont::create("", "chatFont.fnt");
        m_summary->setScale(0.6f);
        m_summary->setPosition({kWidth / 2.f, kHeight - 42.f});
        m_mainLayer->addChild(m_summary);
        m_list = createList(m_mainLayer, kWidth, kRowWidth, 190.f, 30.f);
        m_empty = CCLabelBMFont::create("No counted runs yet.\nCount a run in a level: pause > TC.", "goldFont.fnt");
        m_empty->setScale(0.5f);
        m_empty->setAlignment(kCCTextAlignmentCenter);
        m_empty->setPosition({kWidth / 2.f, 125.f});
        m_mainLayer->addChild(m_empty);

        // Settings and the folder with every run, bottom right.
        auto* icons = CCMenu::create();
        icons->setContentSize({70.f, 26.f});
        icons->ignoreAnchorPointForPosition(false);
        icons->setAnchorPoint({1.f, 0.5f});
        icons->setPosition({kWidth - 8.f, 16.f});
        icons->setLayout(RowLayout::create()->setGap(6.f)->setAxisAlignment(AxisAlignment::End));
        for (auto [frame, selector] : {
                 std::pair{"gj_folderBtn_001.png", menu_selector(LibraryPopup::onFolder)},
                 std::pair{"GJ_optionsBtn_001.png", menu_selector(LibraryPopup::onSettings)},
             }) {
            auto* sprite = CCSprite::createWithSpriteFrameName(frame);
            if (!sprite) continue;
            sprite->setScale(24.f / std::max(1.f, sprite->getContentHeight()));
            icons->addChild(CCMenuItemSpriteExtra::create(sprite, this, selector));
        }
        icons->updateLayout();
        m_mainLayer->addChild(icons);
        this->refresh();
        return true;
    }

    void refresh() {
        m_levels = libraryLevels();
        size_t saved = 0;
        for (auto const& level : m_levels) saved += level.saved;
        m_summary->setString(fmt::format("{} level{}, {} saved run{}", m_levels.size(), m_levels.size() == 1 ? "" : "s",
            saved, saved == 1 ? "" : "s").c_str());
        auto* content = m_list->m_contentLayer;
        content->removeAllChildrenWithCleanup(true);
        m_empty->setVisible(m_levels.empty());
        for (size_t i = 0; i < m_levels.size(); ++i) {
            auto const& level = m_levels[i];
            std::string detail = fmt::format("{}  |  {} saved run{}{}  |  {}", levelLabel(level.key), level.saved,
                level.saved == 1 ? "" : "s", level.lastCount ? " + last count" : "", saved::formatTime(level.newest));
            auto* menu = listRow(content, kRowWidth, level.name, detail);
            rowButton(menu, "Runs", Tone::Plain, this, menu_selector(LibraryPopup::onRuns), static_cast<int>(i));
            rowButton(menu, "Play", Tone::Blue, this, menu_selector(LibraryPopup::onPlay), static_cast<int>(i));
            menu->updateLayout();
        }
        content->updateLayout();
        m_list->scrollToTop();
    }

    LevelEntry const* levelOf(CCObject* sender) const {
        auto const index = static_cast<size_t>(static_cast<CCNode*>(sender)->getTag());
        return index < m_levels.size() ? &m_levels[index] : nullptr;
    }

    void onRuns(CCObject* sender) {
        auto const* level = levelOf(sender);
        if (!level) return;
        Ref<LibraryPopup> self = this;
        if (auto* popup = SavedRunsPopup::create(level->key, level->name, [self] { self->refresh(); })) popup->show();
    }

    // Replays the newest run of the level.
    void onPlay(CCObject* sender) {
        if (auto const* level = levelOf(sender)) playRun(level->key, level->newestPath);
    }

    void onFolder(CCObject*) {
        auto const dir = stdPath(Mod::get()->getSaveDir()) / "runs";
        (void)utils::file::createDirectoryAll(geodePath(dir));
        utils::file::openFolder(geodePath(dir));
    }

    void onSettings(CCObject*) {
        geode::openSettingsPopup(Mod::get());
    }
};

} // namespace

void openLibrary() {
    if (auto* popup = LibraryPopup::create()) popup->show();
}

void openSavedRuns(std::string const& key, std::string const& levelName) {
    if (auto* popup = SavedRunsPopup::create(key, levelName)) popup->show();
}

// The counted run the level shows, saved or not.
void editResults(PlayLayer* play) {
    auto& s = Session::get();
    if (!resultsForLevel(play)) return;
    std::error_code ec;
    if (s.resultsSaved && std::filesystem::exists(s.resultsPath, ec)) {
        auto const info = saved::infoOf(s.resultsPath);
        editRun(s.levelKey, s.resultsPath, info ? saved::titleOf(*info) : "Saved run");
        return;
    }
    saveLastCount(play);
    editRun(s.levelKey, saved::lastCountPath(s.levelKey), "Last count");
}

// A recorded attempt that was not counted. It has no file: saving it in the editor makes a saved run.
void editAttempt(PlayLayer* play, RunRecord run) {
    EditRequest request;
    request.key = Session::get().levelKey;
    request.title = "Attempt";
    request.level = play->m_level;
    request.data.windows.assign(run.events.size(), WindowResult{});
    request.data.run = std::move(run);
    request.data.levelName = saved::levelNameOf(play);
    request.data.levelLength = play->m_levelLength;
    request.data.modVersion = saved::currentModVersion();
    openEditor(std::move(request));
}

// Back from the run editor: count the run, go back into the level, or show the list of runs again.
void runEditorClosed(EditRequest request, bool recount) {
    if (request.find) return findWindow(std::move(request));
    onceSceneIsBack(request.level, [request, recount] {
        bool const savedRun = request.path.extension() == ".json";
        if (recount) return recountRun(request.key, request.path, savedRun);
        if (!request.fromLevel) return openSavedRuns(request.key, request.data.levelName);
        // An attempt that was not saved has no file.
        if (!request.path.empty()) g_pendingReplay = PendingReplay{request.key, request.path, false, savedRun, true};
        onceSceneIsBack(request.level);
    });
}

// The level of a run started from the library runs: replay the run.
void startPendingReplay(PlayLayer* play) {
    if (!g_pendingReplay || !play) return;
    if (CCDirector::sharedDirector()->getRunningScene() != play->getParent()) return;
    auto const pending = std::move(*g_pendingReplay);
    g_pendingReplay.reset();
    auto& s = Session::get();
    if (pending.key != s.levelKey || s.drivesInput()) return;
    if (pending.show) {
        loadSavedRun(play, pending.path);
        play->pauseGame(false);
        return;
    }
    if (pending.recount) {
        startRecount(play, pending.path, pending.saved);
        return;
    }
    if (!loadSavedRun(play, pending.path)) return;
    play->pauseGame(false);
    beginReplay(play);
}

} // namespace tc
