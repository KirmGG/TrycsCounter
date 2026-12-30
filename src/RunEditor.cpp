// The run editor: GD's level editor with other buttons, on a copy of the level. The logic is in RunEdit.hpp, the window
// for notes in NoteEditor.cpp.

#include "App.hpp"
#include "MenuStyle.hpp"
#include "RunEdit.hpp"
#include <Geode/modify/EditorUI.hpp>

#include <array>
#include <memory>

namespace tc {

namespace {

constexpr float kPanelHeight = 82.f;
constexpr size_t kMaxUndo = 100;
// A longer step of the path is a teleport or a respawn: no line there.
constexpr float kPathJump = 90.f;
constexpr double kNewHold = 10.0;   // steps between a new press and its release
constexpr double kMoveSteps[] = {1.0, 0.1, 0.01, 0.001};

// One input of the run with everything known about it.
struct Item {
    int id = 0;
    InputEvent e;
    WindowResult w;
    DeepRange deep;
    char dependent = 0;
    char uncertain = 0;
    char other = 0;
    char antiCbf = 0;
};
using Items = std::vector<Item>;

template <class T>
T at(std::vector<T> const& list, size_t i) {
    return i < list.size() ? list[i] : T{};
}

Items itemsOf(saved::SavedRun const& data) {
    Items items;
    for (size_t i = 0; i < data.run.events.size(); ++i) {
        items.push_back({static_cast<int>(i), data.run.events[i], at(data.windows, i), at(data.deep, i), at(data.dependent, i),
            at(data.uncertain, i), at(data.otherMarker, i), at(data.antiCbf, i)});
    }
    runedit::sortByTime(items);
    return items;
}

void putItems(saved::SavedRun& data, Items const& items) {
    data.run.events.clear();
    data.windows.clear();
    data.deep.clear();
    data.dependent.clear();
    data.uncertain.clear();
    data.otherMarker.clear();
    data.antiCbf.clear();
    for (auto const& item : items) {
        data.run.events.push_back(item.e);
        data.windows.push_back(item.w);
        data.deep.push_back(item.deep);
        data.dependent.push_back(item.dependent);
        data.uncertain.push_back(item.uncertain);
        data.otherMarker.push_back(item.other);
        data.antiCbf.push_back(item.antiCbf);
    }
    data.precise = std::any_of(data.windows.begin(), data.windows.end(),
        [](WindowResult const& w) { return w.valid && !w.exceeded && cfg::digits(w) > 0; });
}

double ticksPerFrame() {
    return static_cast<double>(cfg::rawTps()) / cfg::windowFps();
}

// True from before the level is built until the editor is left.
bool g_open = false;
// What GD had as its running scene before.
CCScene* g_sceneBefore = nullptr;

class RunEditor : public CCLayer {
    static inline RunEditor* s_open = nullptr;

    EditRequest m_request;
    LevelEditorLayer* m_editor = nullptr;
    EditorUI* m_ui = nullptr;
    saved::SavedRun m_data;        // the run as it is shown now
    std::vector<int> m_swift;
    std::vector<PathPoint> m_path1, m_path2;
    Items m_items;
    Items m_loaded;                // as in the file
    std::vector<Items> m_undo, m_redo;
    int m_nextId = 0;
    int m_selected = -1;           // id of an item
    double m_time = 0.0;           // steps: where the cross is and where Add puts a click
    double m_end = 1.0;
    size_t m_stepIndex = 0;
    bool m_withRelease = true;
    bool m_changed = false;        // since the last save
    bool m_offerRecount = false;
    int m_found = -1;              // id of the click Find put in its window, until the next change
    bool m_leaving = false;
    std::string m_note;            // what Find says, shown once the editor is on the screen

    CCNode* m_world = nullptr;     // over the objects of the level
    CCDrawNode* m_cross = nullptr;
    CCNode* m_noteView = nullptr;  // the note of the picked click, as in the level
    float m_builtFrom = 0.f;
    float m_builtTo = -1.f;

    CCLabelBMFont* m_info = nullptr;
    Slider* m_slider = nullptr;
    CCMenu* m_rows[2] = {};
    ButtonSprite *m_stepLabel = nullptr, *m_releaseLabel = nullptr, *m_windowLabel = nullptr, *m_hideLabel = nullptr,
        *m_playerLabel = nullptr, *m_buttonLabel = nullptr;

    Ref<CCTouch> m_touch;
    CCPoint m_touchStart;
    bool m_dragging = false;
    bool m_grabbed = false;
    bool m_moved = false;

public:
    static RunEditor* get() { return s_open; }

    static RunEditor* create(LevelEditorLayer* editor, EditRequest request) {
        auto* layer = new RunEditor();
        if (layer->setup(editor, std::move(request))) {
            layer->autorelease();
            return layer;
        }
        delete layer;
        return nullptr;
    }

    ~RunEditor() override {
        if (s_open != this) return;
        s_open = nullptr;
        g_open = false;
    }

    // Touches and keys, passed on by the hooks of EditorUI

    bool touchBegan(CCTouch* touch) {
        if (m_touch || m_leaving) return false;
        m_touch = touch;
        m_touchStart = touch->getLocation();
        m_dragging = m_moved = false;
        int const hit = markerAt(m_touchStart);
        // A found window can be thinner than a pixel: a drag would only lose it.
        m_grabbed = hit >= 0 && hit == m_selected && hit != m_found;
        return true;
    }

    void touchMoved(CCTouch* touch) {
        if (touch != m_touch.data()) return;
        auto const point = touch->getLocation();
        if (!m_dragging) {
            if (m_touchStart.y < kPanelHeight || ccpDistance(point, m_touchStart) < 6.f) return;
            m_dragging = true;
        }
        if (!m_grabbed) {
            this->moveCamera(touch->getDelta());
            return;
        }
        size_t const i = selectedIndex();
        if (i == runedit::kNone) return;
        // Along the path, in whole frames. Only the part of it around the click: the path can cross itself.
        auto const& path = pathOf(m_items[i].e);
        double const now = runedit::stepOf(m_items[i].e);
        double const to = std::round(nearestStep(path, toLevel(point), now - 120.0, now + 120.0));
        if (!(m_moved ? this->move(i, to) : this->moveKept(i, to))) return;
        m_moved = true;
        this->refresh();
    }

