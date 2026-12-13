// Hooks of the pause menu (TC button) and the end screen.

#include "../App.hpp"
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>

using namespace tc;

class $modify(TCPauseLayer, PauseLayer) {
    // Size of the icon when there is no other button to match.
    static constexpr float kButtonSize = 28.f;

    void customSetup() {
        PauseLayer::customSetup();
        overlay::setCountingScreen(PlayLayer::get(), false);

        auto* sprite = CCSprite::create("tc-button.png"_spr);
        if (!sprite) return;
        auto* menu = typeinfo_cast<CCMenu*>(this->getChildByID("right-button-menu"));
        // As wide as the other buttons of the column.
        float width = kButtonSize;
        if (menu) {
            for (auto* item : CCArrayExt<CCNode*>(menu->getChildren())) {
                if (typeinfo_cast<CCMenuItemSpriteExtra*>(item) && item->getContentWidth() > 0.f) {
                    width = item->getContentWidth();
                    break;
                }
            }
        }
        sprite->setScale(width / std::max(1.f, sprite->getContentWidth()));
        // Reddish while the frame windows are counted.
        if (Session::get().isAnalyzing()) sprite->setColor({255, 140, 140});
        auto* button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(TCPauseLayer::onMenu));
        button->setID("menu-button"_spr);

        // The right-hand button column of the pause menu (node IDs), or our own.
        if (menu) {
            menu->addChild(button);
            menu->updateLayout();
            return;
        }
        auto const size = CCDirector::sharedDirector()->getWinSize();
        menu = CCMenu::create();
        menu->setID("pause-menu"_spr);
        menu->addChild(button);
        menu->setPosition({size.width - 36.f, size.height / 2.f});
        this->addChild(menu, 20);
    }

    void onMenu(CCObject*) {
        openMenu();
    }
};

// The end screen of a beaten level, while it is on screen. Looked up every time: a kept pointer outlives the level.
EndLevelLayer* tc::shownEndLayer() {
    auto* play = PlayLayer::get();
    if (!play) return nullptr;
    auto* scene = CCDirector::sharedDirector()->getRunningScene();
    auto* end = scene ? scene->getChildByType<EndLevelLayer>(0) : nullptr;
    if (!end) end = play->getChildByType<EndLevelLayer>(0);
    if (!end && play->m_uiLayer) end = play->m_uiLayer->getChildByType<EndLevelLayer>(0);
    return end && end->isVisible() ? end : nullptr;
}

class $modify(TCEndLayer, EndLevelLayer) {
    // Size of the icon when there is no other button to match.
    static constexpr float kButtonSize = 34.f;

    void customSetup() {
        EndLevelLayer::customSetup();

        auto* sprite = CCSprite::create("tc-button.png"_spr);
        if (!sprite) return;
        // The column of mod buttons next to the end screen (node IDs), like other mods use.
        auto* menu = typeinfo_cast<CCMenu*>(this->getChildByIDRecursive("hide-layer-menu"));
        float width = kButtonSize;
        if (menu) {
            for (auto* item : CCArrayExt<CCNode*>(menu->getChildren())) {
                if (typeinfo_cast<CCMenuItemSpriteExtra*>(item) && item->getContentWidth() > 0.f) {
                    width = item->getContentWidth();
                    break;
                }
            }
        }
        sprite->setScale(width / std::max(1.f, sprite->getContentWidth()));
        auto* button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(TCEndLayer::onTCMenu));
        button->setID("menu-button"_spr);
        if (menu) {
            menu->addChild(button);
            menu->updateLayout();
            return;
        }
        auto const size = CCDirector::sharedDirector()->getWinSize();
        menu = CCMenu::create();
        menu->setID("end-menu"_spr);
        menu->addChild(button);
        menu->setPosition({size.width - 30.f, size.height - 90.f});
        m_mainLayer->addChild(menu, 20);
    }

    // Not "onMenu": that is the game's own Menu button, a function of that name would replace it.
    void onTCMenu(CCObject*) {
        openMenu();
    }
};
