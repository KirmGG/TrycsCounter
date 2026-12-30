// The name popup and the intro card of a replay.

#include "App.hpp"
#include "MenuStyle.hpp"

namespace tc {

// Closes the pause menu (if it is open) and lets the game run.
void resumeFromPause() {
    if (Session::get().reopening != Session::Reopening::No) return;
    if (auto* scene = CCDirector::sharedDirector()->getRunningScene()) {
        if (auto* pause = scene->getChildByType<PauseLayer>(0)) pause->onResume(nullptr);
    }
}

// The pause menu is open. m_isPaused alone is not enough: after the end screen's Retry it can stay set while the level
// runs.
bool pauseMenuOpen(PlayLayer* play) {
    if (!play || !play->m_isPaused) return false;
    auto* scene = CCDirector::sharedDirector()->getRunningScene();
    return scene && scene->getChildByType<PauseLayer>(0);
}

// The game will not pause once the level end animation started (the last trial reached the end): the level starts
// again first.
void pauseLevel(PlayLayer* play) {
    if (play->m_levelEndAnimationStarted || play->m_hasCompletedLevel) play->resetLevel();
    if (!pauseMenuOpen(play)) play->pauseGame(false);
}

namespace {

// Name of the measurement, like NaN GD's title cards.
struct CounterName {
    std::string title;      // "CBF Window"
    std::string rate;       // "@2,400HzP"
    std::string header;     // "240Hz "Frames" w/ Syzzi's CBF"
};

std::string groupThousands(long long value) {
    std::string digits = std::to_string(value);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<size_t>(i), ",");
    return digits;
}

CounterName counterName(Session const& s) {
    int const fps = cfg::windowFps();
    // How the windows were measured, not how the run was recorded.
    bool const cbf = s.precise && s.units > 1;
    double const subPerFrame = static_cast<double>(cfg::kRawTicksPerPhysicsFrame * std::max(1, s.units)) /
        std::max(1, s.stepTicks);
    long long const subFps = std::llround(subPerFrame * cfg::tps());
    if (cbf) return {"CBF Window", "@" + groupThousands(subFps) + "HzP", fmt::format("{}Hz \"Frames\" w/ Syzzi's CBF", fps)};
    if (s.precise) return {"Frame Window", "@" + groupThousands(subFps) + "HzP",
        fmt::format("{}Hz \"Frames\" w/ Click Between Steps", fps)};
    return {"Frame Window", fmt::format("@{}FPS", fps), fmt::format("{}Hz Frames", fps)};
}

// Black title card shown before a replay.
class ReplayIntro : public CCLayerColor {
    static constexpr float kFadeSeconds = 2.f;
    std::function<void()> m_done;
    bool m_finished = false;

public:
    static ReplayIntro* create(std::function<void()> done) {
        auto* layer = new ReplayIntro();
        if (layer->setup(std::move(done))) {
            layer->autorelease();
            return layer;
        }
        delete layer;
        return nullptr;
    }

    void registerWithTouchDispatcher() override {
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(this, -1000, true);
    }

    bool ccTouchBegan(CCTouch*, CCEvent*) override {
        this->finish();
        return true;
    }

    void keyBackClicked() override {
        this->finish();
    }

    void finish() {
        if (m_finished) return;
        m_finished = true;
        auto done = std::move(m_done);
        Ref<ReplayIntro> self = this;
        this->setTouchEnabled(false);
        this->setKeypadEnabled(false);
        this->removeFromParentAndCleanup(true);
        if (done) done();
        // The replay did not start: the pause menu is still there and needs the cursor.
        if (pauseMenuOpen(PlayLayer::get())) showMouse(true);
    }

    void onEnter() override {
        CCLayerColor::onEnter();
        showMouse(false);
    }

    // The level was left while the card was up.
    void onExit() override {
        CCLayerColor::onExit();
        if (!m_finished) showMouse(true);
    }

protected:
    static void showMouse(bool show) {
#ifdef GEODE_IS_DESKTOP
        if (show) PlatformToolbox::showCursor();
        else PlatformToolbox::hideCursor();
#endif
    }

