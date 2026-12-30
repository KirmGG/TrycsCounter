// The TC menu: the tabs on the left, what the picked one holds on the right.

#include "App.hpp"
#include "MenuStyle.hpp"
#include <Geode/loader/SettingV3.hpp>
#include <Geode/ui/ColorPickPopup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/utils/file.hpp>

namespace tc {

namespace {

// False when the pause menu is not open.
bool restartFromPause() {
    auto* scene = CCDirector::sharedDirector()->getRunningScene();
    auto* pause = scene ? scene->getChildByType<PauseLayer>(0) : nullptr;
    if (pause) pause->onRestart(nullptr);
    return pause;
}

// Default name of a new saved run.
std::string defaultRunName() {
    return "Run " + saved::formatTime(saved::nowUnix());
}

void askAndSaveRun(std::function<void()> after = {}) {
    askName("Save run", defaultRunName(), [after](std::string name) {
        if (saveCurrentRun(PlayLayer::get(), name) && after) after();
    });
}

enum class Tab { Play, Main, Visual, Counters, Sound, Deep, Advanced };

// The settings a tab lists under its own controls, with the game's setting rows.
std::vector<char const*> settingsOf(Tab tab) {
    switch (tab) {
        case Tab::Main: return {"physics-tps", "move-release-with-press", "check-updates"};
        case Tab::Visual: return {"marker-scale", "ring-contrast", "swift-frames", "three-digits-below", "two-digits-below",
            "one-digit-below", "intro-seconds"};
        case Tab::Counters: return {"counter-contrast"};
        case Tab::Sound: return {"ding-enabled", "ding-volume", "ding-semitones-per-frame", "sound", "sound-hard-below", "sound-hard",
            "sound-hardest-below", "sound-hardest"};
        case Tab::Deep: return {"show-notes", "note-seconds", "deep-samples", "approach-inputs", "island-frames",
            "deep-adapt-depth", "deep-adapt-frames"};
        case Tab::Advanced: return {"window-fps", "lookahead-frames", "count-speed", "free-flight", "free-flight-reaction",
            "adapt-next-clicks", "adapt-depth", "path-tolerance", "layout-mode", "fast-visuals", "fast-search", "checkpoint-interval",
            "exact-checkpoints", "lead-frames", "state-fixes", "force-click-on-steps"};
        default: return {};
    }
}

// A checkbox of the menu. `key` is a bool setting, or "live-mode" (Exact or not).
struct Check {
    char const* label;
    char const* key;
    bool whenBusy = true;   // can be changed while a count or a replay drives the game
};

// The counter as the HUD lays it out, small, in a box the shape of the screen.
CCNode* hudPreview(CounterRows const& rows, CCSize box) {
    auto* root = CCNode::create();
    root->setContentSize(box);
    auto* back = CCLayerColor::create({0, 0, 0, 200}, box.width, box.height);
    root->addChild(back);
    auto const win = CCDirector::sharedDirector()->getWinSize();
    float const k = box.width / win.width;
    float const scale = overlay::kHudScale * k;
    bool const right = cfg::hudRight();
    bool const hardestFirst = cfg::text("counter-order") == "Smallest first";
    bool const lstar = cfg::flag("show-lstar");
    auto const msPlace = overlay::hudPlace("ms-corner", "ms-side", right);
    auto const lstarPlace = overlay::hudPlace("lstar-corner", "lstar-side", right);

    float lines = static_cast<float>(rows.count());
    if (msPlace.top && msPlace.right == right) lines += 2.f;
    if (lstar && lstarPlace.top && lstarPlace.right == right) lines += 2.f;
    float const fit = std::min(1.f, (win.height - 10.f) / std::max(1.f, lines * overlay::kHudLine));
    float const line = overlay::kHudLine * fit * k;
    float next[2][2] = {{5.f * k, box.height - 5.f * k}, {5.f * k, box.height - 5.f * k}};
    auto text = [&](std::string const& value, bool onRight, bool top, float y, ccColor3B color) {
        auto* label = CCLabelBMFont::create(value.c_str(), "bigFont.fnt");
        label->setScale(scale * fit);
        label->setColor(color);
        label->setAnchorPoint({onRight ? 1.f : 0.f, top ? 1.f : 0.f});
        label->setPosition({onRight ? box.width - 6.f * k : 6.f * k, y});
        root->addChild(label);
        return label;
    };
    size_t const count = rows.count();
    for (size_t row = 0; row < count; ++row) {
        size_t const i = hardestFirst ? row : count - 1 - row;
        auto name = rows.label(i);
        if (overlay::isLessEqual(name)) name = "<" + name.substr(2);
        text(name + ": " + std::to_string(count - i), right, true, next[right][1], overlay::bucketColor(i, rows.precise));
        next[right][1] -= line;
    }
    auto block = [&](overlay::HudPlace place, char const* first, char const* second, ccColor3B color) {
        float& y = next[place.right][place.top];
        if (place.top) {
            text(first, place.right, true, y, color);
            text(second, place.right, true, y - line, color);
            y -= 2.f * line;
        } else {
            text(second, place.right, false, y, color);
            text(first, place.right, false, y + line, color);
            y += 2.f * line;
        }
    };
    block(msPlace, "4.17MS", "240HZ", {255, 255, 255});
    if (lstar) block(lstarPlace, "45.20%", "12.34", {255, 255, 255});
    // The notes of Deep Count go to the other top corner.
    text("Note", !right, true, box.height - 5.f * k, {150, 150, 150});
    return root;
}

class TCMenuPopup : public MenuPopup {
    CCNode* m_side = nullptr;
    CCNode* m_page = nullptr;
    ScrollLayer* m_scroll = nullptr;
    float m_keepScroll = 0.f;   // how far the page was scrolled down, kept when the same tab is rebuilt
    CCLabelBMFont* m_status = nullptr;
    std::vector<Check> m_checks;
    std::vector<Ref<SettingNodeV3>> m_nodes;
    bool m_editPrecise = true;   // the counter rows edited: precise or whole frames
    bool m_refreshQueued = false;