    void touchEnded(CCTouch* touch) {
        if (touch != m_touch.data()) return;
        m_touch = nullptr;
        if (m_dragging || m_touchStart.y < kPanelHeight) return;
        int const hit = markerAt(m_touchStart);
        if (hit >= 0) {
            this->select(hit, false);
            return;
        }
        m_selected = -1;
        m_time = nearestStep(m_path1, toLevel(m_touchStart), 0.0, m_end);
        this->refresh();
    }

    void key(enumKeyCodes code) {
        if (m_leaving) return;
        auto* keyboard = CCDirector::sharedDirector()->getKeyboardDispatcher();
        bool const control = keyboard->getControlKeyPressed() || keyboard->getCommandKeyPressed();
        if (control) {
            if (code == KEY_Z) this->undo();
            else if (code == KEY_Y) this->redo();
            else if (code == KEY_S) this->askSave();
            return;
        }
        switch (code) {
            case KEY_Escape: this->leave(); break;
            case KEY_Q: this->jump(-1); break;
            case KEY_E: this->jump(1); break;
            case KEY_A: case KEY_Left: case KEY_ArrowLeft: this->nudge(-1.0); break;
            case KEY_D: case KEY_Right: case KEY_ArrowRight: this->nudge(1.0); break;
            case KEY_W: case KEY_Up: case KEY_ArrowUp: this->changeWindow(1.0); break;
            case KEY_S: case KEY_Down: case KEY_ArrowDown: this->changeWindow(-1.0); break;
            case KEY_Delete: this->remove(); break;
            case KEY_N: this->add(); break;
            case KEY_F: this->find(); break;
            case KEY_T: this->editNote(); break;
            default: break;
        }
    }

    void leave() {
        // Escape can come as a key and as the back button. The question is found by its name: a reference to it would keep
        // this editor alive after it is closed.
        auto constexpr kQuestion = "leave-run-editor"_spr;
        if (m_leaving || CCDirector::sharedDirector()->getRunningScene()->getChildByID(kQuestion)) return;
        if (m_changed) {
            createQuickPopup("Leave", "The changes are <cr>not saved</c>. Leave without them?", "Stay", "Leave",
                [self = Ref(this)](FLAlertLayer*, bool yes) {
                    if (yes) self->close(false);
                })->setID(kQuestion);
            return;
        }
        if (!m_offerRecount) {
            this->close(false);
            return;
        }
        createQuickPopup("Count again",
            "You moved, added or removed clicks. The windows are still the old ones. Count the run again now?\n"
            "The count replaces windows set by hand.",
            "Not now", "Count", [self = Ref(this)](FLAlertLayer*, bool yes) { self->close(yes); })
            ->setID(kQuestion);
    }

protected:
    bool setup(LevelEditorLayer* editor, EditRequest request) {
        if (!CCLayer::init()) return false;
        m_editor = editor;
        m_ui = editor->m_editorUI;
        m_request = std::move(request);
        m_data = m_request.data;
        m_items = m_loaded = itemsOf(m_data);
        auto const find = std::exchange(m_request.find, std::nullopt);
        if (find) {
            m_items = itemsOf(find->run);
            m_changed = find->changed;
            m_note = find->note;
            m_path1 = find->path1;
            m_path2 = find->path2;
        }
        m_nextId = static_cast<int>(m_items.size());
        // The end of a macro that was never counted is not known.
        double const last = m_items.empty() ? 0.0 : runedit::stepOf(m_items.back().e);
        m_end = std::max({1.0, last, std::min<double>(m_data.run.endTick, 4'000'000) / runedit::kStepTicks,
            (find ? find->endTick : 0) / static_cast<double>(runedit::kStepTicks)});
        this->findPath();

        m_world = CCNode::create();
        editor->m_objectLayer->addChild(m_world, 99999);
        m_cross = CCDrawNode::create();
        editor->m_objectLayer->addChild(m_cross, 100000);
        this->buildTop();
        this->buildPanel();
        this->hideEditor();
        this->scheduleUpdate();
        s_open = this;
        if (find) {
            this->takeFound(*find);
            return true;
        }
        for (auto const& item : m_items) {
            if (!item.e.down || !overlay::isShown(item.e, item.w)) continue;
            this->select(item.id, true);
            return true;
        }
        // An attempt that is not counted: the click it died at.
        if (m_data.run.endKind == RunEnd::Death) {
            for (size_t i = m_items.size(); i-- > 0;) {
                if (!m_items[i].e.down) continue;
                this->select(m_items[i].id, true);
                return true;
            }
        }
        this->goTo(m_items.empty() ? 0.0 : runedit::stepOf(m_items.front().e));
        return true;
    }

    // GD shows its own buttons again now and then.
    void hideEditor() {
        for (auto* child : CCArrayExt<CCNode*>(m_ui->getChildren())) {
            if (child != this && child->isVisible()) child->setVisible(false);
        }
    }

    void update(float) override {
        this->hideEditor();
        if (!m_note.empty() && CCDirector::sharedDirector()->getRunningScene() == m_editor->getParent())
            FLAlertLayer::create(nullptr, "Find", std::exchange(m_note, {}), "OK", nullptr, 380.f)->show();
        auto const [from, to] = this->viewRange();
        if (from < m_builtFrom || to > m_builtTo) this->drawWorld();
    }

    // The path

    // From the recorded attempt, then what the last count kept, then from click to click.
    void findPath() {
        auto extend = [](std::vector<PathPoint>& path, std::vector<PathPoint> const& more) {
            int const last = path.empty() ? -1 : path.back().tick;
            for (auto const& p : more) {
                if (p.tick > last) path.push_back(p);
            }
        };
        extend(m_path1, pathOfTrace(m_data.run.trace, false));
        extend(m_path2, pathOfTrace(m_data.run.trace, true));
        extend(m_path1, m_data.path1);
        extend(m_path2, m_data.path2);
        std::vector<PathPoint> clicks;
        for (auto const& item : m_items) clicks.push_back({item.e.tick, item.e.x, item.e.y});
        extend(m_path1, clicks);
        if (m_path1.empty()) m_path1.push_back({});
    }

