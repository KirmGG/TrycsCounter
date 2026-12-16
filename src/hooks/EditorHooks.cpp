// The editor: "Show frame windows" and "Show hitborders" in its pause menu put the markers and the hitborders of
// the level's counted run over the objects.

#include "../App.hpp"
#include <Geode/modify/EditorPauseLayer.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace tc {

namespace {

constexpr char const* kEditorMarkersKey = "editor-frame-windows";
constexpr char const* kEditorBordersKey = "editor-hitborders";

bool editorOn(char const* key) {
    return Mod::get()->getSavedValue<bool>(key, false);
}

// Newest of the last count and the saved runs of a level.
std::optional<saved::SavedRunInfo> newestRun(std::string const& key) {
    auto runs = saved::list(key);
    auto last = saved::lastCount(key);
    if (last && (runs.empty() || last->created > runs.front().created)) return last;
    if (!runs.empty()) return runs.front();
    return std::nullopt;
}

// The run to show for an editor level.
std::optional<saved::SavedRunInfo> editorRun(GJGameLevel* level) {
    if (!level) return std::nullopt;
    if (auto run = newestRun(saved::levelKeyOf(level))) return run;
    std::string const name = level->m_levelName;
    std::optional<saved::SavedRunInfo> best;
    for (auto const& key : saved::levelKeys()) {
        if (!key.starts_with("local-")) continue;
        auto run = newestRun(key);
        if (run && run->levelName == name && (!best || run->created > best->created)) best = run;
    }
    return best;
}

CCNode* editorMarkerContainer(LevelEditorLayer* editor, bool create) {
    if (!editor || !editor->m_objectLayer) return nullptr;
    auto* node = editor->m_objectLayer->getChildByTag(overlay::kMarkerTag);
    if (!node && create) {
        node = CCNode::create();
        node->setTag(overlay::kMarkerTag);
        node->setID("editor-markers"_spr);
        editor->m_objectLayer->addChild(node, 99999);
    }
    return node;
}

// Removes the markers and the hitborders and draws again the ones that are on. `announce`: says what is shown.
void refreshEditorMarkers(LevelEditorLayer* editor, bool announce) {
    if (auto* old = editorMarkerContainer(editor, false)) old->removeFromParentAndCleanup(true);
    bool const markers = editorOn(kEditorMarkersKey);
    bool const borders = editorOn(kEditorBordersKey);
    if (!editor || (!markers && !borders)) return;

    auto const info = editorRun(editor->m_level);
    auto loaded = info ? saved::load(info->path) : geode::Err(std::string("no run"));
    if (loaded.isErr()) {
        if (announce) Notification::create("No counted run for this level", NotificationIcon::Info)->show();
        return;
    }
    auto const data = std::move(loaded).unwrap();
    auto* container = editorMarkerContainer(editor, true);
    if (borders && !data.borders.empty()) container->addChild(hitbordersNode(data.borders, data.run.events, nullptr), -1);
    if (!markers) {
        if (announce) {
            if (data.borders.empty()) Notification::create("No hitborders for this level", NotificationIcon::Info)->show();
            else Notification::create(fmt::format("Showing {}", saved::titleOf(*info)), NotificationIcon::Success)->show();
        }
        return;
    }
    auto const swift = swiftLevelsOf(data.run.events);
    RunView const run(data, swift);

    auto& s = Session::get();
    s.hudPrecise = data.precise;
    s.markerBoxes.clear();
    for (size_t i = 0; i < run.events.size() && i < run.windows.size(); ++i) {
        auto const& event = run.events[i];
        auto const& result = run.windows[i];
        if (!overlay::isShown(event, result)) continue;
        double const frames = shownWindow(run, i);
        bool const ranged = i < run.deep.size() && run.deep[i].ranged();
        bool const capped = result.capped() && !ranged;
        overlay::showMarkerText(container, markerEvent(run, i), frames, capped,
            cfg::windowLabel(frames, cfg::isPrecise(result), capped) + resultMarks(run, i));
    }
    s.markerBoxes.clear();
    if (!announce) return;
    if (borders && data.borders.empty()) Notification::create("No hitborders for this level", NotificationIcon::Info)->show();
    else Notification::create(fmt::format("Showing {}", saved::titleOf(*info)), NotificationIcon::Success)->show();
}

} // namespace
} // namespace tc

using namespace tc;