    static Tab& lastTab() {
        static Tab tab = Tab::Play;
        return tab;
    }

public:
    static TCMenuPopup* create() {
        auto* popup = new TCMenuPopup();
        if (popup->setup()) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

protected:
    static constexpr float kWidth = 480.f;
    static constexpr float kHeight = 300.f;
    static constexpr float kSideX = 63.f;        // the middle of the tab buttons
    static constexpr float kPageLeft = 132.f;
    static constexpr float kPageRight = kWidth - 14.f;
    static constexpr float kPageTop = kHeight - 40.f;
    static constexpr float kPageBottom = 14.f;
    static constexpr float kPageWidth = kPageRight - kPageLeft;
    static constexpr float kPageX = (kPageLeft + kPageRight) / 2.f;

    bool setup() {
        if (!this->initWindow(kWidth, kHeight)) return false;
        this->setTitle("TrycsCounter", "goldFont.fnt", 0.75f, 20.f);
        this->setID("menu"_spr);
        m_editPrecise = Session::get().hasResults ? Session::get().hudPrecise : cfg::countDecimals() > 0;
        // The line between the tabs and the page.
        auto* line = CCLayerColor::create({255, 255, 255, 60}, 2.f, kPageTop - kPageBottom + 12.f);
        line->setPosition({kPageLeft - 10.f, kPageBottom - 4.f});
        m_mainLayer->addChild(line);
        auto* icons = CCMenu::create();
        icons->setPosition({0.f, 0.f});
        m_mainLayer->addChild(icons);
        this->icon(icons, "GJ_infoIcon_001.png", 22.f, menu_selector(TCMenuPopup::onLegend), {kWidth - 22.f, kHeight - 22.f});
        this->showTab(lastTab());
        return true;
    }

    void onClose(CCObject* sender) override {
        this->commitSettings();
        Popup::onClose(sender);
    }

    // Building blocks

    CCMenuItemSpriteExtra* button(CCMenu* menu, std::string const& text, Tone tone, SEL_MenuHandler selector, CCPoint pos,
        float width, float height = 24.f, bool enabled = true, int tag = 0) {
        if (!enabled) tone = Tone::Plain;
        auto* sprite = ButtonSprite::create(text.c_str(), static_cast<int>(width), true, "goldFont.fnt", "GJ_button_04.png", height, 0.6f);
        tinted(sprite, tone);
        if (!enabled) sprite->setOpacity(120);
        auto* item = CCMenuItemSpriteExtra::create(sprite, this, selector);
        item->setPosition(pos);
        item->setEnabled(enabled);
        item->setTag(tag);
        menu->addChild(item);
        return item;
    }

    // The game's own round icon buttons.
    void icon(CCMenu* menu, char const* frame, float height, SEL_MenuHandler selector, CCPoint pos, int tag = 0) {
        CCSprite* sprite = CCSprite::createWithSpriteFrameName(frame);
        if (!sprite) sprite = ButtonSprite::create("?", "goldFont.fnt", "GJ_button_04.png", 0.6f);
        sprite->setScale(height / std::max(1.f, sprite->getContentSize().height));
        auto* item = CCMenuItemSpriteExtra::create(sprite, this, selector);
        item->setPosition(pos);
        item->setTag(tag);
        menu->addChild(item);
    }

    // A small arrow button.
    void arrow(CCMenu* menu, bool next, SEL_MenuHandler selector, CCPoint pos, int tag, float scale = 0.45f) {
        auto* sprite = CCSprite::createWithSpriteFrameName("navArrowBtn_001.png");
        sprite->setScale(scale);
        if (!next) sprite->setFlipX(true);
        auto* item = CCMenuItemSpriteExtra::create(sprite, this, selector);
        item->setPosition(pos);
        item->setTag(tag);
        menu->addChild(item);
    }

    static CCLabelBMFont* text(CCNode* parent, std::string const& value, char const* font, float scale, CCPoint pos,
        CCPoint anchor = {0.5f, 0.5f}, ccColor3B color = {255, 255, 255}) {
        auto* label = CCLabelBMFont::create(value.c_str(), font);
        label->setScale(scale);
        label->setAnchorPoint(anchor);
        label->setPosition(pos);
        label->setColor(color);
        parent->addChild(label);
        return label;
    }

    // Dark rounded card.
    CCNode* card(CCNode* parent, CCPoint center, CCSize size) {
        auto* back = darkCard(size);
        back->setAnchorPoint({0.5f, 0.5f});
        back->setPosition(center);
        parent->addChild(back);
        return back;
    }

    // A block of a scrolled page: `height` points tall, the page wide.
    static CCNode* block(float height) {
        auto* node = CCNode::create();
        node->setContentSize({kPageWidth - 8.f, height});
        return node;
    }

    CCMenu* menuIn(CCNode* parent) {
        auto* menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.f, 0.f});
        menu->setContentSize(parent->getContentSize());
        parent->addChild(menu);
        return menu;
    }

    // A title over a group, with its (i) when it has one.
    CCNode* header(char const* title, SEL_MenuHandler info = nullptr) {
        auto* node = block(22.f);
        auto* label = text(node, title, "goldFont.fnt", 0.55f, {4.f, 10.f}, {0.f, 0.5f});
        if (info) {
            auto* menu = menuIn(node);
            this->icon(menu, "GJ_infoIcon_001.png", 14.f, info, {label->getScaledContentSize().width + 16.f, 11.f});
        }
        return node;
    }

    // Checkboxes in two columns.
    CCNode* checks(std::vector<Check> const& items) {
        bool const busy = Session::get().drivesInput();
        float const rowHeight = 28.f;
        size_t const rows = (items.size() + 1) / 2;
        auto* node = block(rowHeight * static_cast<float>(rows));
        auto* menu = menuIn(node);
        for (size_t i = 0; i < items.size(); ++i) {
            auto const& check = items[i];
            float const x = i % 2 == 0 ? 18.f : 18.f + (kPageWidth - 8.f) / 2.f;
            float const y = node->getContentSize().height - rowHeight * (static_cast<float>(i / 2) + 0.5f);
            bool const on = std::string_view(check.key) == "live-mode" ? cfg::text("live-mode") == "Exact" : cfg::flag(check.key);
            bool const enabled = check.whenBusy || !busy;
            auto* toggler = CCMenuItemToggler::createWithStandardSprites(this, menu_selector(TCMenuPopup::onCheck), 0.7f);
            toggler->toggle(on);
            toggler->setPosition({x, y});
            toggler->setEnabled(enabled);
            toggler->setTag(static_cast<int>(m_checks.size()));
            m_checks.push_back(check);
            menu->addChild(toggler);
            auto* label = text(node, check.label, "bigFont.fnt", 0.45f, {x + 18.f, y + 1.f}, {0.f, 0.5f});
            label->limitLabelWidth((kPageWidth - 8.f) / 2.f - 42.f, 0.45f, 0.2f);
            if (!enabled) {
                label->setOpacity(120);
                for (auto* half : {toggler->m_onButton, toggler->m_offButton}) {
                    if (auto* sprite = typeinfo_cast<CCRGBAProtocol*>(half->getNormalImage())) sprite->setOpacity(110);
                }
            }
        }
        return node;
    }

    // The game's row for a setting; changes are kept when the tab or the menu closes.
    CCNode* setting(char const* key) {
        auto setting = Mod::get()->getSetting(key);
        if (!setting) return nullptr;
        auto* node = setting->createNode(kPageWidth - 8.f);
        if (!node) return nullptr;
        node->setDefaultBGColor({0, 0, 0, static_cast<GLubyte>(m_nodes.size() % 2 == 0 ? 60 : 30)});
        node->setAnchorPoint({0.f, 0.f});
        m_nodes.push_back(node);
        return node;
    }

    void commitSettings() {
        bool changed = false;
        for (auto& node : m_nodes) {
            if (node->hasUncommittedChanges()) {
                node->commit();
                changed = true;
            }
        }
        m_nodes.clear();
        if (changed) refreshDisplay(PlayLayer::get());
    }

    // The blocks of a page one under the other, scrolled when they do not fit.
    void column(std::vector<CCNode*> const& blocks) {
        float const gap = 6.f;
        float const viewHeight = kPageTop - kPageBottom;
        float total = 0.f;
        for (auto* b : blocks) {
            if (b) total += b->getContentSize().height + gap;
        }
        float const height = std::max(viewHeight, total);
        auto* scroll = ScrollLayer::create(CCSize{kPageWidth - 4.f, viewHeight});
        // Placed by its bottom left corner (Geode 6 anchors it at its centre).
        scroll->ignoreAnchorPointForPosition(false);
        scroll->setAnchorPoint({0.f, 0.f});
        scroll->setPosition({kPageLeft - 2.f, kPageBottom});
        scroll->m_contentLayer->setContentSize({kPageWidth - 4.f, height});
        float y = height;
        for (auto* b : blocks) {
            if (!b) continue;
            y -= b->getContentSize().height;
            b->setPosition({0.f, y});
            scroll->m_contentLayer->addChild(b);
            y -= gap;
        }
        m_page->addChild(scroll);
        float const top = viewHeight - height;
        scroll->m_contentLayer->setPositionY(std::min(0.f, top + m_keepScroll));
        m_scroll = scroll;
        if (total > viewHeight) {
            auto* bar = Scrollbar::create(scroll);
            bar->setPosition({kPageRight + 4.f, (kPageTop + kPageBottom) / 2.f});
            m_page->addChild(bar);
        }
    }

    // Tabs

    void sideButton(CCMenu* menu, char const* name, Tone tone, SEL_MenuHandler selector, float y, int tag = 0) {
        this->button(menu, name, tone, selector, {kSideX, y}, 92.f, 22.f, true, tag);
    }

