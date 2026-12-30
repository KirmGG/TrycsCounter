// The L* window: every model of NaN GD's precision for one run, and the numbers it depends on.

#include "App.hpp"
#include "MenuStyle.hpp"
#include <Geode/ui/TextInput.hpp>

namespace tc {

namespace {

// A number of the model the player can change. Kept as a saved value: a setting would cut its digits.
struct Field {
    char const* label;
    char const* key;
    double precision::Parameters::* value;
};

constexpr std::array<Field, 5> kFields{{
    {"Respawn (s)", "lstar-respawn", &precision::Parameters::respawn},
    {"Target (s)", "lstar-target", &precision::Parameters::target},
    {"K_T nerve", "lstar-nerve", &precision::Parameters::nerve},
    {"K_U fatigue", "lstar-fatigue", &precision::Parameters::fatigue},
    {"K_C cps", "lstar-cps", &precision::Parameters::cps},
}};

struct ModelRow {
    char const* label;
    precision::Model model;
};

constexpr std::array<ModelRow, 8> kModels{{
    {"L*", {}},
    {"Nerves", {true, false, false}},
    {"Fatigue", {false, true, false}},
    {"CPS", {false, false, true}},
    {"Nerves+Fatigue", {true, true, false}},
    {"Nerves+CPS", {true, false, true}},
    {"Fatigue+CPS", {false, true, true}},
    {"All", {true, true, true}},
}};

// Every digit that matters, without the zeros after them.
std::string exactNumber(double value) {
    auto text = fmt::format("{:.16f}", value);
    while (text.back() == '0') text.pop_back();
    if (text.back() == '.') text.pop_back();
    return text;
}

bool usable(Field const& field, double value) {
    bool const target = field.value == &precision::Parameters::target;
    return std::isfinite(value) && (target ? value > 0.0 : value >= 0.0) && value <= 1e9;
}

class LStarPopup : public MenuPopup {
    static constexpr float kWidth = 390.f;
    static constexpr float kHeight = 250.f;

    std::vector<precision::TimedWindow> m_inputs;
    std::function<void()> m_changed;
    std::array<CCLabelBMFont*, kModels.size()> m_values{};
    std::array<TextInput*, kFields.size()> m_edits{};
    std::array<CCLabelBMFont*, kFields.size()> m_names{};
    bool m_dirty = false;

public:
    static LStarPopup* create(std::vector<precision::TimedWindow> inputs, std::function<void()> changed) {
        auto* popup = new LStarPopup();
        if (popup->setup(std::move(inputs), std::move(changed))) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }

protected:
    static CCLabelBMFont* label(CCNode* parent, char const* text, CCPoint at, CCPoint anchor, float width) {
        auto* node = CCLabelBMFont::create(text, "bigFont.fnt");
        node->setAnchorPoint(anchor);
        node->setPosition(at);
        node->limitLabelWidth(width, 0.4f, 0.1f);
        parent->addChild(node);
        return node;
    }

    bool setup(std::vector<precision::TimedWindow> inputs, std::function<void()> changed) {
        if (!this->initWindow(kWidth, kHeight)) return false;
        m_inputs = std::move(inputs);
        m_changed = std::move(changed);
        this->setTitle("L* (precision)");

        CCSize const card{179.f, 162.f};
        float const top = kHeight - 42.f;
        float const rightX = kWidth - 12.f - card.width;
        for (float x : {12.f, rightX}) {
            auto* back = darkCard(card);
            back->setPosition({x, top - card.height});
            m_mainLayer->addChild(back);
        }

        float y = top - 14.f;
        for (size_t i = 0; i < kModels.size(); ++i, y -= 19.f) {
            label(m_mainLayer, kModels[i].label, {20.f, y}, {0.f, 0.5f}, 105.f);
            m_values[i] = label(m_mainLayer, "-", {12.f + card.width - 8.f, y}, {1.f, 0.5f}, 55.f);
        }

        auto const parameters = lstarParameters();
        y = top - 20.f;
        for (size_t i = 0; i < kFields.size(); ++i, y -= 30.5f) {
            m_names[i] = label(m_mainLayer, kFields[i].label, {rightX + 8.f, y}, {0.f, 0.5f}, 62.f);
            auto* edit = TextInput::create(98.f, "0", "bigFont.fnt");
            edit->setCommonFilter(CommonFilter::Float);
            edit->setMaxCharCount(20);
            edit->setPosition({rightX + card.width - 55.f, y});
            edit->setScale(0.9f);
            edit->setString(exactNumber(parameters.*kFields[i].value));
            edit->setCallback([this, i](std::string const& text) { this->typed(i, text); });
            m_mainLayer->addChild(edit);
            m_edits[i] = edit;
        }

        auto* menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        auto* defaults = toneButton("Defaults", Tone::Plain);
        defaults->setScale(0.7f);
        auto* item = CCMenuItemSpriteExtra::create(defaults, this, menu_selector(LStarPopup::onDefaults));
        item->setPosition({kWidth / 2.f, 23.f});
        menu->addChild(item);
        auto* info = CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png");
        info->setScale(0.7f);
        auto* infoItem = CCMenuItemSpriteExtra::create(info, this, menu_selector(LStarPopup::onInfo));
        infoItem->setPosition({kWidth - 22.f, kHeight - 22.f});
        menu->addChild(infoItem);
        m_mainLayer->addChild(menu);
        this->solve();
        return true;
    }