    static CCLabelBMFont* text(CCNode* parent, std::string const& value, CCPoint pos, CCPoint anchor, float scale,
        ccColor3B color = {255, 255, 255}) {
        auto* label = CCLabelBMFont::create(value.c_str(), "bigFont.fnt");
        if (!label) return nullptr;
        label->setAnchorPoint(anchor);
        label->setScale(scale);
        label->setColor(color);
        label->setPosition(pos);
        parent->addChild(label);
        return label;
    }

    static void fitWidth(CCLabelBMFont* label, float width) {
        if (!label) return;
        float const w = label->getScaledContentSize().width;
        if (w > width) label->setScale(label->getScale() * width / w);
    }

    bool setup(std::function<void()> done) {
        if (!CCLayerColor::initWithColor({0, 0, 0, 255})) return false;
        m_done = std::move(done);
        this->setID("replay-intro"_spr);
        auto const& s = Session::get();
        auto* play = PlayLayer::get();
        auto const size = CCDirector::sharedDirector()->getWinSize();
        float const w = size.width;
        float const h = size.height;
        auto const name = counterName(s);

        // Left: the level and what it is, then the counter.
        float const left = w * 0.045f;
        float const leftWidth = w * 0.47f;
        std::string level = play && play->m_level ? std::string(play->m_level->m_levelName) : "Level";
        std::string creator = play && play->m_level ? std::string(play->m_level->m_creatorName) : "";
        std::string subtitle = !s.resultsName.empty() ? s.resultsName : creator.empty() ? "" : "by " + creator;
        if (s.borderReplay) {
            // The card of the hitborders replay: the level and what the colours of the picked look mean.
            bool const grown = hitborderLook().kind == HitborderKind::Real;
            fitWidth(text(this, level, {w / 2.f, h * 0.8f}, {0.5f, 0.5f}, 1.1f), w * 0.9f);
            fitWidth(text(this, "Hitborders", {w / 2.f, h * 0.64f}, {0.5f, 0.5f}, 1.f), w * 0.9f);
            fitWidth(text(this, grown ? "(Every hitbox grown by yours: your icon is a point)" : "(Only projections)", {w / 2.f, h * 0.55f}, {0.5f, 0.5f}, 0.7f), w * 0.9f);
            std::vector<HitborderLegendLine> lines;
            for (auto line : hitborderLegend()) {
                if (line.name.empty()) continue;
                // "Where ..." and "The path ..." go on as a sentence.
                bool const sentence = line.text.starts_with("Where") || line.text.starts_with("The ");
                line.text[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(line.text[0])));
                line.text = (sentence ? " is " : ": ") + line.text;
                lines.push_back(std::move(line));
            }
            if (cfg::flag("hitborders-rings")) lines.push_back({"Rings", {255, 255, 255}, " are the frame windows of your clicks"});
            float y = h * 0.43f;
            float const step = h * std::min(0.075f, 0.37f / static_cast<float>(std::max<size_t>(1, lines.size() - 1)));
            for (auto const& line : lines) {
                auto* name = text(this, "(" + line.name + ")", {0.f, y}, {0.f, 0.5f}, 0.6f, line.color);
                auto* rest = text(this, line.text, {0.f, y}, {0.f, 0.5f}, 0.6f);
                if (name && rest) {
                    float const width = name->getScaledContentSize().width + rest->getScaledContentSize().width;
                    float const scale = std::min(1.f, w * 0.9f / width);
                    name->setScale(name->getScale() * scale);
                    rest->setScale(rest->getScale() * scale);
                    name->setPositionX((w - width * scale) / 2.f);
                    rest->setPositionX(name->getPositionX() + name->getScaledContentSize().width);
                }
                y -= step;
            }
        } else {
            fitWidth(text(this, level, {left, h * 0.79f}, {0.f, 0.5f}, 0.95f), leftWidth);
            if (!subtitle.empty()) fitWidth(text(this, subtitle, {left, h * 0.69f}, {0.f, 0.5f}, 0.95f), leftWidth);
            auto const counter = fmt::format("Counter ({}F)", cfg::maxDisplayFrames());
            float y = h * 0.49f;
            for (auto const& line : {name.title, counter, name.rate}) {
                fitWidth(text(this, line, {left, y}, {0.f, 0.5f}, 0.95f), leftWidth);
                y -= h * 0.1f;
            }

            // Bottom left: what the number in the corner of the replay will be.
            fitWidth(text(this, "(Precision is not Difficulty)", {left * 0.3f, 30.f}, {0.f, 0.5f}, 0.5f, {130, 130, 130}),
                leftWidth);
            if (auto* precision = text(this, "Raw Precision (24h) in o/s", {left * 0.3f, 11.f}, {0.f, 0.5f}, 0.5f)) {
                fitWidth(precision, leftWidth);
                this->addSigmaTail(precision);
            }

            // Right: the buckets from the widest to the hardest, with rate and time.
            float const right = w - w * 0.035f;
            float const rightWidth = w * 0.5f;
            int const fps = cfg::windowFps();
            auto const& rowsOf = cfg::counterRows(s.precise);
            size_t const rows = rowsOf.count();
            float const line = (h - 14.f) / (1.f + 2.f * static_cast<float>(rows));
            float ry = h - 12.f;
            fitWidth(text(this, name.header, {right, ry}, {1.f, 0.5f}, 0.55f), rightWidth);
            ry -= line;
            for (size_t i = rows; i-- > 0;) {
                auto const [lo, hi] = rowsOf.bounds(i);
                auto const color = overlay::bucketColor(i, s.precise);
                std::string frames;
                std::string rate;
                std::string ms;
                auto num = [](double v) { return rowNumber(v); };
                if (lo == hi) {
                    frames = fmt::format("{} Frame{}", num(lo), lo == 1.0 ? "" : "s");
                    rate = fmt::format("({:.0f}Hz FP)", fps / lo);
                    ms = fmt::format("({:.1f}ms)", lo * 1000.0 / fps);
                } else {
                    frames = fmt::format("{}-{} Frames", num(lo), num(hi));
                    rate = lo <= 0.0 ? fmt::format("(>{}Hz FP)", fps) : fmt::format("(<{:.0f}Hz FP)", fps / lo);
                    ms = fmt::format("({:.1f}-{:.1f}ms)", lo * 1000.0 / fps, hi * 1000.0 / fps);
                }
                float const scale = std::min(0.55f, line / 22.f);
                fitWidth(text(this, frames + " " + rate, {right, ry}, {1.f, 0.5f}, scale, color), rightWidth);
                ry -= line;
                fitWidth(text(this, ms, {right, ry}, {1.f, 0.5f}, scale, color), rightWidth);
                ry -= line;
            }

        }