    void buildSide() {
        if (m_side) m_side->removeFromParentAndCleanup(true);
        m_side = CCNode::create();
        m_mainLayer->addChild(m_side);
        auto* menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_side->addChild(menu);
        auto tab = [&](Tab which, char const* name, float y) {
            this->sideButton(menu, name, which == lastTab() ? Tone::Green : Tone::Plain,
                menu_selector(TCMenuPopup::onTab), y, static_cast<int>(which));
        };
        float y = kHeight - 52.f;
        tab(Tab::Play, "Record/Play", y);
        this->sideButton(menu, fmt::format("Saved Runs ({})", savedRunCount(Session::get().levelKey)).c_str(), Tone::Plain,
            menu_selector(TCMenuPopup::onSavedRuns), y -= 27.f);
        y -= 6.f;
        tab(Tab::Main, "Main Settings", y -= 27.f);
        tab(Tab::Visual, "Visual", y -= 27.f);
        tab(Tab::Counters, "Counters", y -= 27.f);
        tab(Tab::Sound, "Sound", y -= 27.f);
        tab(Tab::Deep, "Deep Count", y -= 27.f);
        tab(Tab::Advanced, "Advanced", y -= 27.f);
        this->sideButton(menu, "Folder", Tone::Plain, menu_selector(TCMenuPopup::onFolder), 26.f);
    }

    void showTab(Tab tab) {
        this->commitSettings();
        m_keepScroll = 0.f;
        if (m_scroll && m_page && tab == lastTab()) {
            float const top = m_scroll->getContentSize().height - m_scroll->m_contentLayer->getContentSize().height;
            m_keepScroll = std::max(0.f, m_scroll->m_contentLayer->getPositionY() - top);
        }
        m_scroll = nullptr;
        lastTab() = tab;
        this->buildSide();
        if (m_page) m_page->removeFromParentAndCleanup(true);
        m_page = CCNode::create();
        m_mainLayer->addChild(m_page);
        m_status = nullptr;
        m_checks.clear();
        switch (tab) {
            case Tab::Play: this->buildPlay(); break;
            case Tab::Main: this->buildMain(); break;
            case Tab::Visual: this->buildVisual(); break;
            case Tab::Counters: this->buildCounters(); break;
            default: this->buildSettings(tab); break;
        }
    }

    // Rebuilt after the next frame: a button must not be removed while it is still handling its own click.
    void refreshLater() {
        if (m_refreshQueued) return;
        m_refreshQueued = true;
        Ref<TCMenuPopup> self = this;
        Loader::get()->queueInMainThread([self] {
            self->m_refreshQueued = false;
            if (self->getParent()) self->showTab(lastTab());
        });
    }

    void onTab(CCObject* sender) {
        auto const tab = static_cast<Tab>(sender->getTag());
        Ref<TCMenuPopup> self = this;
        Loader::get()->queueInMainThread([self, tab] {
            if (self->getParent()) self->showTab(tab);
        });
    }

    // Record/Play

    // The last count of this level stopped, and nothing was started since.
    static Session::CountFailure const* failure() {
        auto const& s = Session::get();
        bool const shown = !s.lastFailure.where.empty() && s.lastFailure.levelKey == s.levelKey && !s.drivesInput() &&
            !s.recordingEnabled && !s.training.active;
        return shown ? &s.lastFailure : nullptr;
    }

    void onFailureInfo(CCObject*) {
        auto const& f = Session::get().lastFailure;
        showError(f.reason, f.details);
    }

    enum class Next { None, Record, Count, Replay };

    static bool hasAttempt() {
        auto const& s = Session::get();
        return !s.recording.empty() || !s.previousCompletion.empty() || !s.previousRun.empty();
    }

    // The button most people press now.
    static Next nextStep(bool results) {
        auto const& s = Session::get();
        if (s.drivesInput() || s.training.active || overlay::liveCounterOn()) return Next::None;
        if (s.recordingEnabled) return s.recording.empty() ? Next::None : Next::Count;
        if (failure()) return Next::Record;
        if (results) return Next::Replay;
        return hasAttempt() ? Next::Count : Next::Record;
    }

    // Slowly brighter and back.
    static void highlight(CCMenuItemSpriteExtra* item) {
        auto* sprite = typeinfo_cast<ButtonSprite*>(item->getNormalImage());
        if (!sprite || !sprite->m_BGSprite) return;
        auto const c = sprite->m_BGSprite->getColor();
        auto lighter = [](GLubyte v) { return static_cast<GLubyte>(v + (255 - v) * 0.55f); };
        sprite->m_BGSprite->runAction(CCRepeatForever::create(CCSequence::create(
            CCEaseSineInOut::create(CCTintTo::create(0.9f, lighter(c.r), lighter(c.g), lighter(c.b))),
            CCEaseSineInOut::create(CCTintTo::create(0.9f, c.r, c.g, c.b)), nullptr)));
    }

    std::string statusText() const {
        auto const& s = Session::get();
        auto* play = PlayLayer::get();
        if (auto const* failure = this->failure()) return failure->where + "\n" + failure->tip;
        std::string first;
        if (s.isAnalyzing()) first = findingWindow() ? "Finding the window of a click"
            : s.borderMode ? "Making hitborders" : s.deepMode ? "Deep Count running" : "Counting frame windows";
        else if (s.stage == Stage::Replay) first = "Replay running";
        else if (s.stage == Stage::Recording) first = overlay::liveCounterOn() ? std::string("Live Counter measuring") :
            fmt::format("Recording ({} inputs)", s.recording.size());
        else first = "Not recording";

        std::string second = "No counted run for this level yet";
        if (resultsForLevel(play)) {
            int shown = 0;
            double hardest = 0.0;
            int dependent = 0;
            for (size_t i = 0; i < s.windows.size() && i < s.source.events.size(); ++i) {
                if (!overlay::isShown(s.source.events[i], s.windows[i])) continue;
                ++shown;
                double const f = shownWindow(s, i);
                hardest = hardest <= 0.0 ? f : std::min(hardest, f);
                if (i < s.dependent.size() && s.dependent[i]) ++dependent;
            }
            second = fmt::format("{}: {} clicks   hardest {}   ~ {}{}",
                s.resultsName.empty() ? (s.resultsSaved ? "Saved run" : "Unsaved run") : s.resultsName, shown,
                shown ? cfg::windowLabel(hardest, cfg::digits(s.stepTicks, s.units), false) : "-", dependent,
                s.lstarReady && s.lstarTotal > 0.0 ? fmt::format("   L* {:.2f} ({:.2f} w/ Nerves)", s.lstarTotal, s.nervesTotal) : "");
        }
        return first + "\n" + second;
    }

    void updateStatus() {
        if (!m_status) return;
        m_status->setString(this->statusText().c_str());
        m_status->limitLabelWidth(kPageWidth - (failure() ? 56.f : 20.f), 0.62f, 0.3f);
    }