    // Where the player is, nullopt when the path has nothing near that time.
    static std::optional<CCPoint> pointOn(std::vector<PathPoint> const& path, double step, bool always) {
        if (path.empty()) return std::nullopt;
        double const tick = step * runedit::kStepTicks;
        auto it = std::lower_bound(path.begin(), path.end(), tick, [](PathPoint const& p, double t) { return p.tick < t; });
        if (it == path.end()) --it;
        auto const& b = *it;
        auto const& a = it == path.begin() ? b : *std::prev(it);
        if (!always && (b.tick - tick > 16.0 || tick - a.tick > 16.0)) return std::nullopt;
        if (b.tick <= a.tick || std::abs(b.x - a.x) > kPathJump) return CCPoint{a.x, a.y};
        float const part = static_cast<float>(std::clamp((tick - a.tick) / (b.tick - a.tick), 0.0, 1.0));
        return CCPoint{a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part};
    }

    static double nearestStep(std::vector<PathPoint> const& path, CCPoint point, double from, double to) {
        double best = std::max(from, 0.0);
        float bestAway = std::numeric_limits<float>::max();
        for (size_t i = 0; i < path.size(); ++i) {
            auto const& a = path[i];
            auto const& b = i + 1 < path.size() ? path[i + 1] : a;
            double const start = a.tick / static_cast<double>(runedit::kStepTicks);
            if (b.tick / static_cast<double>(runedit::kStepTicks) < from) continue;
            if (start > to) break;
            CCPoint const line{b.x - a.x, b.y - a.y};
            float const length = line.x * line.x + line.y * line.y;
            float part = 0.f;
            if (length > 0.f && std::abs(line.x) <= kPathJump)
                part = std::clamp(((point.x - a.x) * line.x + (point.y - a.y) * line.y) / length, 0.f, 1.f);
            float const dx = a.x + line.x * part - point.x;
            float const dy = a.y + line.y * part - point.y;
            if (float const away = dx * dx + dy * dy; away < bestAway) {
                bestAway = away;
                best = start + (b.tick - a.tick) * static_cast<double>(part) / runedit::kStepTicks;
            }
        }
        return std::clamp(best, std::max(from, 0.0), std::max(std::max(from, 0.0), to));
    }

    std::vector<PathPoint> const& pathOf(InputEvent const& e) const {
        return !e.player1 && pointOn(m_path2, runedit::stepOf(e), false) ? m_path2 : m_path1;
    }

    // Puts the marker of an input where the player is at its time, the way placeEvent does in the level.
    void place(InputEvent& e) const {
        double const step = runedit::stepOf(e);
        auto const p1 = pointOn(m_path1, step, true).value_or(CCPoint{e.x, e.y});
        auto const p2 = pointOn(m_path2, step, false);
        bool const twoPlayer = m_editor->m_levelSettings && m_editor->m_levelSettings->m_twoPlayerMode;
        e.dual = p2 && !twoPlayer;
        auto const own = e.dual ? (p1.y <= p2->y ? p1 : *p2) : (!e.player1 && p2 ? *p2 : p1);
        e.x = own.x;
        e.y = own.y;
        if (!e.dual) return;
        e.otherP2 = p1.y <= p2->y;
        auto const other = e.otherP2 ? *p2 : p1;
        e.ox = other.x;
        e.oy = other.y;
    }

    // The camera

    CCPoint toLevel(CCPoint screen) const { return m_editor->m_objectLayer->convertToNodeSpace(screen); }

    std::pair<float, float> viewRange() const {
        auto const size = CCDirector::sharedDirector()->getWinSize();
        return {toLevel({0.f, 0.f}).x, toLevel({size.width, 0.f}).x};
    }

    // Like the scroll wheel of the level editor.
    void moveCamera(CCPoint by) {
        auto* layer = m_editor->m_objectLayer;
        layer->setPosition(layer->getPosition() + by);
        m_ui->constrainGameLayerPosition(-100.f, -100.f);
        m_ui->updateSlider();
    }

    void showPoint(CCPoint point, bool center) {
        auto const size = CCDirector::sharedDirector()->getWinSize();
        auto* layer = m_editor->m_objectLayer;
        auto const screen = layer->convertToWorldSpace(point);
        if (!center && screen.x > 60.f && screen.x < size.width - 60.f && screen.y > kPanelHeight + 30.f &&
            screen.y < size.height - 60.f) return;
        CCPoint const middle{size.width / 2.f, (size.height + kPanelHeight) / 2.f};
        this->moveCamera(middle - screen);
    }

    void goTo(double step) {
        m_time = std::clamp(step, 0.0, m_end);
        this->showPoint(pointOn(m_path1, m_time, true).value_or(CCPointZero), true);
        this->refresh();
    }

    // The run

    size_t selectedIndex() const {
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (m_items[i].id == m_selected) return i;
        }
        return runedit::kNone;
    }

    void select(int id, bool center) {
        m_selected = id;
        size_t const i = selectedIndex();
        if (i == runedit::kNone) return;
        m_time = runedit::stepOf(m_items[i].e);
        this->showPoint({m_items[i].e.x, m_items[i].e.y}, center);
        this->refresh();
    }

    // The nearest marker under a touch, -1 for none.
    int markerAt(CCPoint screen) const {
        auto* layer = m_editor->m_objectLayer;
        int best = -1;
        float bestAway = 20.f;
        for (size_t i = 0; i < m_items.size(); ++i) {
            auto const e = markerEvent(this->view(), i);
            auto const away = ccpDistance(layer->convertToWorldSpace({e.x, e.y}), screen);
            if (away >= bestAway) continue;
            bestAway = away;
            best = m_items[i].id;
        }
        return best;
    }

    RunView view() const { return RunView(m_data, m_swift); }

    void remember() {
        m_undo.push_back(m_items);
        if (m_undo.size() > kMaxUndo) m_undo.erase(m_undo.begin());
        m_redo.clear();
        m_changed = true;
        m_found = -1;
    }

