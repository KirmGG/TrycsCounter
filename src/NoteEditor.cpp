// The window of the run editor with the note of a click: written line by line, or started from the notes of the count.

#include "App.hpp"
#include "MenuStyle.hpp"

namespace tc {

namespace {

constexpr float kWidth = 400.f;
constexpr float kHeight = 270.f;
constexpr float kListTop = 228.f;
constexpr float kListBottom = 66.f;

class NotePopup : public MenuPopup {
    std::vector<std::string> m_lines;
    std::vector<std::string> m_counted;   // the note of the count, if it has one
    std::vector<NoteTemplate> m_templates;
    std::function<void(std::string)> m_changed;
    CCNode* m_list = nullptr;

public:
    static NotePopup* create(std::string const& note, std::vector<std::string> counted, std::vector<NoteTemplate> templates,
        std::function<void(std::string)> changed) {
        auto* popup = new NotePopup();
        popup->m_lines = note.empty() ? counted : noteLines(note);
        popup->m_counted = std::move(counted);
        popup->m_templates = std::move(templates);
        popup->m_changed = std::move(changed);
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
        this->setTitle("Note");
        auto* card = darkCard({kWidth - 24.f, kListTop - kListBottom + 8.f});
        card->setPosition({12.f, kListBottom - 4.f});
        m_mainLayer->addChild(card);

        auto* add = CCMenu::create();
        add->ignoreAnchorPointForPosition(false);
        add->setContentSize({kWidth - 24.f, 28.f});
        add->setPosition({kWidth / 2.f, 43.f});
        add->setLayout(RowLayout::create()->setGap(5.f)->setAutoScale(true));
        m_mainLayer->addChild(add);
        this->button(add, "+ Text", Tone::Green, [this] {
            if (this->isFull(1)) return;
            askName("New line", "", [self = Ref(this)](std::string const& typed) {
                auto const line = readable(typed);
                if (line.empty()) return;
                self->m_lines.push_back(line);
                self->change();
            }, kLineChars);
        });
        for (auto const& preset : m_templates) {
            this->button(add, preset.name, Tone::Plain, [this, &preset] {
                if (this->isFull(preset.lines.size())) return;
                m_lines.insert(m_lines.end(), preset.lines.begin(), preset.lines.end());
                this->change();
            });
        }
        if (!m_counted.empty()) {
            this->button(add, "Reset", Tone::Red, [this] {
                m_lines = m_counted;
                this->change();
            });
        }
        add->updateLayout();

        auto* hint = CCLabelBMFont::create("Tap a number to change it, tap the text to write the line again.", "chatFont.fnt");
        hint->limitLabelWidth(kWidth - 30.f, 0.6f, 0.3f);
        hint->setPosition({kWidth / 2.f, 17.f});
        m_mainLayer->addChild(hint);
        this->showLines();
        return true;
    }

private:
    static constexpr int kLineChars = 60;

    template <class Call>
    void button(CCMenu* menu, char const* text, Tone tone, Call call) {
        auto* sprite = toneButton(text, tone);
        sprite->setScale(0.62f);
        menu->addChild(CCMenuItemExt::createSpriteExtra(sprite, [call](CCMenuItemSpriteExtra*) { call(); }));
    }

    // What was typed, without letters the font does not have.
    static std::string readable(std::string const& typed) {
        auto const lines = noteLines(typed);
        auto const line = lines.empty() ? std::string{} : lines.front();
        if (line != typed) Notification::create("Notes can have only English letters", NotificationIcon::Info)->show();
        return line;
    }

    bool isFull(size_t more) const {
        if (m_lines.size() + more <= kMaxNoteLines) return false;
        Notification::create(fmt::format("A note has at most {} lines", kMaxNoteLines), NotificationIcon::Info)->show();
        return true;
    }

    // Every change goes to the run at once: closing the window loses nothing, and undo takes it back.
    void change() {
        m_changed(m_lines == m_counted ? "" : noteOfLines(m_lines));
        // Not inside the button that is removed by it.
        Loader::get()->queueInMainThread([self = Ref(this)] { self->showLines(); });
    }

    void showLines() {
        if (m_list) m_list->removeFromParent();
        auto* menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        m_list = menu;
        m_mainLayer->addChild(menu, 1);
        if (m_lines.empty()) {
            auto* empty = CCLabelBMFont::create("No note", "bigFont.fnt");
            empty->setScale(0.45f);
            empty->setOpacity(120);
            empty->setPosition({kWidth / 2.f, (kListTop + kListBottom) / 2.f});
            menu->addChild(empty);
            return;
        }
        float const pitch = std::min(20.f, (kListTop - kListBottom) / static_cast<float>(m_lines.size()));
        float const left = 42.f;
        for (size_t i = 0; i < m_lines.size(); ++i) {
            float const y = kListTop - pitch * (static_cast<float>(i) + 0.5f);
            if (auto* icon = CCSprite::createWithSpriteFrameName("GJ_deleteBtn_001.png")) {
                icon->setScale(pitch / 20.f * 0.42f);
                auto* remove = CCMenuItemExt::createSpriteExtra(icon, [this, i](CCMenuItemSpriteExtra*) {
                    m_lines.erase(m_lines.begin() + static_cast<std::ptrdiff_t>(i));
                    this->change();
                });
                remove->setPosition({26.f, y});
                menu->addChild(remove);
            }
            auto const parts = noteParts(m_lines[i]);
            std::vector<CCLabelBMFont*> labels;
            float width = 0.f;
            for (auto const& part : parts) {
                labels.push_back(overlay::noteLabel(part, pitch / 20.f * 0.5f));
                width += labels.back()->getScaledContentSize().width;
            }
            float const fit = std::min(1.f, (kWidth - 18.f - left) / width);
            float x = left;
            for (size_t k = 0; k < parts.size(); ++k) {
                auto* label = labels[k];
                label->setScale(label->getScale() * fit);
                // A number outside of brackets has no colour of its own: it is only marked here.
                if (parts[k].number && !parts[k].window) label->setColor({150, 210, 255});
                auto* item = CCMenuItemExt::createSpriteExtra(label, [this, i, part = parts[k]](CCMenuItemSpriteExtra*) {
                    if (part.number) this->askPart(i, part);
                    else this->askLine(i);
                });
                item->setPosition({x + label->getScaledContentSize().width / 2.f, y});
                x += label->getScaledContentSize().width;
                menu->addChild(item);
            }
        }
    }

    void askPart(size_t i, NotePart const& part) {
        askNumber(part.window ? "Window in frames" : "Number", utils::numFromString<double>(part.value()).unwrapOr(0.0),
            [self = Ref(this), i, part](double value) {
                self->m_lines[i] = withNumber(self->m_lines[i], part, rowNumber(std::max(0.0, value)));
                self->change();
            });
    }

    void askLine(size_t i) {
        askName("Line", m_lines[i], [self = Ref(this), i](std::string const& typed) {
            auto const line = readable(typed);
            if (line.empty()) return;
            self->m_lines[i] = line;
            self->change();
        }, kLineChars);
    }
};

} // namespace

void openNoteEditor(std::string const& note, std::vector<std::string> counted, std::vector<NoteTemplate> templates,
    std::function<void(std::string)> changed) {
    if (auto* popup = NotePopup::create(note, std::move(counted), std::move(templates), std::move(changed))) popup->show();
}

} // namespace tc