    void buildPlay() {
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        bool const busy = s.drivesInput();
        bool const results = resultsForLevel(play);
        auto* menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_page->addChild(menu, 1);

        // Status.
        float const statusY = kPageTop - 22.f;
        this->card(m_page, {kPageX, statusY}, {kPageWidth, 44.f});
        m_status = CCLabelBMFont::create("", "chatFont.fnt");
        m_status->setAlignment(kCCTextAlignmentCenter);
        m_status->setPosition({kPageX, statusY});
        m_page->addChild(m_status);
        this->updateStatus();
        if (failure()) {
            m_status->setColor({255, 185, 175});
            this->icon(menu, "GJ_infoIcon_001.png", 16.f, menu_selector(TCMenuPopup::onFailureInfo), {kPageRight - 14.f, statusY});
        }
        auto const next = nextStep(results);

        // Two cards: counting a run, and what can be done with the counted one.
        float const cardWidth = (kPageWidth - 8.f) / 2.f;
        float const cardHeight = 150.f;
        float const cardY = statusY - 22.f - 8.f - cardHeight / 2.f;
        float const leftX = kPageLeft + cardWidth / 2.f;
        float const rightX = kPageRight - cardWidth / 2.f;
        this->card(m_page, {leftX, cardY}, {cardWidth, cardHeight});
        this->card(m_page, {rightX, cardY}, {cardWidth, cardHeight});
        float const titleY = cardY + cardHeight / 2.f - 13.f;
        text(m_page, "Count", "goldFont.fnt", 0.55f, {leftX, titleY});
        text(m_page, "Counted run", "goldFont.fnt", 0.55f, {rightX, titleY});
        this->icon(menu, "GJ_infoIcon_001.png", 14.f, menu_selector(TCMenuPopup::onActionsInfo),
            {rightX + cardWidth / 2.f - 12.f, titleY});
        // The run editor, also for an attempt that was not counted.
        if (!busy && !s.training.active && (results || hasAttempt()))
            this->icon(menu, "GJ_editBtn_001.png", 22.f, menu_selector(TCMenuPopup::onEdit), {rightX - cardWidth / 2.f + 15.f, titleY});

        float const width = cardWidth - 18.f;
        auto slot = [&](int i) { return titleY - 27.f - 29.f * static_cast<float>(i); };
        if (s.training.active) {
            this->button(menu, "Stop Training", Tone::Red, menu_selector(TCMenuPopup::onStopTraining), {leftX, slot(0)}, width);
        } else if (s.isAnalyzing()) {
            this->button(menu, findingWindow() ? "Stop Find" : s.borderMode ? "Stop Hitborders" : s.deepMode ? "Stop Deep Count" : "Stop Counting", Tone::Red,
                menu_selector(TCMenuPopup::onStop), {leftX, slot(0)}, width);
        } else if (s.stage == Stage::Replay) {
            this->button(menu, "Stop Replay", Tone::Red, menu_selector(TCMenuPopup::onStop), {leftX, slot(0)}, width);
        } else {
            bool const recording = s.recordingEnabled;
            bool const live = overlay::liveCounterOn();
            auto* record = this->button(menu, recording && !live ? "Stop Recording" : "Record", recording && !live ? Tone::Red : Tone::Blue,
                menu_selector(TCMenuPopup::onRecord), {leftX, slot(0)}, width, 24.f, !live);
            if (next == Next::Record) highlight(record);
        }
        auto* count = this->button(menu, "Count Windows", Tone::Green, menu_selector(TCMenuPopup::onCount), {leftX, slot(1)}, width, 24.f, !busy);
        if (next == Next::Count) highlight(count);
        this->button(menu, "Deep Count", Tone::Violet, menu_selector(TCMenuPopup::onDeep), {leftX, slot(2)}, width, 24.f, !busy);
        this->button(menu, "Count Macro", Tone::Green, menu_selector(TCMenuPopup::onMacro), {leftX, slot(3)}, width, 24.f, !busy);

        auto* replay = this->button(menu, "Replay", Tone::Blue, menu_selector(TCMenuPopup::onReplay), {rightX, slot(0)}, width, 24.f,
            results && !busy);
        if (next == Next::Replay) highlight(replay);
        this->button(menu, "Hitborders", Tone::Violet, menu_selector(TCMenuPopup::onHitborders), {rightX, slot(1)}, width, 24.f,
            results && !busy);
        this->button(menu, "Graph", Tone::Plain, menu_selector(TCMenuPopup::onGraph), {rightX, slot(2)}, width, 24.f, results);
        this->button(menu, s.resultsSaved && results ? "Saved" : "Save Run", Tone::Plain, menu_selector(TCMenuPopup::onSave),
            {rightX, slot(3)}, width, 24.f, results && !busy && !s.resultsSaved);

        // Digits after the point the next count measures.
        float const bottomY = kPageBottom + 14.f;
        text(m_page, "Decimals", "bigFont.fnt", 0.42f, {kPageLeft + 6.f, bottomY}, {0.f, 0.5f});
        static constexpr char const* kDigits[] = {"0", ".x", ".xx", ".xxx"};
        float const digitsX = kPageLeft + cardWidth - 48.f;
        this->arrow(menu, false, menu_selector(TCMenuPopup::onDecimals), {digitsX - 34.f, bottomY}, -1);
        text(m_page, kDigits[cfg::countDecimals()], "bigFont.fnt", 0.5f, {digitsX, bottomY});
        this->arrow(menu, true, menu_selector(TCMenuPopup::onDecimals), {digitsX + 34.f, bottomY}, 1);

        // Removing the counted run, asked again first.
        auto* clear = this->button(menu, "Clear Results", Tone::Plain, menu_selector(TCMenuPopup::onClear),
            {rightX, bottomY}, width, 26.f, results && !busy);
        if (auto* sprite = typeinfo_cast<ButtonSprite*>(clear->getNormalImage()); sprite && sprite->m_label) {
            sprite->m_label->setColor({255, 140, 130});
        }
    }

    void onDecimals(CCObject* sender) {
        int const next = std::clamp(cfg::countDecimals() + sender->getTag(), 0, 3);
        if (next == cfg::countDecimals()) return;
        Mod::get()->setSettingValue<int64_t>("count-decimals", next);
        // Live Counter measures with them too: the rows of its counter change.
        refreshDisplay(PlayLayer::get());
        this->refreshLater();
    }

    void onStop(CCObject*) {
        auto& s = Session::get();
        s.macroQueue.clear();
        s.queuedMacro.clear();
        s.deepAfterCount = false;
        s.recountPath.reset();
        if (findingWindow()) {
            this->onClose(nullptr);
            leaveFind(PlayLayer::get(), {});
            return;
        }
        if (s.isAnalyzing()) {
            keepCountProgress(PlayLayer::get());
            s.stage = Stage::Idle;
            endAnalysisEnvironment(PlayLayer::get());
        } else {
            s.stage = Stage::Idle;
        }
        this->onClose(nullptr);
        resumeFromPause();
    }

    void onRecord(CCObject*) {
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        if (!play) return;
        if (s.recordingEnabled) {
            // Keeps what was recorded: it can still be counted.
            s.recordingEnabled = false;
            s.stage = idleStage(play);
            Notification::create("Recording stopped", NotificationIcon::Info)->show();
            this->refreshLater();
            return;
        }
        this->onClose(nullptr);
        afterEndScreen(startRecording);
    }

    // Recording runs in practice mode, restarted at the start of the level.
    static void startRecording() {
        auto* play = PlayLayer::get();
        if (!play) return;
        Session::get().recordingEnabled = true;
        Session::get().lastFailure = {};
        forgetRecordedRun(Session::get().levelKey);
        if (!play->m_isPracticeMode) play->togglePracticeMode(true);
        play->removeAllCheckpoints();
        auto* note = Notification::create(
            "Recording in practice: place checkpoints and respawn as you like, then TC > Count Windows.",
            NotificationIcon::Success);
        note->setScale(0.45f);
        note->show();
        if (!restartFromPause()) play->resetLevelFromStart();
    }

    // "0% to 56%, 40 clicks"
    static std::string runSummary(PlayLayer* play, RunRecord const& run) {
        float const length = std::max(1.f, play->m_levelLength);
        auto percent = [&](float x) { return std::clamp(static_cast<int>(x / length * 100.f), 0, 100); };
        int const from = run.startX < 0.f ? 0 : percent(run.startX);
        int const to = run.endKind == RunEnd::Completed ? 100 : percent(runEndX(run));
        auto const clicks = std::count_if(run.events.begin(), run.events.end(), [](InputEvent const& e) { return e.down; });
        return fmt::format("{}% to {}%, {} click{}", from, to, clicks, clicks == 1 ? "" : "s");
    }

