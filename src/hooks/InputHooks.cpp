// Hooks of the raw input: which key made each click.

#include "../App.hpp"
#include <Geode/modify/CCTouchDispatcher.hpp>

using namespace tc;

#ifdef GEODE_IS_DESKTOP
#include <Geode/modify/CCKeyboardDispatcher.hpp>

class $modify(TCKeyboard, cocos2d::CCKeyboardDispatcher) {
    bool dispatchKeyboardMSG(cocos2d::enumKeyCodes key, bool down, bool repeat, double time) {
        if (down && !repeat) notePressedKey(static_cast<int>(key));
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down, repeat, time);
    }
};
#endif

class $modify(TCTouches, cocos2d::CCTouchDispatcher) {
    void touches(cocos2d::CCSet* touches, cocos2d::CCEvent* event, unsigned int type) {
        if (type == cocos2d::CCTOUCHBEGAN && touches) {
#ifdef GEODE_IS_DESKTOP
            notePressedKey(-1);
#else
            float const half = cocos2d::CCDirector::get()->getWinSize().width / 2.f;
            for (auto it = touches->begin(); it != touches->end(); ++it)
                notePressedKey(static_cast<cocos2d::CCTouch*>(*it)->getLocation().x < half ? -1 : -2);
#endif
        }
        CCTouchDispatcher::touches(touches, event, type);
    }
};