class $modify(TCLevelEditorLayer, LevelEditorLayer) {
    bool init(GJGameLevel* level, bool noUI) {
        if (!LevelEditorLayer::init(level, noUI)) return false;
        refreshEditorMarkers(this, false);
        return true;
    }
};

class $modify(TCEditorPauseLayer, EditorPauseLayer) {
    bool init(LevelEditorLayer* editor) {
        if (!EditorPauseLayer::init(editor)) return false;
        this->addOptions();
        return true;
    }

    // The last rows of GD's column of options.
    void addOptions() {
        auto* menu = this->getChildByIDRecursive("options-menu");
        if (!menu) return;
        std::vector<CCMenuItemToggler*> toggles;
        std::vector<CCLabelBMFont*> labels;
        for (auto* child : CCArrayExt<CCNode*>(menu->getChildren())) {
            if (auto* toggle = typeinfo_cast<CCMenuItemToggler*>(child)) toggles.push_back(toggle);
            else if (auto* label = typeinfo_cast<CCLabelBMFont*>(child)) labels.push_back(label);
        }
        if (toggles.size() < 2 || labels.empty()) return;
        std::sort(toggles.begin(), toggles.end(), [](auto* a, auto* b) { return a->getPositionY() > b->getPositionY(); });

        struct Option {
            char const* text;
            char const* key;
            SEL_MenuHandler selector;
            char const* id;
        };
        Option const options[] = {
            {"Show frame windows", kEditorMarkersKey, menu_selector(TCEditorPauseLayer::onFrameWindows), "frame-windows"},
            {"Show hitborders", kEditorBordersKey, menu_selector(TCEditorPauseLayer::onHitborders), "hitborders"},
        };
        size_t const rows = toggles.size() + std::size(options);
        float const top = toggles.front()->getPositionY();
        float const step = (top - toggles.back()->getPositionY()) / static_cast<float>(rows - 1);
        for (size_t i = 0; i < toggles.size(); ++i) {
            float const oldY = toggles[i]->getPositionY();
            float const newY = top - step * static_cast<float>(i);
            for (auto* label : labels) {
                if (std::abs(label->getPositionY() - oldY) < 2.f) label->setPositionY(newY);
            }
            toggles[i]->setPositionY(newY);
        }

        // Like the other labels: same x and scale, no wider than the widest.
        auto* reference = toggles.back();
        float labelScale = 0.f;
        float widest = 0.f;
        float labelX = 0.f;
        for (auto* other : labels) {
            labelScale = std::max(labelScale, other->getScale());
            widest = std::max(widest, other->getScaledContentWidth());
            labelX = other->getPositionX();
        }
        for (size_t i = 0; i < std::size(options); ++i) {
            auto const& option = options[i];
            float const y = top - step * static_cast<float>(toggles.size() + i);
            auto* probe = CCMenuItemToggler::createWithStandardSprites(this, option.selector, 1.f);
            auto* label = CCLabelBMFont::create(option.text, "bigFont.fnt");
            if (!probe || !label) return;
            float const size = reference->getContentHeight() / std::max(1.f, probe->getContentHeight());
            auto* toggle = CCMenuItemToggler::createWithStandardSprites(this, option.selector, size);
            toggle->toggle(editorOn(option.key));
            toggle->setID(fmt::format("{}/{}-toggle", Mod::get()->getID(), option.id).c_str());
            toggle->setPosition({reference->getPositionX(), y});
            menu->addChild(toggle);
            label->setAnchorPoint(labels.front()->getAnchorPoint());
            label->setScale(std::min(labelScale, widest / std::max(1.f, label->getContentWidth())));
            label->setPosition({labelX, y});
            label->setID(fmt::format("{}/{}-label", Mod::get()->getID(), option.id).c_str());
            menu->addChild(label);
        }
    }

    void onFrameWindows(CCObject* sender) {
        // The toggler flips after this call: its state here is the old one.
        bool const on = !static_cast<CCMenuItemToggler*>(sender)->isToggled();
        Mod::get()->setSavedValue(kEditorMarkersKey, on);
        refreshEditorMarkers(m_editorLayer, on);
    }

    void onHitborders(CCObject* sender) {
        bool const on = !static_cast<CCMenuItemToggler*>(sender)->isToggled();
        Mod::get()->setSavedValue(kEditorBordersKey, on);
        refreshEditorMarkers(m_editorLayer, on);
    }
};