    void onCount(CCObject*) {
        auto* play = PlayLayer::get();
        if (!play) return;
        // A count of this level stopped before its end: go on with it or count again.
        if (auto stopped = stoppedCount(Session::get().levelKey)) {
            size_t const total = stopped->run.events.size();
            size_t const done = total - 1 - static_cast<size_t>(stopped->progress.index);
            Ref<TCMenuPopup> self = this;
            createQuickPopup("Count Windows", fmt::format("A count of this level stopped with <cy>{} of {}</c> inputs counted "
                "({}).\nGo on with it, or count again?", done, total, runSummary(play, stopped->run)), "Count again", "Go on", 360.f,
                [self, stopped = std::move(*stopped)](FLAlertLayer*, bool goOn) mutable {
                    if (!goOn) {
                        forgetStoppedCount(Session::get().levelKey);
                        self->chooseAttempt("count", [self](RunRecord run) { self->count(std::move(run)); });
                        return;
                    }
                    Session::get().resume = std::move(stopped.progress);
                    self->count(std::move(stopped.run));
                });
            return;
        }
        this->chooseAttempt("count", [self = Ref(this)](RunRecord run) { self->count(std::move(run)); });
    }

    void chooseAttempt(char const* what, std::function<void(RunRecord)> then) {
        auto* play = PlayLayer::get();
        if (!play) return;
        auto last = selectRun(play);
        auto const& best = Session::get().bestRun;
        // Always record kept an attempt that got further than the last one: which one is up to the player.
        if (!best.empty() && !last.empty() && (runEndX(best) > runEndX(last) + 1.f ||
            (best.endKind == RunEnd::Completed && last.endKind != RunEnd::Completed))) {
            createQuickPopup("Attempt", fmt::format("Which attempt do you want to {}?\n<cg>Best</c>: {}\n<cy>Last</c>: {}", what,
                runSummary(play, best), runSummary(play, last)), "Last", "Best", 360.f,
                [then = std::move(then), last, best](FLAlertLayer*, bool second) { then(second ? best : last); }, true, true);
            return;
        }
        then(std::move(last));
    }

    void onEdit(CCObject*) {
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        if (!play || s.drivesInput()) return;
        auto editRecorded = [this] {
            this->chooseAttempt("edit", [](RunRecord run) {
                if (auto* play = PlayLayer::get(); play && !run.empty()) editAttempt(play, std::move(run));
            });
        };
        if (!resultsForLevel(play)) return editRecorded();
        // Recorded after the count: another run than the counted one.
        auto const attempt = selectRun(play);
        bool const same = std::equal(attempt.events.begin(), attempt.events.end(), s.source.events.begin(), s.source.events.end(),
            [](InputEvent const& a, InputEvent const& b) { return a.tick == b.tick && a.down == b.down && a.button == b.button; });
        if (attempt.empty() || same) return editResults(play);
        createQuickPopup("Run editor", fmt::format("Which run do you want to edit?\n<cg>Counted</c>: {}\n<cy>Attempt</c>, not counted: {}",
            runSummary(play, s.source), runSummary(play, attempt)), "Attempt", "Counted", 360.f,
            [self = Ref(this), editRecorded](FLAlertLayer*, bool counted) {
                if (!counted) return editRecorded();
                if (auto* play = PlayLayer::get()) editResults(play);
            }, true, true);
    }

    void count(RunRecord run) {
        auto* play = PlayLayer::get();
        if (!play) return;
        auto const error = beginCount(play, std::move(run));
        if (!error.empty()) {
            Session::get().resume.reset();
            showError(error);
            return;
        }
        this->onClose(nullptr);
        resumeFromPause();
    }

    void onStopTraining(CCObject*) {
        stopTraining();
        this->refreshLater();
    }

    void onGraph(CCObject*) {
        if (resultsForLevel(PlayLayer::get())) openGraph();
    }

    // Counts a bot macro (GDR) instead of a recorded attempt.
    void onMacro(CCObject*) {
        this->onClose(nullptr);
        pickMacro();
    }

    void onDeep(CCObject*) {
        auto* play = PlayLayer::get();
        if (!play) return;
        bool const results = resultsForLevel(play);
        std::string text = results ? "" : "There is no count yet: the frame windows are <cg>counted first</c>.\n\n";
        text += "Checks the <cy>edges</c> of every window again (unsure ones get <cy>?</c>), then measures every click "
            "with <cy>the previous click at other timings</c>, <cy>held longer or shorter</c>, <cy>past its edges</c>, "
            "<cy>left out</c> (a click the run does not need is not counted) and with <cy>an easier approach</c>.\n"
            "<cy>~</c> the window changes, <cg>-</c> works again beyond a gap, <cl>^</c> easier approach (explained at the "
            "top right).\nTakes several times as long as a normal count.";
        Ref<TCMenuPopup> self = this;
        createQuickPopup("Deep Count", text, results ? "Cancel" : "Back", results ? "Start" : "OK", 420.f,
            [self, results](FLAlertLayer*, bool start) {
                if (!start) return;
                auto& s = Session::get();
                auto* play = PlayLayer::get();
                if (!play || s.drivesInput()) return;
                std::string error;
                if (results) {
                    error = beginCount(play, RunRecord(s.source), true);
                } else {
                    s.deepAfterCount = true;
                    error = beginCount(play, selectRun(play));
                    if (!error.empty()) s.deepAfterCount = false;
                }
                if (!error.empty()) {
                    showError(error);
                    return;
                }
                self->onClose(nullptr);
                resumeFromPause();
            });
    }

    void onReplay(CCObject*) {
        if (!resultsForLevel(PlayLayer::get())) return;
        this->onClose(nullptr);
        afterEndScreen([] { beginReplay(PlayLayer::get()); });
    }

    void onSave(CCObject*) {
        Ref<TCMenuPopup> self = this;
        askAndSaveRun([self] { self->refreshLater(); });
    }

    void onSavedRuns(CCObject*) {
        openSavedRuns(Session::get().levelKey, saved::levelNameOf(PlayLayer::get()));
    }

    void onHitborders(CCObject*) {
        auto& s = Session::get();
        if (!resultsForLevel(PlayLayer::get())) return;
        Ref<TCMenuPopup> self = this;
        auto make = [self] {
            auto& s = Session::get();
            auto* play = PlayLayer::get();
            if (!play || !resultsForLevel(play)) return;
            s.borderMode = true;
            auto const error = beginCount(play, RunRecord(s.source), true);
            if (!error.empty()) {
                s.borderMode = false;
                showError(error);
                return;
            }
            self->onClose(nullptr);
            resumeFromPause();
        };
        if (s.borders.empty()) {
            createQuickPopup("Hitborders",
                "Plays the run once while copies of the player try <cy>every way to press</c> at every step, then "
                "plays it in layout mode and shows where you could have been and still lived through the run. "
                "The look is picked in <cy>Visual</c>. Takes a while.",
                "Cancel", "Make", [make](FLAlertLayer*, bool start) {
                    if (start) make();
                });
            return;
        }
        createQuickPopup("Hitborders", "Play the replay of the hitborders, or make them again?", "Make again", "Play",
            [self, make](FLAlertLayer*, bool play) {
                if (!play) {
                    make();
                    return;
                }
                self->onClose(nullptr);
                playHitborders(PlayLayer::get());
            }, true, true);
    }

    void onClear(CCObject*) {
        Ref<TCMenuPopup> self = this;
        createQuickPopup("Clear Results", "Remove the counted run from this level? Saved runs stay on disk.", "Cancel",
            "Clear", [self](FLAlertLayer*, bool clear) {
                if (!clear) return;
                clearResults(PlayLayer::get());
                self->refreshLater();
            });
    }

    void onFolder(CCObject*) {
        auto const dir = saved::runsDir(Session::get().levelKey);
        (void)utils::file::createDirectoryAll(geodePath(dir));
        utils::file::openFolder(geodePath(dir));
    }

    // Main Settings

    void buildMain() {
        std::vector<CCNode*> blocks = {this->header("Options", menu_selector(TCMenuPopup::onOptionsInfo)),
            this->checks({{"Live Counter", "live-counter", false}, {"Exact live", "live-mode", false},
                {"In attempts", "show-in-attempts"}, {"Releases", "show-releases", false}, {"Symbols", "show-symbols"},
                {"Ding", "ding-enabled"}, {"Always record", "always-record", false}, {"Auto-save runs", "auto-save"},
                {"Mute while counting", "mute-during-count"}, {"Notes", "show-notes"}}),
            this->header("Counting")};
        for (auto const* key : settingsOf(Tab::Main)) blocks.push_back(this->setting(key));
        this->column(blocks);
    }