    void undo() { this->step(m_undo, m_redo); }
    void redo() { this->step(m_redo, m_undo); }

    void step(std::vector<Items>& from, std::vector<Items>& to) {
        if (from.empty() || m_touch) return;
        to.push_back(std::move(m_items));
        m_items = std::move(from.back());
        from.pop_back();
        m_changed = true;
        m_found = -1;
        this->refresh();
    }

    // The selected input, or a note that there is none.
    size_t needSelected() const {
        size_t const i = selectedIndex();
        if (i == runedit::kNone) Notification::create("Pick a click first", NotificationIcon::Info)->show();
        return i;
    }

    bool move(size_t i, double step) {
        int const partner = m_items[i].e.down && m_withRelease ? partnerId(i) : -1;
        if (!runedit::moveTo(m_items, i, step, m_end, m_withRelease)) return false;
        for (auto& item : m_items) {
            if (item.id == m_selected || item.id == partner) this->place(item.e);
        }
        if (size_t const now = selectedIndex(); now != runedit::kNone) m_time = runedit::stepOf(m_items[now].e);
        return true;
    }

    int partnerId(size_t i) const {
        size_t const partner = runedit::partnerOf(m_items, i);
        return partner == runedit::kNone ? -1 : m_items[partner].id;
    }

    void nudge(double times) {
        double const by = times * kMoveSteps[m_stepIndex];
        size_t const i = selectedIndex();
        if (i == runedit::kNone) {
            // Nothing picked: the cross moves.
            m_time = std::clamp(m_time + by, 0.0, m_end);
            this->showPoint(pointOn(m_path1, m_time, true).value_or(CCPointZero), false);
            this->refresh();
            return;
        }
        this->moveSelected(runedit::stepOf(m_items[i].e) + by);
    }

    // A move that undo takes back.
    bool moveKept(size_t i, double step) {
        auto before = m_items;
        if (!this->move(i, step)) return false;
        std::swap(before, m_items);
        this->remember();
        std::swap(before, m_items);
        return true;
    }

    void moveSelected(double step) {
        size_t const i = selectedIndex();
        if (i == runedit::kNone) return;
        if (!this->moveKept(i, step)) {
            Notification::create("Another click of this button is in the way", NotificationIcon::Info)->show();
            return;
        }
        this->select(m_selected, false);
    }

    // The next or the previous shown click from the cross; without any, the next input.
    void jump(int direction) {
        size_t const now = selectedIndex();
        for (bool shownOnly : {true, false}) {
            for (size_t n = 0; n < m_items.size(); ++n) {
                size_t const i = direction > 0 ? n : m_items.size() - 1 - n;
                auto const& item = m_items[i];
                if (shownOnly && !overlay::isShown(item.e, item.w)) continue;
                double const step = runedit::stepOf(item.e);
                bool const past = now != runedit::kNone ? (direction > 0 ? i > now : i < now)
                                                         : (direction > 0 ? step > m_time : step < m_time);
                if (!past) continue;
                this->select(item.id, false);
                return;
            }
        }
    }

    void setWindow(size_t i, double frames) {
        this->remember();
        auto& item = m_items[i];
        item.w = runedit::windowOf(frames, ticksPerFrame());
        // What the count found out about the old window.
        item.deep = {};
        item.uncertain = 0;
        item.dependent = 0;
        this->refresh();
        if (!overlay::isShown(item.e, item.w)) {
            Notification::create(item.e.down ? "Wider than the frame window limit: it will not be shown"
                                             : "Turn on Releases in Visual to see windows of releases",
                NotificationIcon::Info)->show();
        }
    }

    // By one of the last digit of the step that is picked.
    void changeWindow(double times) {
        size_t const i = needSelected();
        if (i == runedit::kNone) return;
        auto const& w = m_items[i].w;
        double const by = kMoveSteps[m_stepIndex];
        double const now = w.valid ? std::min(cfg::frames(w), static_cast<double>(cfg::maxDisplayFrames())) : 0.0;
        double const to = std::round((now + times * by) * 1000.0) / 1000.0;
        if (to > 0.0) this->setWindow(i, to);
    }

    void typeWindow() {
        size_t const i = needSelected();
        if (i == runedit::kNone) return;
        auto const& w = m_items[i].w;
        askNumber("Window in frames", w.valid ? cfg::frames(w) : 1.0, [self = Ref(this)](double value) {
            size_t const i = self->selectedIndex();
            if (i == runedit::kNone || self->m_leaving) return;
            if (value <= 0.0) Notification::create("A window is more than 0", NotificationIcon::Error)->show();
            else self->setWindow(i, value);
        });
    }

    void typeTime() {
        askNumber("Frame", m_time, [self = Ref(this)](double value) {
            if (self->m_leaving) return;
            if (self->selectedIndex() == runedit::kNone) self->goTo(value);
            else self->moveSelected(value);
        });
    }

    void editNote() {
        size_t const i = needSelected();
        if (i == runedit::kNone) return;
        auto const& item = m_items[i];
        bool const shown = overlay::isShown(item.e, item.w);
        openNoteEditor(item.e.note, countNote(this->view(), i),
            noteTemplates(shown ? shownWindow(this->view(), i) : 1.0, shown ? cfg::digits(item.w) : 1),
            [self = Ref(this)](std::string note) {
                size_t const i = self->selectedIndex();
                if (i == runedit::kNone || self->m_leaving || self->m_items[i].e.note == note) return;
                int const found = self->m_found;
                self->remember();
                self->m_found = found;
                self->m_items[i].e.note = std::move(note);
                self->refresh();
            });
    }

    void toggleHidden() {
        size_t const i = needSelected();
        if (i == runedit::kNone) return;
        if (!overlay::isShown(m_items[i].e, m_items[i].w)) {
            double const frames = m_items[i].w.valid ? cfg::frames(m_items[i].w) : 1.0;
            this->setWindow(i, std::min(frames, static_cast<double>(cfg::maxDisplayFrames())));
            return;
        }
        this->remember();
        m_items[i].w.exceeded = true;
        this->refresh();
    }