        this->setTouchEnabled(true);
        this->setKeypadEnabled(true);
        float const seconds = std::max(0.5f, cfg::real("intro-seconds"));
        // The black card stays, only the text fades in and out.
        float const fade = std::min(kFadeSeconds, seconds / 2.f);
        for (auto* child : CCArrayExt<CCNode*>(this->getChildren())) {
            auto* rgba = typeinfo_cast<CCRGBAProtocol*>(child);
            if (!rgba) continue;
            rgba->setOpacity(0);
            child->runAction(CCSequence::create(CCFadeTo::create(fade, 255), CCDelayTime::create(seconds - fade * 2.f),
                CCFadeTo::create(fade, 0), nullptr));
        }
        this->runAction(CCSequence::create(CCDelayTime::create(seconds),
            CCCallFunc::create(this, callfunc_selector(ReplayIntro::finish)), nullptr));
        return true;
    }

    // The fonts have no "σ": the last "o" of the label gets the tail of one.
    void addSigmaTail(CCLabelBMFont* label) {
        auto* glyphs = label->getChildren();
        std::string const value = label->getString();
        size_t const at = value.rfind('o');
        if (!glyphs || at == std::string::npos || at >= glyphs->count()) return;
        auto* glyph = typeinfo_cast<CCSprite*>(glyphs->objectAtIndex(at));
        if (!glyph) return;
        auto const box = glyph->boundingBox();
        auto const t = label->nodeToParentTransform();
        auto const from = CCPointApplyAffineTransform({box.getMaxX() - box.size.width * 0.25f, box.getMaxY() - box.size.height * 0.2f}, t);
        auto const to = CCPointApplyAffineTransform({box.getMaxX() + box.size.width * 0.3f, box.getMaxY() - box.size.height * 0.2f}, t);
        float const thickness = std::max(1.f, box.size.height * label->getScaleY() * 0.11f);
        auto const color = label->getColor();
        auto* tail = CCLayerColor::create({color.r, color.g, color.b, 255}, std::max(1.f, to.x - from.x), thickness);
        tail->setPosition({from.x, from.y - thickness / 2.f});
        this->addChild(tail);
    }
};

} // namespace