    void onCheck(CCObject* sender) {
        auto const index = static_cast<size_t>(sender->getTag());
        if (index >= m_checks.size()) return;
        std::string const key = m_checks[index].key;
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        if (key == "live-mode") {
            bool const exact = cfg::text("live-mode") == "Exact";
            Mod::get()->setSettingValue<std::string>("live-mode", exact ? "Trajectory" : "Exact");
            if (!exact && play && !play->m_isPracticeMode)
                Notification::create("Exact Live Counter measures in practice mode", NotificationIcon::Info)->show();
            return;
        }
        Mod::get()->setSettingValue<bool>(key, !cfg::flag(key.c_str()));
        refreshDisplay(play);
        if (key == "live-counter") {
            if (play && !s.drivesInput()) s.stage = idleStage(play);
        } else if (key == "show-releases") {
            computeLStar();
        } else if (key == "always-record") {
            // Off: back to idle unless Record or Live Counter records. On: from the next attempt.
            if (play && s.stage == Stage::Recording && !recordingWanted()) s.stage = Stage::Idle;
        }
        // The counter preview shows these.
        if (key == "show-lstar") this->refreshLater();
    }

    // Visual

    CCNode* styleBlock() {
        auto const style = hitborderStyle();
        auto const legend = hitborderLegend();
        float const pictureHeight = 112.f;
        float const width = kPageWidth - 8.f;
        auto* node = block(26.f + pictureHeight + 6.f + 13.f * static_cast<float>(legend.size()));
        float y = node->getContentSize().height;
        auto* menu = menuIn(node);
        std::string const title = std::string(kHitborderStyles[static_cast<size_t>(style)]) + (hitborderLookEdited() ? " (edited)" : "");
        auto* name = text(node, title, "bigFont.fnt", 0.5f, {width / 2.f, y - 11.f});
        name->limitLabelWidth(width - 90.f, 0.5f, 0.2f);
        this->arrow(menu, false, menu_selector(TCMenuPopup::onStyle), {30.f, y - 11.f}, -1);
        this->arrow(menu, true, menu_selector(TCMenuPopup::onStyle), {width - 30.f, y - 11.f}, 1);
        y -= 26.f;
        auto* picture = hitbordersPreview({width - 20.f, pictureHeight});
        picture->setAnchorPoint({0.5f, 1.f});
        picture->setPosition({width / 2.f, y});
        node->addChild(picture);
        y -= pictureHeight + 6.f;
        for (auto const& line : legend) {
            auto* label = text(node, line.text, "chatFont.fnt", 0.75f, {width / 2.f, y - 6.f}, {0.5f, 0.5f}, line.color);
            label->limitLabelWidth(width - 20.f, 0.75f, 0.3f);
            y -= 13.f;
        }
        return node;
    }

    // Every colour and size of the picked kind of hitborders, starting from the preset.
    CCNode* lookBlock() {
        auto const& look = hitborderLook();
        auto const& params = hitborderParams();
        std::vector<size_t> shown;
        for (size_t i = 0; i < params.size(); ++i) {
            if (params[i].kind == look.kind) shown.push_back(i);
        }
        float const width = kPageWidth - 8.f;
        float const rowHeight = 22.f;
        bool const edited = hitborderLookEdited();
        auto* node = block(rowHeight * static_cast<float>(shown.size()) + (edited ? 30.f : 4.f));
        auto* menu = menuIn(node);
        float y = node->getContentSize().height;
        for (size_t row = 0; row < shown.size(); ++row) {
            auto const& param = params[shown[row]];
            int const index = static_cast<int>(shown[row]);
            float const mid = y - rowHeight / 2.f;
            if (row % 2 == 0) {
                auto* stripe = CCLayerColor::create({0, 0, 0, 40}, width, rowHeight);
                stripe->setPosition({0.f, y - rowHeight});
                node->addChild(stripe);
            }
            auto* label = text(node, param.label, "bigFont.fnt", 0.36f, {12.f, mid}, {0.f, 0.5f});
            label->limitLabelWidth(width - 120.f, 0.36f, 0.2f);
            if (param.number) {
                float const value = look.*param.number;
                text(node, rowNumber(value), "bigFont.fnt", 0.4f, {width - 48.f, mid});
                this->arrow(menu, false, menu_selector(TCMenuPopup::onLookStep), {width - 78.f, mid}, index * 2, 0.3f);
                this->arrow(menu, true, menu_selector(TCMenuPopup::onLookStep), {width - 18.f, mid}, index * 2 + 1, 0.3f);
            } else {
                auto const& c = look.*param.colour;
                auto* swatch = CCSprite::createWithSpriteFrameName("GJ_colorBtn_001.png");
                if (!swatch) swatch = CCSprite::createWithSpriteFrameName("GJ_button_04.png");
                swatch->setScale(16.f / std::max(1.f, swatch->getContentSize().height));
                swatch->setColor({static_cast<GLubyte>(c.r * 255.f), static_cast<GLubyte>(c.g * 255.f), static_cast<GLubyte>(c.b * 255.f)});
                auto* item = CCMenuItemSpriteExtra::create(swatch, this, menu_selector(TCMenuPopup::onLookColour));
                item->setPosition({width - 18.f, mid});
                item->setTag(index);
                menu->addChild(item);
                text(node, c.a <= 0.f ? "off" : fmt::format("{}%", static_cast<int>(std::lround(c.a * 100.f))), "chatFont.fnt", 0.6f,
                    {width - 34.f, mid}, {1.f, 0.5f}, {200, 200, 200});
            }
            y -= rowHeight;
        }
        if (edited) {
            this->button(menu, "Reset to preset", Tone::Plain, menu_selector(TCMenuPopup::onLookReset), {width / 2.f, 14.f}, 140.f, 22.f);
        }
        return node;
    }

    void onLookColour(CCObject* sender) {
        auto const& params = hitborderParams();
        auto const index = static_cast<size_t>(sender->getTag());
        if (index >= params.size() || !params[index].colour) return;
        auto const c = hitborderLook().*params[index].colour;
        auto* popup = ColorPickPopup::create(ccColor4B{static_cast<GLubyte>(c.r * 255.f), static_cast<GLubyte>(c.g * 255.f),
            static_cast<GLubyte>(c.b * 255.f), static_cast<GLubyte>(c.a * 255.f)});
        if (!popup) return;
        Ref<TCMenuPopup> self = this;
        popup->setCallback([self, index](ccColor4B const& color) {
            setHitborderValue(hitborderParams()[index], {color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f}, 0.f);
            self->refreshLater();
        });
        popup->show();
    }

    void onLookStep(CCObject* sender) {
        auto const& params = hitborderParams();
        auto const index = static_cast<size_t>(sender->getTag() / 2);
        if (index >= params.size() || !params[index].number) return;
        auto const& param = params[index];
        float const direction = sender->getTag() % 2 ? 1.f : -1.f;
        float const value = std::round((hitborderLook().*param.number + param.step * direction) / param.step) * param.step;
        setHitborderValue(param, {}, value);
        this->refreshLater();
    }

    void onLookReset(CCObject*) {
        resetHitborderLook();
        this->refreshLater();
    }

    void buildVisual() {
        std::vector<CCNode*> blocks = {this->header("Hitborders"), this->styleBlock(),
            this->checks({{"Hitborder rings", "hitborders-rings"}, {"No intro", "hitborders-no-intro"},
                {"Title under %", "show-title"}, {"Time in ms", "show-ms"}}),
            this->header("Hitborder colours"), this->lookBlock(), this->header("Markers")};
        for (auto const* key : settingsOf(Tab::Visual)) blocks.push_back(this->setting(key));
        this->column(blocks);
    }