    void onClose(CCObject* sender) override {
        if (m_dirty && m_changed) m_changed();
        m_dirty = false;
        Popup::onClose(sender);
    }

    // Counted again at once: only the end of the run is solved.
    void solve() {
        auto const parameters = lstarParameters();
        for (size_t i = 0; i < kModels.size(); ++i) {
            bool const possible = !m_inputs.empty() && m_inputs.back().time + parameters.respawn < parameters.target;
            auto const text = possible ? fmt::format("{:.2f}", precision::totalLStar(m_inputs, parameters, kModels[i].model)) : "-";
            m_values[i]->setString(text.c_str());
            m_values[i]->limitLabelWidth(55.f, 0.4f, 0.1f);
        }
    }

    // A number that cannot be used turns its name red and changes nothing.
    void typed(size_t index, std::string const& text) {
        auto const& field = kFields[index];
        auto const value = utils::numFromString<double>(text);
        bool const good = value.isOk() && usable(field, value.unwrap());
        m_names[index]->setColor(good ? ccColor3B{255, 255, 255} : ccColor3B{255, 100, 100});
        if (!good) return;
        Mod::get()->setSavedValue<double>(field.key, value.unwrap());
        m_dirty = true;
        this->solve();
    }

    void onDefaults(CCObject*) {
        precision::Parameters const defaults;
        for (size_t i = 0; i < kFields.size(); ++i) {
            Mod::get()->setSavedValue<double>(kFields[i].key, defaults.*kFields[i].value);
            m_edits[i]->setString(exactNumber(defaults.*kFields[i].value));
            m_names[i]->setColor({255, 255, 255});
        }
        m_dirty = true;
        this->solve();
    }

    void onInfo(CCObject*) {
        FLAlertLayer::create(nullptr, "L*",
            "How precise you have to be to beat this run in the <cy>target</c> time (NaN GD's formula). Higher is harder.\n"
            "<cy>Nerves</c>: later clicks are harder. <cy>Fatigue</c>: every input makes the next ones harder. "
            "<cy>CPS</c>: fast clicks are harder, slow ones easier (NaN GD calls it unreliable).\n"
            "<cy>Respawn</c>: seconds every attempt costs on top. <cy>Target</c>: 86400 is 24 hours. K_T, K_U and K_C: how "
            "strong the three are.\n"
            "Respawn and Target change the L* on screen, K_T its w/ Nerves.",
            "OK", nullptr, 420.f)->show();
    }
};

} // namespace

precision::Parameters lstarParameters() {
    precision::Parameters parameters;
    for (auto const& field : kFields) {
        double const saved = Mod::get()->getSavedValue<double>(field.key, parameters.*field.value);
        if (usable(field, saved)) parameters.*field.value = saved;
    }
    return parameters;
}

void openLStar(std::vector<precision::TimedWindow> inputs, std::function<void()> changed) {
    if (auto* popup = LStarPopup::create(std::move(inputs), std::move(changed))) popup->show();
}

} // namespace tc