    // Another button or player for the click and its release.
    template <class Change>
    void changeInput(Change change) {
        size_t const i = needSelected();
        if (i == runedit::kNone) return;
        auto next = m_items;
        size_t const partner = runedit::partnerOf(next, i);
        for (size_t k : {i, partner}) {
            if (k == runedit::kNone) continue;
            change(next[k].e);
            next[k].e.key = 0;
            this->place(next[k].e);
        }
        this->apply(std::move(next));
    }

    // Takes the changed inputs, unless a button would be pressed while it is held.
    bool apply(Items next) {
        if (runedit::orderFaults(next) > runedit::orderFaults(m_items)) {
            Notification::create("Another click holds this button at that time", NotificationIcon::Error)->show();
            return false;
        }
        this->remember();
        m_items = std::move(next);
        this->refresh();
        return true;
    }

    // A click at the cross, picked then.
    bool add() {
        Item press;
        press.id = m_nextId++;
        press.e.down = true;
        press.e.button = 1;
        // Like the click picked, or the one before.
        for (auto const& item : m_items) {
            if (runedit::stepOf(item.e) > m_time && item.id != m_selected) continue;
            press.e.button = item.e.button;
            press.e.player1 = item.e.player1;
            if (item.id == m_selected) break;
        }
        runedit::setStep(press.e, m_time);
        double hold = std::min(kNewHold, m_end - m_time);
        for (auto const& item : m_items) {
            double const away = runedit::stepOf(item.e) - m_time;
            if (away <= 0.0 || !runedit::sameButton(item.e, press.e)) continue;
            hold = std::min(hold, away / 2.0);
            break;
        }
        Item release = press;
        release.id = m_nextId++;
        release.e.down = false;
        runedit::setStep(release.e, m_time + hold);
        this->place(press.e);
        this->place(release.e);
        int const id = press.id;
        auto next = m_items;
        next.push_back(std::move(press));
        next.push_back(std::move(release));
        runedit::sortByTime(next);
        if (!this->apply(std::move(next))) return false;
        this->select(id, false);
        return true;
    }

    // Find

    // Leaves for the level, which tries the picked click, or a new one at the cross, at other timings.
    void find() {
        if (selectedIndex() == runedit::kNone && !this->add()) return;
        FindRequest find;
        find.run = this->currentRun();
        find.click = selectedIndex();
        find.withRelease = m_withRelease;
        find.changed = m_changed;
        m_request.find = std::move(find);
        this->close(false);
    }

    // Back from it: the click goes into the middle of the window. Undo brings the old timing back.
    void takeFound(FindRequest const& find) {
        int const id = static_cast<int>(find.click);
        if (find.found) {
            this->remember();
            size_t const release = find.withRelease && m_items[find.click].e.down ? runedit::partnerOf(m_items, find.click)
                                                                                  : runedit::kNone;
            for (size_t i : {find.click, release}) {
                if (i == runedit::kNone) continue;
                runedit::setStep(m_items[i].e, runedit::stepOf(m_items[i].e) + (i == release ? find.releaseBy : find.by));
            }
            // The path is another one from the click on.
            for (auto& item : m_items) {
                if (runedit::stepOf(item.e) >= runedit::stepOf(m_items[find.click].e)) this->place(item.e);
            }
            m_items[find.click].w = find.window;
            m_items[find.click].deep = {};
            m_items[find.click].uncertain = 0;
            m_items[find.click].dependent = 0;
            runedit::sortByTime(m_items);
            m_found = id;
        }
        this->select(id, true);
    }

    void remove() {
        size_t const i = needSelected();
        if (i == runedit::kNone) return;
        if (m_items.size() <= 2) {
            Notification::create("A run needs at least one click", NotificationIcon::Error)->show();
            return;
        }
        int const id = m_items[i].id;
        int const partner = partnerId(i);
        this->remember();
        std::erase_if(m_items, [&](Item const& item) { return item.id == id || item.id == partner; });
        m_selected = -1;
        this->refresh();
    }

    // Saving

    void askSave() {
        if (!m_changed) {
            Notification::create("Nothing to save", NotificationIcon::Info)->show();
            return;
        }
        // An attempt that was never saved: nothing to replace.
        if (m_request.path.empty()) {
            this->save(false);
            return;
        }
        createQuickPopup("Save", fmt::format("Replace <cy>{}</c>, or keep it and save a new run?", m_request.title), "New run",
            "Replace", 340.f, [self = Ref(this)](FLAlertLayer*, bool replace) { self->save(replace); }, true, true);
    }

    // The run as it is now, with only what still fits its clicks.
    saved::SavedRun currentRun() const {
        auto data = m_request.data;
        putItems(data, m_items);
        auto const changedAt = runedit::firstChange(m_loaded, m_items);
        if (changedAt) {
            // From here on the run goes another way than the one recorded. The old path stays for this editor.
            data.path1 = m_path1;
            data.path2 = m_path2;
            data.run.endTick = std::max(data.run.endTick, static_cast<int>(m_end * runedit::kStepTicks));
            auto const kept = static_cast<size_t>(std::max(0, *changedAt));
            if (data.run.trace.size() > kept) data.run.trace.resize(kept);
            std::erase_if(data.run.fixes, [&](StateFix const& fix) { return fix.tick >= *changedAt; });
            std::erase_if(data.run.hits, [&](int tick) { return tick >= *changedAt; });
            data.borders = {};
            data.mismatchTick = -1;
        }
        // A note says nothing about the windows: with only notes the run stays a counted one.
        bool const windows = !changedAt && !std::equal(m_items.begin(), m_items.end(), m_loaded.begin(), m_loaded.end(),
            [](Item const& a, Item const& b) { return a.w == b.w && a.deep == b.deep && a.uncertain == b.uncertain; });
        data.edited = std::max(data.edited, changedAt ? 2 : windows ? 1 : 0);
        data.summary = runSummary(data.run.events, data.windows, data.run.endKind);
        return data;
    }