    void onStyle(CCObject* sender) {
        int const count = static_cast<int>(kHitborderStyles.size());
        int const next = (static_cast<int>(hitborderStyle()) + sender->getTag() + count) % count;
        setHitborderStyle(static_cast<HitborderStyle>(next));
        this->refreshLater();
    }

    // Counters

    // A button that steps through the values of a string setting.
    struct Choice {
        char const* label;
        char const* key;
        std::array<char const*, 2> values;   // as in mod.json
    };

    static std::vector<Choice> const& layoutChoices() {
        static std::vector<Choice> const choices = {{"Order", "counter-order", {"Largest first", "Smallest first"}},
            {"Counter", "hud-side", {"Left", "Right"}}, {"ms/Hz", "ms-corner", {"Top", "Bottom"}},
            {"ms/Hz", "ms-side", {"Counter side", "Other side"}}, {"% and L*", "lstar-corner", {"Top", "Bottom"}},
            {"% and L*", "lstar-side", {"Counter side", "Other side"}}};
        return choices;
    }

    CCNode* layoutBlock() {
        float const width = kPageWidth - 8.f;
        CCSize const screen{196.f, 196.f * 320.f / 569.f};
        float const buttons = 3.f * 27.f;
        auto* node = block(screen.height + 8.f + buttons);
        float const top = node->getContentSize().height;
        auto* preview = hudPreview(cfg::counterRows(m_editPrecise), screen);
        preview->setPosition({(width - screen.width) / 2.f, top - screen.height});
        node->addChild(preview);
        auto* menu = menuIn(node);
        auto const& choices = layoutChoices();
        for (size_t i = 0; i < choices.size(); ++i) {
            float const x = i % 2 == 0 ? width / 4.f + 2.f : width * 3.f / 4.f - 2.f;
            float const y = top - screen.height - 8.f - 27.f * (static_cast<float>(i / 2) + 0.5f);
            auto const label = fmt::format("{}: {}", choices[i].label, cfg::text(choices[i].key));
            this->button(menu, label, Tone::Plain, menu_selector(TCMenuPopup::onChoice), {x, y}, width / 2.f - 10.f, 22.f, true,
                static_cast<int>(i));
        }
        return node;
    }

    void onChoice(CCObject* sender) {
        auto const index = static_cast<size_t>(sender->getTag());
        auto const& choices = layoutChoices();
        if (index >= choices.size()) return;
        auto const& choice = choices[index];
        bool const first = cfg::text(choice.key) == choice.values[0];
        Mod::get()->setSettingValue<std::string>(choice.key, first ? choice.values[1] : choice.values[0]);
        refreshDisplay(PlayLayer::get());
        this->refreshLater();
    }

    // The rows of the counter: each row can be cut in two, each edge between two rows moved or removed.
    CCNode* rowsBlock() {
        auto const& rows = cfg::counterRows(m_editPrecise);
        float const width = kPageWidth - 8.f;
        float const rowHeight = 22.f;
        float const edgeHeight = 20.f;
        size_t const count = rows.count();
        float const height = 30.f + 26.f + rowHeight * static_cast<float>(count) + edgeHeight * static_cast<float>(count - 1) + 34.f;
        auto* node = block(height);
        auto* menu = menuIn(node);
        float y = height;

        // Which windows: fractions of a frame or whole frames.
        this->button(menu, "Fractions", m_editPrecise ? Tone::Green : Tone::Plain, menu_selector(TCMenuPopup::onScheme),
            {width / 4.f + 2.f, y - 13.f}, width / 2.f - 10.f, 22.f, true, 1);
        this->button(menu, "Whole frames", m_editPrecise ? Tone::Plain : Tone::Green, menu_selector(TCMenuPopup::onScheme),
            {width * 3.f / 4.f - 2.f, y - 13.f}, width / 2.f - 10.f, 22.f, true, 0);
        y -= 30.f;

        // The limit: wider windows are not counted.
        text(node, "Limit", "bigFont.fnt", 0.4f, {width / 2.f - 92.f, y - 12.f}, {0.f, 0.5f});
        text(node, fmt::format("{} frames", cfg::maxDisplayFrames()), "bigFont.fnt", 0.4f, {width / 2.f + 30.f, y - 12.f});
        this->arrow(menu, false, menu_selector(TCMenuPopup::onLimit), {width / 2.f - 30.f, y - 12.f}, -10, 0.4f);
        this->arrow(menu, false, menu_selector(TCMenuPopup::onLimit), {width / 2.f - 12.f, y - 12.f}, -1, 0.3f);
        this->arrow(menu, true, menu_selector(TCMenuPopup::onLimit), {width / 2.f + 72.f, y - 12.f}, 1, 0.3f);
        this->arrow(menu, true, menu_selector(TCMenuPopup::onLimit), {width / 2.f + 90.f, y - 12.f}, 10, 0.4f);
        y -= 26.f;

        bool const hardestFirst = cfg::text("counter-order") == "Smallest first";
        for (size_t row = 0; row < count; ++row) {
            size_t const i = hardestFirst ? row : count - 1 - row;
            auto const [lo, hi] = rows.bounds(i);
            auto name = rows.label(i);
            if (overlay::isLessEqual(name)) name = "<" + name.substr(2);
            auto* label = text(node, name + ":", "bigFont.fnt", 0.5f, {16.f, y - rowHeight / 2.f}, {0.f, 0.5f},
                overlay::bucketColor(i, m_editPrecise));
            label->limitLabelWidth(80.f, 0.5f, 0.2f);
            auto const range = rows.precise ? fmt::format("{} to {} frames", rowNumber(lo), rowNumber(hi))
                : lo == hi ? fmt::format("{} frame{}", rowNumber(lo), lo == 1.0 ? "" : "s")
                : fmt::format("{} to {} frames", rowNumber(lo), rowNumber(hi));
            text(node, range, "chatFont.fnt", 0.7f, {110.f, y - rowHeight / 2.f}, {0.f, 0.5f}, {200, 200, 200});
            bool const canSplit = rows.count() < kBucketCount && (rows.precise ? hi - lo >= 0.02 : hi > lo);
            this->button(menu, "Split", Tone::Plain, menu_selector(TCMenuPopup::onSplit), {width - 40.f, y - rowHeight / 2.f}, 56.f,
                20.f, canSplit, static_cast<int>(i));
            y -= rowHeight;
            if (row + 1 == count) break;
            // The edge between this row and the next one down.
            size_t const edge = hardestFirst ? i : i - 1;
            float const ey = y - edgeHeight / 2.f;
            auto* line = CCLayerColor::create({255, 255, 255, 40}, width - 24.f, 1.f);
            line->setPosition({12.f, ey});
            node->addChild(line);
            text(node, rowNumber(rows.edges[edge]), "bigFont.fnt", 0.35f, {width / 2.f, ey + 1.f});
            this->arrow(menu, false, menu_selector(TCMenuPopup::onEdgeDown), {width / 2.f - 30.f, ey + 1.f}, static_cast<int>(edge), 0.3f);
            this->arrow(menu, true, menu_selector(TCMenuPopup::onEdgeUp), {width / 2.f + 30.f, ey + 1.f}, static_cast<int>(edge), 0.3f);
            this->button(menu, "Join", Tone::Plain, menu_selector(TCMenuPopup::onJoin), {width - 40.f, ey + 1.f}, 48.f, 16.f, true,
                static_cast<int>(edge));
            y -= edgeHeight;
        }
        this->button(menu, "Reset rows", Tone::Plain, menu_selector(TCMenuPopup::onResetRows), {width / 2.f, 16.f}, 110.f, 22.f,
            rows.edges != makeCounterRows(defaultRowEdges(m_editPrecise), m_editPrecise, cfg::maxDisplayFrames()).edges);
        return node;
    }

