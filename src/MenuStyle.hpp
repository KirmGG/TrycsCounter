#pragma once
// The look all windows of the mod share: the turning background, the buttons and the dark cards.

#include <Geode/Geode.hpp>
#include <cmath>

namespace tc {

// Button colours by what they do: counting green, recording and playing blue, Deep Count and hitborders violet,
// stopping and deleting red, the rest in the colour of the background.
enum class Tone { Plain, Green, Blue, Violet, Red };

// The grey button of the game tinted, edge and all, so every colour looks the same way.
inline ButtonSprite* tinted(ButtonSprite* sprite, Tone tone) {
    cocos2d::ccColor3B color{128, 136, 232};
    if (tone == Tone::Green) color = {110, 225, 80};
    else if (tone == Tone::Blue) color = {90, 175, 255};
    else if (tone == Tone::Violet) color = {175, 120, 255};
    else if (tone == Tone::Red) color = {255, 95, 95};
    if (sprite->m_BGSprite) sprite->m_BGSprite->setColor(color);
    return sprite;
}

// As wide as its text.
inline ButtonSprite* toneButton(char const* text, Tone tone) {
    return tinted(ButtonSprite::create(text, "goldFont.fnt", "GJ_button_04.png", 0.7f), tone);
}

inline geode::NineSlice* roundedBox(cocos2d::CCSize size, cocos2d::ccColor3B color, GLubyte opacity) {
    auto* box = geode::NineSlice::create("square02b_001.png");
    box->setContentSize(size);
    box->setColor(color);
    box->setOpacity(opacity);
    box->setAnchorPoint({0.f, 0.f});
    return box;
}

// A dark rounded card.
inline geode::NineSlice* darkCard(cocos2d::CCSize size) {
    return roundedBox(size, {0, 0, 0}, 70);
}

// A window with a blue to violet gradient in place of the brown square, with a light edge; it turns once in 24 seconds.
class MenuPopup : public geode::Popup {
    cocos2d::CCLayerGradient* m_gradient = nullptr;
    float m_angle = 0.f;

protected:
    bool initWindow(float width, float height) {
        if (!Popup::init(width, height)) return false;
        m_bgSprite->setVisible(false);
        auto* edge = roundedBox({width + 4.f, height + 4.f}, {235, 235, 255}, 255);
        edge->setPosition({-2.f, -2.f});
        m_mainLayer->addChild(edge, -2);
        auto* clip = cocos2d::CCClippingNode::create(roundedBox({width, height}, {255, 255, 255}, 255));
        clip->setAlphaThreshold(0.05f);
        clip->setContentSize({width, height});
        m_gradient = cocos2d::CCLayerGradient::create({40, 86, 205, 255}, {118, 64, 214, 255}, {1.f, 0.f});
        m_gradient->setContentSize({width, height});
        clip->addChild(m_gradient);
        m_mainLayer->addChild(clip, -1);
        this->scheduleUpdate();
        return true;
    }

    void update(float dt) override {
        Popup::update(dt);
        if (!m_gradient) return;
        constexpr float kTurn = 2.f * 3.14159265f;
        m_angle = std::fmod(m_angle + dt * kTurn / 24.f, kTurn);
        m_gradient->setVector({std::cos(m_angle), std::sin(m_angle)});
    }
};

} // namespace tc
