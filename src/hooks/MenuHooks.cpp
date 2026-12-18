// The main menu (the TC button, notices) and the game closing.

#include "../App.hpp"
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/AppDelegate.hpp>

using namespace tc;

namespace {

// Attempt Playback crashes the game together with this mod: once a launch, while that is not fixed.
void warnAboutAttemptPlayback() {
    static bool shown = false;
    if (shown || !Loader::get()->isModLoaded("manshoety.attemptplayback")) return;
    shown = true;
    Loader::get()->queueInMainThread([] {
        FLAlertLayer::create("TrycsCounter",
            "<cy>Attempt Playback</c> crashes the game together with TrycsCounter for now. "
            "Turn it off in Geode > Mods until it is fixed. The fix is coming soon.", "OK")->show();
    });
}

} // namespace

class $modify(TCMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        checkForUpdates();
        warnAboutAttemptPlayback();
        auto* menu = this->getChildByID("bottom-menu");
        auto* sprite = CCSprite::create("tc-menu-button.png"_spr);
        if (!menu || !sprite) return true;
        // As high as the other buttons of the row.
        float size = 46.f;
        for (auto* item : CCArrayExt<CCNode*>(menu->getChildren())) {
            if (item->getContentHeight() > 0.f) {
                size = item->getContentHeight();
                break;
            }
        }
        sprite->setScale(size / std::max(1.f, sprite->getContentHeight()));
        auto* button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(TCMenuLayer::onLibrary));
        button->setID("library-button"_spr);
        menu->addChild(button);
        menu->updateLayout();
        return true;
    }

    void onLibrary(CCObject*) {
        openLibrary();
    }
};

// The game closes (or saves) while a level is open: what was recorded there is kept as when leaving the level.
class $modify(TCAppDelegate, AppDelegate) {
    void trySaveGame(bool force) {
        if (auto* play = PlayLayer::get()) {
            keepRecordedRun(play);
            keepCountProgress(play);
        }
        AppDelegate::trySaveGame(force);
    }
};