    // L* with nerves, fatigue and clicks per second, and its settings.
    CCNode* lstarBlock() {
        auto* node = block(28.f);
        auto* menu = menuIn(node);
        this->button(menu, "L* values", Tone::Plain, menu_selector(TCMenuPopup::onLStar), {(kPageWidth - 8.f) / 2.f, 14.f}, 150.f);
        return node;
    }

    void onLStar(CCObject*) {
        auto const& s = Session::get();
        bool const results = resultsForLevel(PlayLayer::get());
        openLStar(results ? lstarInputs(s) : std::vector<precision::TimedWindow>{}, [] { computeLStar(); });
    }

    void buildCounters() {
        std::vector<CCNode*> blocks = {this->header("Layout"), this->layoutBlock(),
            this->checks({{"% and L*", "show-lstar"}, {"Unused rows", "show-unused-counter"}}),
            this->lstarBlock(), this->header("Rows", menu_selector(TCMenuPopup::onRowsInfo)), this->rowsBlock()};
        for (auto const* key : settingsOf(Tab::Counters)) blocks.push_back(this->setting(key));
        this->column(blocks);
    }

    void setEdges(std::vector<double> edges) {
        cfg::setRowEdges(m_editPrecise, makeCounterRows(std::move(edges), m_editPrecise, cfg::maxDisplayFrames()).edges);
        refreshDisplay(PlayLayer::get());
        this->refreshLater();
    }

    void onScheme(CCObject* sender) {
        m_editPrecise = sender->getTag() == 1;
        this->refreshLater();
    }

    void onLimit(CCObject* sender) {
        int const limit = std::clamp(cfg::maxDisplayFrames() + sender->getTag(), 1, 240);
        Mod::get()->setSettingValue<int64_t>("max-display-window", limit);
        refreshDisplay(PlayLayer::get());
        this->refreshLater();
    }

    void onSplit(CCObject* sender) {
        auto const& rows = cfg::counterRows(m_editPrecise);
        auto const index = static_cast<size_t>(sender->getTag());
        if (index >= rows.count()) return;
        auto const [lo, hi] = rows.bounds(index);
        auto edges = rows.edges;
        edges.push_back(m_editPrecise ? std::round((lo + hi) * 50.0) / 100.0 : std::floor((lo + hi) / 2.0));
        this->setEdges(std::move(edges));
    }

    void onJoin(CCObject* sender) {
        auto edges = cfg::counterRows(m_editPrecise).edges;
        auto const index = static_cast<size_t>(sender->getTag());
        if (index >= edges.size()) return;
        edges.erase(edges.begin() + static_cast<std::ptrdiff_t>(index));
        this->setEdges(std::move(edges));
    }

    void moveEdge(size_t index, int direction) {
        auto edges = cfg::counterRows(m_editPrecise).edges;
        if (index >= edges.size()) return;
        double const value = edges[index];
        double const step = !m_editPrecise ? 1.0 : (direction < 0 ? value <= 2.0 + 1e-9 : value < 2.0 - 1e-9) ? 0.1 : 0.5;
        double const moved = value + step * direction;
        double const below = index == 0 ? 0.0 : edges[index - 1];
        double const above = index + 1 == edges.size() ? static_cast<double>(cfg::maxDisplayFrames()) : edges[index + 1];
        if (moved <= below + 1e-9 || moved >= above - 1e-9) return;
        edges[index] = moved;
        this->setEdges(std::move(edges));
    }

    void onEdgeDown(CCObject* sender) { this->moveEdge(static_cast<size_t>(sender->getTag()), -1); }
    void onEdgeUp(CCObject* sender) { this->moveEdge(static_cast<size_t>(sender->getTag()), 1); }

    void onResetRows(CCObject*) {
        this->setEdges(defaultRowEdges(m_editPrecise));
    }

    void onRowsInfo(CCObject*) {
        FLAlertLayer::create(nullptr, "Rows",
            "The rows of the counter. <cy>Fractions</c> are used when the run was counted with Decimals above 0, "
            "<cy>Whole frames</c> otherwise.\n"
            "<cy>Split</c> cuts a row in two, the arrows move the edge between two rows, <cy>Join</c> makes them one again.\n"
            "The last row goes up to the <cy>limit</c>: wider windows are free and not counted.",
            "OK", nullptr, 400.f)->show();
    }

    // Sound, Deep Count, Advanced

    void buildSettings(Tab tab) {
        std::vector<CCNode*> blocks;
        if (tab == Tab::Advanced) {
            auto* note = block(20.f);
            text(note, "Leave these as they are unless you know what they do.", "chatFont.fnt", 0.75f,
                {(kPageWidth - 8.f) / 2.f, 10.f}, {0.5f, 0.5f}, {255, 200, 120});
            blocks.push_back(note);
        }
        for (auto const* key : settingsOf(tab)) blocks.push_back(this->setting(key));
        this->column(blocks);
    }

    // Help

    void onActionsInfo(CCObject*) {
        FLAlertLayer::create(nullptr, "Buttons",
            "<cy>Record</c>: records your attempts in practice mode, from the start of the level.\n"
            "<cy>Count Windows</c>: counts the frame window of every click of your last attempt.\n"
            "<cy>Deep Count</c>: after a count, looks deeper: other timings of the click before, other holds, gaps, clicks not needed, easier ways. Slower.\n"
            "<cy>Count Macro</c>: counts a bot macro instead (GDR, xdBot, zBot, Mega Hack, ReplayEngine, TASBot).\n"
            "<cy>Decimals</c>: digits after the point the next count measures, with or without Click Between Frames in "
            "the run. 0: whole frames. More digits take a bit longer.\n"
            "<cy>Replay</c>: plays the counted run with the rings and the counter.\n"
            "<cy>Hitborders</c>: where your hitbox could be and still live through the run. Its look is in Visual.\n"
            "<cy>Graph</c>: the windows and the precision (L*) of every click.\n"
            "<cy>Save Run</c> / <cy>Saved Runs</c>: keep counts and open them later.\n"
            "<cy>Tools button</c>: opens the run editor, also for an attempt that is not counted yet.",
            "OK", nullptr, 440.f)->show();
    }

    void onOptionsInfo(CCObject*) {
        FLAlertLayer::create(nullptr, "Options",
            "<cy>Live Counter</c>: shows windows while you play, without counting first. <cy>Exact live</c>: its exact, "
            "slower mode.\n"
            "<cy>In attempts</c>: the counter, rings and ding in your own attempts. Off: only in the replay; when you die, "
            "the click that caused it shows how late or early it was.\n"
            "<cy>Releases</c>: rings on releases too. <cy>Symbols</c>: the marks after windows (the i at the top right).\n"
            "<cy>Ding</c>: a sound on every click, higher for harder ones.\n"
            "<cy>Always record</c>: records every attempt without Record and keeps the one that got furthest; Count Windows "
            "asks which to count.\n"
            "<cy>Auto-save runs</c>: keeps every count in Saved Runs. <cy>Notes</c>: what Deep Count found or you wrote, at the "
            "top during the replay.",
            "OK", nullptr, 440.f)->show();
    }

    void onLegend(CCObject*) {
        std::string text = "<cy>~</c>  depends on the previous click or on how long you hold it; after Deep Count, the window it usually has.\n"
            "<cg>-</c>  Deep Count: works again beyond a gap; the number is the part around your click.\n"
            "<cl>^</c>  Deep Count: an easier approach exists, the note says how.\n"
            "<co>!</c>  swift click, <co>!!</c> double swift, <co>!!!</c> triple swift.\n"
            "<cb>*</c>  anti-CBF: works only exactly on a frame.\n"
            "<cr>+</c>  reached a limit, may be wider.\n"
            "<cp>?</c>  the replay had left your attempt, or the run ended soon after: may be off.";
        FLAlertLayer::create(nullptr, "Symbols", text, "OK", nullptr, 420.f)->show();
    }
};

} // namespace

// Opens the mod's menu (the TC button in the pause menu).
void openMenu() {
    if (auto* popup = TCMenuPopup::create()) popup->show();
}

} // namespace tc
