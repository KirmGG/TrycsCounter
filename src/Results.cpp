// Counted runs kept on disk: saving, loading and naming.

#include "App.hpp"
#include <Geode/utils/file.hpp>

namespace tc {

// The results in memory belong to the level that is being played.
bool resultsForLevel(PlayLayer* play) {
    auto const& s = Session::get();
    return play && s.hasResults && !s.source.empty() && s.resultsKey == s.levelKey;
}

// "312 inputs, 40 shown, 3 of 1 frame, completed"
std::string runSummary(std::vector<InputEvent> const& events, std::vector<WindowResult> const& windows, RunEnd end) {
    int shown = 0;
    int oneFrame = 0;
    for (size_t i = 0; i < windows.size() && i < events.size(); ++i) {
        auto const& result = windows[i];
        if (!overlay::isShown(events[i], result)) continue;
        ++shown;
        if (cfg::frames(result) <= 1.0) ++oneFrame;
    }
    return fmt::format("{} inputs, {} shown, {} of 1 frame{}", events.size(), shown, oneFrame,
        end == RunEnd::Completed ? ", completed" : "");
}

namespace {

saved::SavedRun currentRunData(PlayLayer* play, std::string const& name) {
    auto const& s = Session::get();
    saved::SavedRun data;
    data.run = s.source;
    data.windows = s.windows;
    data.baseOffset = s.baseOffset;
    data.alignmentIndex = s.alignmentIndex;
    data.units = s.units;
    data.stepTicks = s.stepTicks;
    data.precise = s.precise;
    data.levelName = saved::levelNameOf(play);
    data.levelLength = play ? play->m_levelLength : 0.f;
    data.summary = runSummary(s.source.events, s.windows, s.source.endKind);
    data.edited = s.resultsEdited;
    data.path1 = s.resultsPath1;
    data.path2 = s.resultsPath2;
    data.name = name;
    data.mismatchTick = s.resultsMismatchTick;
    data.dependent = s.dependent;
    data.uncertain = s.edgeUncertain;
    data.otherMarker = s.otherMarker;
    data.antiCbf = s.antiCbf;
    data.deepCounted = s.deepCounted;
    data.modVersion = s.resultsVersion;
    data.borders = s.borders;
    data.deep = s.deep;
    return data;
}

} // namespace

bool saveCurrentRun(PlayLayer* play, std::string const& name) {
    auto& s = Session::get();
    if (!resultsForLevel(play)) return false;
    auto const result = saved::save(s.levelKey, currentRunData(play, name));
    if (result.isErr()) {
        log::error("Could not save the run: {}", result.unwrapErr());
        Notification::create("Could not save the run: " + result.unwrapErr(), NotificationIcon::Error)->show();
        return false;
    }
    saved::removeLastCount(s.levelKey);
    s.resultsSaved = true;
    s.resultsPath = result.unwrap();
    s.resultsName = name;
    Notification::create("Run saved for this level", NotificationIcon::Success)->show();
    return true;
}

// A Recount is done: the new count replaces the saved run, under its name. A noclip run stays: its clicks were moved.
void finishRecount(PlayLayer* play) {
    auto& s = Session::get();
    auto const path = std::exchange(s.recountPath, std::nullopt);
    if (!path || !(s.resultsSaved || saveCurrentRun(play, s.recountName))) return;
    if (fitSummary().empty()) saved::removeRun(*path);
}

// Keeps the finished count on disk, so quitting the level does not lose it.
void saveLastCount(PlayLayer* play) {
    auto const& s = Session::get();
    if (!resultsForLevel(play)) return;
    if (auto result = saved::saveLastCount(s.levelKey, currentRunData(play, s.resultsName)); result.isErr())
        log::error("Could not keep the last count: {}", result.unwrapErr());
}

// Forgets the counted run of the level; saved runs stay.
void clearResults(PlayLayer* play) {
    auto& s = Session::get();
    if (!s.resultsSaved) saved::removeLastCount(s.levelKey);
    s.hasResults = false;
    s.windows.clear();
    s.dependent.clear();
    s.edgeUncertain.clear();
    s.deep.clear();
    s.borders = {};
    s.resultsKey.clear();
    s.resultsName.clear();
    ++s.lstarGeneration;
    s.lstarReady = false;
    refreshDisplay(play);
}

// The results shown when a level opens.
void loadLevelResults(PlayLayer* play) {
    auto& s = Session::get();
    if (saved::lastCountTime(s.levelKey) <= 0) return;
    // A count that just failed: the menu still says why.
    auto failure = s.reopening != Session::Reopening::No ? s.lastFailure : Session::CountFailure{};
    if (!loadSavedRun(play, saved::lastCountPath(s.levelKey), true)) return;
    s.lastFailure = std::move(failure);
    s.resultsSaved = false;
    s.resultsName.clear();
}

namespace {

// Makes a saved run the current results of the level.
void applySavedRun(PlayLayer* play, saved::SavedRun data) {
    auto& s = Session::get();
    s.source = std::move(data.run);
    s.lastFailure = {};
    s.sourceTrace.clear();
    s.windows = std::move(data.windows);
    s.baseOffset = data.baseOffset;
    s.alignmentIndex = data.alignmentIndex;
    s.units = data.units;
    s.stepTicks = data.stepTicks;
    s.precise = data.precise;
    s.hasResults = true;
    s.resultsKey = s.levelKey;
    s.resultsSaved = true;
    s.resultsName = data.name;
    s.resultsMismatchTick = data.mismatchTick;
    s.dependent = std::move(data.dependent);
    s.edgeUncertain = std::move(data.uncertain);
    s.otherMarker = std::move(data.otherMarker);
    s.antiCbf = std::move(data.antiCbf);
    s.deepCounted = data.deepCounted;
    s.resultsVersion = data.modVersion;
    s.resultsEdited = data.edited;
    s.resultsPath1 = std::move(data.path1);
    s.resultsPath2 = std::move(data.path2);
    s.borders = std::move(data.borders);
    s.deep = std::move(data.deep);
    s.trialDeathP2.clear();
    s.dependent.resize(s.source.events.size(), 0);
    s.antiCbf.resize(s.source.events.size(), 0);
    s.edgeUncertain.resize(s.source.events.size(), 0);
    s.otherMarker.resize(s.source.events.size(), 0);
    s.deep.resize(s.source.events.size(), DeepRange{});
    s.sourceSwift = swiftLevelsOf(s.source.events);
    resetDisplay(play);
    computeLStar();
    refreshDisplay(play);
}

} // namespace

bool loadSavedRun(PlayLayer* play, std::filesystem::path const& path, bool quiet) {
    auto loaded = saved::load(path);
    if (loaded.isErr()) {
        log::error("Could not load saved run {}: {}", pathString(path), loaded.unwrapErr());
        if (!quiet) Notification::create("Could not load the run: " + loaded.unwrapErr(), NotificationIcon::Error)->show();
        return false;
    }
    // The last count of the level: without it the level has to be counted, not only Deep Count.
    if (quiet && loaded.unwrap().strangeSteps) return false;
    applySavedRun(play, std::move(loaded).unwrap());
    Session::get().resultsPath = path;
    return true;
}

size_t savedRunCount(std::string const& key) {
    std::error_code ec;
    auto const dir = saved::runsDir(key);
    if (!std::filesystem::is_directory(dir, ec)) return 0;
    size_t count = 0;
    for (auto const& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.path().extension() == ".json") ++count;
    }
    return count;
}

} // namespace tc