    void save(bool replace) {
        auto data = this->currentRun();
        if (replace) {
            if (auto result = saved::overwrite(m_request.path, data); result.isErr()) {
                Notification::create("Could not save the run: " + result.unwrapErr(), NotificationIcon::Error)->show();
                return;
            }
        } else {
            data.created = 0;
            data.name = m_request.title + " (edited)";
            auto result = saved::save(m_request.key, data);
            if (result.isErr()) {
                Notification::create("Could not save the run: " + result.unwrapErr(), NotificationIcon::Error)->show();
                return;
            }
            m_request.path = result.unwrap();
            m_request.title = data.name;
        }
        // Find has measured its click already: without other windows there is nothing to count again.
        bool const measured = m_found >= 0 && std::none_of(m_items.begin(), m_items.end(),
            [this](Item const& item) { return item.id != m_found && item.w.valid; });
        m_offerRecount = data.edited == 2 && !measured;
        m_request.data = std::move(data);
        m_loaded = m_items;
        m_changed = false;
        Notification::create("Run saved", NotificationIcon::Success)->show();
    }

    void close(bool recount) {
        if (std::exchange(m_leaving, true)) return;
        auto request = std::move(m_request);
        // Not from inside a touch or a key of the scene that goes away.
        Loader::get()->queueInMainThread([request = std::move(request), recount]() mutable {
            FMODAudioEngine::sharedEngine()->unloadAllEffects();
            CCDirector::sharedDirector()->popScene();
            AppDelegate::get()->m_runningScene = g_sceneBefore;
            GameManager::sharedState()->fadeInMenuMusic();
            runEditorClosed(std::move(request), recount);
        });
    }

    // Drawing

    void refresh() {
        putItems(m_data, m_items);
        m_swift = swiftLevelsOf(m_data.run.events);
        this->drawWorld();
        this->showValues();
        if (m_noteView) m_noteView->removeFromParent();
        m_noteView = nullptr;
        size_t const i = selectedIndex();
        if (i == runedit::kNone) return;
        auto const size = CCDirector::sharedDirector()->getWinSize();
        m_noteView = overlay::noteNode(clickNote(this->view(), i), true);
        m_noteView->setPosition({size.width - 8.f, size.height - 40.f});
        this->addChild(m_noteView);
    }

    void drawPath(CCDrawNode* node, std::vector<PathPoint> const& path, double from, double to, float radius, ccColor4F color) {
        CCPoint last;
        bool started = false;
        for (auto const& p : path) {
            double const step = p.tick / static_cast<double>(runedit::kStepTicks);
            if (step < from || step > to) continue;
            CCPoint const point{p.x, p.y};
            if (p.x < m_builtFrom || p.x > m_builtTo) {
                started = false;
                continue;
            }
            float const away = started ? ccpDistance(point, last) : 0.f;
            if (started && away < 2.5f) continue;
            if (started && away < kPathJump) node->drawSegment(last, point, radius, color);
            last = point;
            started = true;
        }
    }

    // The path and the markers of the part of the level in view, and as much again on both sides.
    void drawWorld() {
        auto const [from, to] = this->viewRange();
        m_builtFrom = from - (to - from);
        m_builtTo = to + (to - from);
        m_world->removeAllChildrenWithCleanup(true);
        auto* lines = CCDrawNode::create();
        m_world->addChild(lines);
        this->drawPath(lines, m_path1, 0.0, m_end, 0.7f, {0.45f, 0.8f, 1.f, 0.8f});
        this->drawPath(lines, m_path2, 0.0, m_end, 0.7f, {1.f, 0.8f, 0.4f, 0.8f});

        size_t const selected = selectedIndex();
        if (selected != runedit::kNone) {
            // How long the button is held.
            size_t const partner = runedit::partnerOf(m_items, selected);
            if (partner != runedit::kNone) {
                double const a = runedit::stepOf(m_items[selected].e);
                double const b = runedit::stepOf(m_items[partner].e);
                this->drawPath(lines, pathOf(m_items[selected].e), std::min(a, b), std::max(a, b), 1.6f, {1.f, 1.f, 1.f, 0.9f});
            }
        }

        auto& s = Session::get();
        s.hudPrecise = m_data.precise;
        s.markerBoxes.clear();
        auto const run = this->view();
        for (size_t i = 0; i < m_items.size(); ++i) {
            auto const e = markerEvent(run, i);
            if (e.x < m_builtFrom || e.x > m_builtTo) continue;
            auto const& w = m_items[i].w;
            CCPoint const point{e.x, e.y};
            if (overlay::isShown(e, w)) {
                double const frames = shownWindow(run, i);
                bool const capped = w.capped() && !m_items[i].deep.ranged();
                overlay::showMarkerText(m_world, e, frames, capped, cfg::windowLabel(frames, cfg::digits(w), capped) + resultMarks(run, i));
            } else {
                // Not shown in the game: grey, a release smaller.
                lines->drawCircle(point, e.down ? 5.f : 3.f, {0.f, 0.f, 0.f, 0.35f}, 1.f, {0.75f, 0.75f, 0.8f, 0.9f}, 24);
            }
            if (i == selected) lines->drawCircle(point, 15.f, {1.f, 1.f, 1.f, 0.12f}, 1.5f, {1.f, 1.f, 1.f, 1.f}, 40);
        }
        s.markerBoxes.clear();

        m_cross->clear();
        if (auto const p = pointOn(m_path1, m_time, true)) {
            m_cross->drawSegment({p->x - 9.f, p->y}, {p->x + 9.f, p->y}, 0.6f, {1.f, 1.f, 1.f, 0.9f});
            m_cross->drawSegment({p->x, p->y - 9.f}, {p->x, p->y + 9.f}, 0.6f, {1.f, 1.f, 1.f, 0.9f});
        }
    }

    // Buttons

    template <class Call>
    ButtonSprite* button(CCMenu* menu, char const* text, Tone tone, Call call) {
        auto* sprite = toneButton(text, tone);
        sprite->setScale(0.62f);
        menu->addChild(CCMenuItemExt::createSpriteExtra(sprite, [this, call](CCMenuItemSpriteExtra*) {
            if (!m_leaving && !m_touch) call();
        }));
        return sprite;
    }

    template <class Call>
    void iconButton(CCMenu* menu, char const* frame, float scale, Call call) {
        auto* sprite = CCSprite::createWithSpriteFrameName(frame);
        if (!sprite) return;
        sprite->setScale(scale);
        menu->addChild(CCMenuItemExt::createSpriteExtra(sprite, [this, call](CCMenuItemSpriteExtra*) {
            if (!m_leaving && !m_touch) call();
        }));
    }