// Starts the replay of the counted run, after the intro when it is enabled.
void beginReplay(PlayLayer* play) {
    auto start = [] {
        auto* current = PlayLayer::get();
        if (!current || Session::get().drivesInput() || !startReplay(current)) return;
        resumeFromPause();
    };
    if (!play || !resultsForLevel(play)) return;
    if (cfg::real("intro-seconds") <= 0.f || cfg::flag("hitborders-no-intro")) {
        start();
        return;
    }
    auto* scene = CCDirector::sharedDirector()->getRunningScene();
    auto* intro = scene ? ReplayIntro::create(start) : nullptr;
    if (!intro) {
        start();
        return;
    }
    scene->addChild(intro, 100000);
}

namespace {

// Asks for a name (saving or renaming a run). The field starts empty with the suggested name greyed out: deleting
// text the field was given can crash the game's text field, and an empty field keeps the suggestion.
class NamePopup : public MenuPopup {
    TextInput* m_input = nullptr;
    std::string m_initial;
    std::function<void(std::string)> m_done;

public:
    static NamePopup* create(std::string const& title, std::string const& initial, std::function<void(std::string)> done,
        int maxChars) {
        auto* popup = new NamePopup();
        if (popup->init(title, initial, std::move(done), maxChars)) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

protected:
    bool init(std::string const& title, std::string const& initial, std::function<void(std::string)> done, int maxChars) {
        if (!this->initWindow(300.f, 140.f)) return false;
        m_done = std::move(done);
        m_initial = initial;
        this->setTitle(title.c_str());
        m_input = TextInput::create(250.f, initial.empty() ? "Type here" : initial, "bigFont.fnt");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setMaxCharCount(maxChars);
        m_input->setPosition({150.f, 74.f});
        m_mainLayer->addChild(m_input);

        auto* menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        auto* ok = CCMenuItemSpriteExtra::create(toneButton("OK", Tone::Green),
            this, menu_selector(NamePopup::onOK));
        ok->setPosition({150.f, 28.f});
        menu->addChild(ok);
        m_mainLayer->addChild(menu);
        return true;
    }

    void onOK(CCObject*) {
        std::string name = m_input ? std::string(m_input->getString()) : std::string{};
        auto const first = name.find_first_not_of(" \t");
        auto const last = name.find_last_not_of(" \t");
        name = first == std::string::npos ? m_initial : name.substr(first, last - first + 1);
        auto done = std::move(m_done);
        this->onClose(nullptr);
        if (done) done(name);
    }
};

} // namespace

// Asks for a name; `done` gets it trimmed (empty when nothing was typed).
void askName(std::string const& title, std::string const& initial, std::function<void(std::string)> done, int maxChars) {
    if (auto* popup = NamePopup::create(title, initial, std::move(done), maxChars)) popup->show();
}

void askNumber(char const* title, double now, std::function<void(double)> done) {
    askName(title, rowNumber(std::round(now * 1000.0) / 1000.0), [done = std::move(done)](std::string typed) {
        std::replace(typed.begin(), typed.end(), ',', '.');
        auto const value = utils::numFromString<double>(typed);
        if (value.isOk() && std::isfinite(value.unwrap())) done(value.unwrap());
        else Notification::create("That is not a number", NotificationIcon::Error)->show();
    });
}

} // namespace tc