    CCMenu* menuAt(CCPoint position, CCPoint anchor, CCSize size, AxisAlignment align) {
        auto* menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint(anchor);
        menu->setPosition(position);
        menu->setContentSize(size);
        menu->setLayout(RowLayout::create()->setGap(5.f)->setAxisAlignment(align)->setAutoScale(true));
        this->addChild(menu, 1);
        return menu;
    }

    void buildTop() {
        auto const size = CCDirector::sharedDirector()->getWinSize();
        auto* left = this->menuAt({8.f, size.height - 20.f}, {0.f, 0.5f}, {150.f, 30.f}, AxisAlignment::Start);
        this->button(left, "Exit", Tone::Plain, [this] { this->leave(); });
        this->iconButton(left, "GJ_undoBtn_001.png", 0.65f, [this] { this->undo(); });
        this->iconButton(left, "GJ_redoBtn_001.png", 0.65f, [this] { this->redo(); });
        left->updateLayout();
        auto* right = this->menuAt({size.width - 8.f, size.height - 20.f}, {1.f, 0.5f}, {110.f, 30.f}, AxisAlignment::End);
        this->button(right, "?", Tone::Plain, [this] { this->showHelp(); });
        this->button(right, "Save", Tone::Green, [this] { this->askSave(); });
        right->updateLayout();

        m_slider = Slider::create(this, menu_selector(RunEditor::onSlider), 0.8f);
        m_slider->setPosition({size.width / 2.f, size.height - 16.f});
        this->addChild(m_slider, 1);

        auto* zoom = CCMenu::create();
        zoom->ignoreAnchorPointForPosition(false);
        zoom->setAnchorPoint({0.f, 0.5f});
        zoom->setContentSize({30.f, 70.f});
        zoom->setPosition({6.f, (size.height + kPanelHeight) / 2.f});
        zoom->setLayout(ColumnLayout::create()->setGap(6.f)->setAxisReverse(true));
        this->addChild(zoom, 1);
        this->iconButton(zoom, "GJ_zoomInBtn_001.png", 0.7f, [this] { m_ui->zoomIn(nullptr); });
        this->iconButton(zoom, "GJ_zoomOutBtn_001.png", 0.7f, [this] { m_ui->zoomOut(nullptr); });
        zoom->updateLayout();
    }

    void buildPanel() {
        auto const size = CCDirector::sharedDirector()->getWinSize();
        auto* back = CCLayerGradient::create({32, 66, 160, 235}, {88, 48, 165, 235}, {1.f, 0.f});
        back->setContentSize({size.width, kPanelHeight});
        this->addChild(back);

        m_info = CCLabelBMFont::create("", "chatFont.fnt");
        m_info->setPosition({size.width / 2.f, kPanelHeight - 11.f});
        this->addChild(m_info, 1);

        CCSize const row{size.width - 16.f, 28.f};
        auto* time = m_rows[0] = this->menuAt({size.width / 2.f, 47.f}, {0.5f, 0.5f}, row, AxisAlignment::Center);
        this->button(time, "< Click", Tone::Plain, [this] { this->jump(-1); });
        this->button(time, "Click >", Tone::Plain, [this] { this->jump(1); });
        this->button(time, "<<", Tone::Blue, [this] { this->nudge(-10.0); });
        this->button(time, "<", Tone::Blue, [this] { this->nudge(-1.0); });
        m_stepLabel = this->button(time, "Step 0.001", Tone::Plain, [this] {
            m_stepIndex = (m_stepIndex + 1) % std::size(kMoveSteps);
            this->showValues();
        });
        this->button(time, ">", Tone::Blue, [this] { this->nudge(1.0); });
        this->button(time, ">>", Tone::Blue, [this] { this->nudge(10.0); });
        this->button(time, "Frame", Tone::Plain, [this] { this->typeTime(); });
        m_releaseLabel = this->button(time, "Release: moves too", Tone::Plain, [this] {
            m_withRelease = !m_withRelease;
            this->showValues();
        });

        auto* click = m_rows[1] = this->menuAt({size.width / 2.f, 18.f}, {0.5f, 0.5f}, row, AxisAlignment::Center);
        this->button(click, "-", Tone::Blue, [this] { this->changeWindow(-1.0); });
        m_windowLabel = this->button(click, "Window 00.000", Tone::Plain, [this] { this->typeWindow(); });
        this->button(click, "+", Tone::Blue, [this] { this->changeWindow(1.0); });
        this->button(click, "Find", Tone::Green, [this] { this->find(); });
        m_hideLabel = this->button(click, "Hide", Tone::Plain, [this] { this->toggleHidden(); });
        this->button(click, "Note", Tone::Plain, [this] { this->editNote(); });
        m_playerLabel = this->button(click, "Player 1", Tone::Plain, [this] {
            this->changeInput([](InputEvent& e) { e.player1 = !e.player1; });
        });
        m_buttonLabel = this->button(click, "Right", Tone::Plain, [this] {
            this->changeInput([](InputEvent& e) { e.button = e.button % 3 + 1; });
        });
        this->button(click, "Add click", Tone::Green, [this] { this->add(); });
        this->button(click, "Delete", Tone::Red, [this] { this->remove(); });
    }

    void showHelp() {
        FLAlertLayer::create(nullptr, "Run editor",
            "<cy>Tap</c> a click to pick it. Drag the picked one to move it along the path, drag anywhere else to move the camera.\n"
            "<cy>Tap the path</c> to put the cross there: Add click makes a click at it.\n"
            "<cy>Find</c> measures the picked click, or a new one at the cross, in the level. A rough click is enough, you do "
            "not have to pass it.\n"
            "<cy>Note</c> writes the text the replay shows at the top when it gets to the click.\n"
            "Grey rings are inputs without a shown window.\n"
            "<cy>Keys</c>: Q E other click, A D move, W S window, F find, T note, N add, Delete, Ctrl+Z, Ctrl+Y, Ctrl+S.",
            "OK", nullptr, 380.f)->show();
    }

    void onSlider(CCObject*) {
        if (m_leaving) return;
        m_selected = -1;
        m_time = std::clamp(static_cast<double>(m_slider->getValue()), 0.0, 1.0) * m_end;
        this->showPoint(pointOn(m_path1, m_time, true).value_or(CCPointZero), true);
        this->refresh();
    }

    void showValues() {
        size_t const i = selectedIndex();
        double const seconds = m_time * runedit::kStepTicks / cfg::rawTps();
        auto const frame = rowNumber(std::round(m_time * 1000.0) / 1000.0);
        std::string text = fmt::format("Frame {}   {:.2f} s", frame, seconds);
        if (i != runedit::kNone) {
            auto const& item = m_items[i];
            auto const number = std::count_if(m_items.begin(), m_items.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                [](Item const& other) { return other.e.down; });
            text = fmt::format("{} {}   {}", item.e.down ? "Click" : "Release of click", number, text);
            if (size_t const partner = runedit::partnerOf(m_items, i); partner != runedit::kNone) {
                double const hold = std::abs(runedit::stepOf(m_items[partner].e) - runedit::stepOf(item.e));
                text += fmt::format("   held {} frames", rowNumber(std::round(hold * 1000.0) / 1000.0));
            }
            bool const shown = overlay::isShown(item.e, item.w);
            m_windowLabel->setString(shown
                ? ("Window " + cfg::windowLabel(shownWindow(this->view(), i), cfg::digits(item.w), false)).c_str() : "Window -");
            m_hideLabel->setString(shown ? "Hide" : "Show");
            m_playerLabel->setString(item.e.player1 ? "Player 1" : "Player 2");
            m_buttonLabel->setString(item.e.button == 2 ? "Left" : item.e.button == 3 ? "Right" : "Jump");
        } else {
            m_windowLabel->setString("Window -");
        }
        if (m_data.levelLength > 0.f) {
            auto const p = pointOn(m_path1, m_time, true).value_or(CCPointZero);
            text += fmt::format("   {:.1f}%", std::clamp(100.f * p.x / m_data.levelLength, 0.f, 100.f));
        }
        m_info->setString(text.c_str());
        m_info->limitLabelWidth(CCDirector::sharedDirector()->getWinSize().width - 20.f, 0.75f, 0.3f);
        m_stepLabel->setString(fmt::format("Step {}", rowNumber(kMoveSteps[m_stepIndex])).c_str());
        m_releaseLabel->setString(m_withRelease ? "Release: moves too" : "Release: stays");
        m_slider->setValue(static_cast<float>(m_time / m_end));
        for (auto* row : m_rows) row->updateLayout();
    }
};

} // namespace

bool runEditorOpen() {
    return g_open;
}

void openRunEditor(EditRequest request) {
    // A copy: nothing here can change the level.
    auto* copy = GJGameLevel::create();
    auto* level = request.level.data();
    if (std::string(level->m_levelString).empty()) {
        showError("GD has no objects of this level here. Open the level once, then try again.");
        return;
    }
    copy->m_levelString = level->m_levelString;
    copy->m_levelName = level->m_levelName;
    copy->m_audioTrack = level->m_audioTrack;
    copy->m_songID = level->m_songID;
    copy->m_songIDs = level->m_songIDs;
    copy->m_sfxIDs = level->m_sfxIDs;
    copy->m_twoPlayerMode = level->m_twoPlayerMode;
    copy->m_gameVersion = level->m_gameVersion;
    copy->m_levelType = GJLevelType::Editor;
    g_open = true;
    g_sceneBefore = AppDelegate::get()->m_runningScene;
    auto* scene = LevelEditorLayer::scene(copy, false);
    auto* editor = scene ? scene->getChildByType<LevelEditorLayer>(0) : nullptr;
    auto* hud = editor && editor->m_editorUI && editor->m_objectLayer ? RunEditor::create(editor, std::move(request)) : nullptr;
    if (!hud) {
        g_open = false;
        AppDelegate::get()->m_runningScene = g_sceneBefore;
        showError("GD could not open its editor for this level.");
        return;
    }
    hud->setID("run-editor"_spr);
    editor->m_editorUI->addChild(hud, 10000);
    CCDirector::sharedDirector()->pushScene(scene);
}

} // namespace tc

using namespace tc;

// While a run is edited the level editor gets no touches or keys of its own.
class $modify(TCEditorUI, EditorUI) {
    static void onModify(auto& self) {
        for (auto const* name : {"EditorUI::ccTouchBegan", "EditorUI::ccTouchMoved", "EditorUI::ccTouchEnded",
                 "EditorUI::ccTouchCancelled", "EditorUI::keyDown", "EditorUI::keyBackClicked", "EditorUI::onPause"})
            (void)self.setHookPriority(name, Priority::First);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent* event) {
        if (auto* editor = RunEditor::get()) return editor->touchBegan(touch);
        return EditorUI::ccTouchBegan(touch, event);
    }

    void ccTouchMoved(CCTouch* touch, CCEvent* event) {
        if (auto* editor = RunEditor::get()) return editor->touchMoved(touch);
        EditorUI::ccTouchMoved(touch, event);
    }

    void ccTouchEnded(CCTouch* touch, CCEvent* event) {
        if (auto* editor = RunEditor::get()) return editor->touchEnded(touch);
        EditorUI::ccTouchEnded(touch, event);
    }

    void ccTouchCancelled(CCTouch* touch, CCEvent* event) {
        if (auto* editor = RunEditor::get()) return editor->touchEnded(touch);
        EditorUI::ccTouchCancelled(touch, event);
    }

    void keyDown(enumKeyCodes key, double timestamp) {
        if (auto* editor = RunEditor::get()) return editor->key(key);
        EditorUI::keyDown(key, timestamp);
    }

    void keyBackClicked() {
        if (auto* editor = RunEditor::get()) return editor->leave();
        EditorUI::keyBackClicked();
    }

    void onPause(CCObject* sender) {
        // GD also calls it when the window loses focus: nothing to pause here.
        if (!RunEditor::get()) EditorUI::onPause(sender);
    }
};
