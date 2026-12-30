#pragma once
// Runtime state shared by all hooks.

#include <Geode/Geode.hpp>

#include "BorderBands.hpp"
#include "Compat.hpp"
#include "CorrectionSearch.hpp"
#include "ExactCheckpoints.hpp"
#include "HoldSearch.hpp"
#include "KnownRuns.hpp"
#include "RunMerge.hpp"
#include "ProbePlanner.hpp"
#include "WindowFinder.hpp"
#include "WindowMath.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <functional>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

namespace tc {

struct InputEvent {
    int tick = 0;
    bool down = false;
    int button = 0;
    bool player1 = true;
    float x = 0.f;
    float y = 0.f;
    // Registered between two physics steps (Click Between Steps).
    bool betweenSteps = false;
    // Click Between Frames: the input was applied inside the player update of physics step `tick`.
    bool cbf = false;
    double frac = 0.0;
    // The mod gave it this timing (a try), the player did not.
    bool moved = false;
    // A dual played by one player: x, y is the lower player, this the other one.
    bool dual = false;
    bool otherP2 = false;
    float ox = 0.f;
    float oy = 0.f;
    // The key that made it: a key code, -1 the mouse or the left half of a touch screen, -2 the right half; 0 unknown.
    int key = 0;
    // Written in the run editor, shown instead of the note of the count (see NoteText.hpp). Empty: none.
    std::string note;
};

struct CheckpointInfo {
    int tick = 0;
    CheckpointObject* object = nullptr;
    // Size of the game's checkpoint list right after this checkpoint was added.
    size_t arrayCount = 0;
};

// A live measurement that waits for its verdict tick.
struct LiveJob {
    size_t index = 0;
    int verdictTick = 0;
};

// A saved game state taken shortly before a click.
struct LiveSnapshot {
    int tick = 0;
    geode::Ref<CheckpointObject> object;
};

// Live Counter (trajectory mode): copies of the players taken during the attempt.
struct TrajSnapshot {
    int tick = 0;
    geode::Ref<PlayerObject> p1;
    geode::Ref<PlayerObject> p2;
};

// Live Counter: state of a player at the start of a command tick.
struct LiveState {
    int tick = -1;
    float x = 0.f;
    float y = 0.f;
    double vy = 0.0;
    float size = 1.f;
    unsigned flags = 0;
};

// One simulated copy of a player inside a live measurement.
using ActivationFlags = std::array<bool, 3>;

struct SimRun {
    // Orbs and pads this copy used: each copy has its own, the level keeps its own.
    std::map<EnhancedGameObject*, ActivationFlags> used;
    geode::Ref<PlayerObject> sim;
    int tick = 0;
    InputEvent click;
    int shift = 0;
    size_t firstIndex = 0;      // first recorded input at or after the copy's start
    size_t applied = 0;         // planned inputs already applied
    int adaptMode = 0;          // correction attempt, see correctionShift
    int adaptAfterTick = 0;
    int deathTick = 0;
};

// Live Counter: the measurement of one click, run in step with the real attempt.
struct LiveMeasure {
    size_t index = 0;
    InputEvent event;
    bool player1 = true;
    int units = 1;
    size_t partner = std::string::npos;   // index of the release of a measured press, once known
    int startTick = 0;
    geode::Ref<PlayerObject> start;
    ProbePlanner planner;
    size_t plannerIndex = 0;
    SimRun control;
    SimRun trial;
    int trials = 0;
    bool done = false;
    std::string why;
};

enum class Stage {
    Idle,            // practice mode or nothing to record
    Recording,       // real attempt, inputs are recorded
    BaselineReplay,  // analysis: replay of the recorded run
    Probing,         // analysis: shifted-input trials
    Complete,        // analysis finished, waiting for the next reset
    Replay           // showing the counted run
};

enum class ProbeOutcome {
    None,
    Died,
    Survived
};

// State of one player at the start of a command tick.
struct PlayerTrace {
    float x = 0.f;
    float y = 0.f;
    double yVel = 0.0;
    float rotation = 0.f;
    float size = 1.f;
    float speed = 0.f;
    unsigned flags = 0;   // ground, gravity, game mode, held jump, ... (see playerTrace)
};

// Both players at the start of a command tick.
struct TraceState {
    PlayerTrace p1;
    PlayerTrace p2;
    bool dual = false;
    bool valid = false;
    // Only the positions are known: no velocity, flags, or player 2 unless `dual`.
    bool positionsOnly = false;
};

// Runs of the count that met an earlier run stop there and take over its end (mergeRuns).
struct MergeState {
    RunMerges runs;
    size_t index = std::string::npos;   // the click they belong to
    KnownRuns nearly;                   // ends taken over from runs that met only nearly: for the samples of Deep Count
    std::vector<MergePoint> baseline;   // the baseline replay, every RunMerges::kEvery raw ticks
    std::vector<uint64_t> baselineEvents;
    std::vector<int> home;              // recorded tick of every input
    bool wholeWay = false;              // the level remembers the way of the player
    // The current run.
    KnownRuns::Key twin;                // the same run with fewer moved clicks, empty: none
    uint64_t events = 0;                // the triggers that fired
    std::vector<uint64_t> left;         // hash of the inputs from each one on
    unsigned held = 0;
    size_t heldAt = 0;
    bool met = false;
    int looseSince = -1;                // a strict run: since when and from when on it counts as back near the path
    int looseTick = -1;
    std::optional<RunOutcome> loose;    // a strict run that met another: how it ends when near is enough
};

// Length of the player updates of one physics step, from this raw tick on until the next entry.
struct StepDt {
    int tick = 0;
    float p1 = 0.f;
    float p2 = 0.f;
};

// A correction of the player made by the replay.
struct StateFix {
    int tick = 0;
    bool player2 = false;
    float fromX = 0.f;
    float fromY = 0.f;
    double fromVy = 0.0;
    float toX = 0.f;
    float toY = 0.f;
    double toVy = 0.0;
};

// A recorded attempt together with how it ended.
struct Respawn {
    int tick = 0;
    int reached = 0;
};

// Where the players were at the first traced raw tick of an attempt.
struct StartPoint {
    int tick = -1;   // -1: not known (runs before 0.4.0, bot macros)
    float x1 = 0.f;
    float y1 = 0.f;
    float x2 = 0.f;
    float y2 = 0.f;
    bool dual = false;
};

struct RunRecord {
    std::vector<InputEvent> events;
    int endTick = -1;
    RunEnd endKind = RunEnd::Death;
    // Raw ticks where the player touched a hazard but lived on (noclip).
    std::vector<int> hits;
    // State of the players per raw tick of this attempt.
    std::vector<TraceState> trace;
    std::vector<StepDt> stepDts;
    // Where the attempt went on from a practice checkpoint.
    std::vector<Respawn> respawns;
    // Corrections the baseline replay needed to follow the attempt (sorted by tick).
    std::vector<StateFix> fixes;
    // A bot macro: no positions or trace were recorded.
    bool fromMacro = false;
    bool openEnd = false;
    // X of the Start Pos the attempt began at; -1: the start of the level.
    float startX = -1.f;
    StartPoint start;
    // The random of the level: from each raw tick on, the salt of that life (see seedRandom).
    std::vector<std::pair<int, uint32_t>> seeds;
    // The replay only follows this attempt when it respawns at its checkpoints too (see repeatDueRespawn).
    bool repeatRespawns = false;
    // Played with Click Between Frames: every input goes inside the player update, also one at the start of a step.
    // The game has cleared the touched orbs by then, so a click just after an orb does not use it.
    bool cbfSteps = false;
    // TPS the game ran at while this attempt was played; 0: not known (older runs, macros).
    int tps = 0;
    // Played with noclip: its clicks are still being moved to where the icon gets through (NoclipFit.cpp).
    bool fitClicks = false;

    bool empty() const { return events.empty(); }
};

// Deep Count result of one click.
struct DeepRange {
    double lo = 0.0;
    double hi = 0.0;
    bool broken = false;
    // The average window over the timings of the inputs around the click (expectedWindow), 0 if unknown.
    double typical = 0.0;
    // Disconnected window: its pieces and the step they were measured with.
    double step = 0.0;
    std::vector<WindowSpan> spans;

    // Easier approach: the widest window found with earlier inputs re-timed and how.
    double easier = 0.0;
    std::string easierHow;

    bool ranged() const { return hi - lo > 1e-6; }
    bool disconnected() const { return spans.size() > 1; }
    bool operator==(DeepRange const&) const = default;
};

// One measurement of Deep Count.
struct DeepJob {
    size_t index = 0;
    size_t prev = 0;
    int prevShift = 0;
    int variant = 0;    // 0: previous click (of a release: its press) moved, 2: holes, 4: easier approach, 5: re-measure,
                        // 7: a dual's lower player alone, 8: the click left out, 9: its release moved (another hold),
                        // 10: the release before it moved
    // Variants 0 and 10: this click moves along with the other one.
    bool follow = false;
    // First or last timing: the ones between are only measured when this one changes the window.
    bool ends = false;
    // The other input is free and its timing not measured: when it fails, that says nothing about this click.
    bool guess = false;
};

// Easier approach search of one hard click.
struct ApproachMove {
    size_t input = 0;
    int shift = 0;
};
struct ApproachState {
    std::vector<size_t> inputs;
    size_t next = 0;
    std::vector<ApproachMove> keep;
    double base = 0.0;
    double best = 0.0;
    int pending = 0;
    double candidateBest = 0.0;
    int candidateShift = 0;
};

// What a Deep Count job with another input moved found.
struct DeepSample {
    size_t other = 0;
    int shift = 0;
    bool follow = false;   // the click itself moved by `shift` too
    WindowResult result;
};

// Make Hitborders: the run's own path and the bands of where the players can be.
struct Hitborders {
    std::vector<PathPoint> path1;
    std::vector<PathPoint> path2;   // the second player of a dual
    // Player 1's hitbox size from a raw tick on (Real Hitborders grow the hitboxes of the level by it).
    std::vector<std::pair<int, float>> sizes1;
    std::vector<Band> bands;
    // Every place the copies got to, also where they die later (the Frame Gaps style: light red).
    std::vector<Band> reach;

    bool empty() const { return bands.empty(); }
};

// Replay alignments tried when the baseline replay does not reproduce the recorded run.
inline constexpr std::array<int, 5> kAlignmentCandidates = {0, -1, 1, -2, 2};

// Score of an alignment after its baseline replay.
inline constexpr int kAlignmentUntried = -2;
inline constexpr int kAlignmentDied = -1;
inline constexpr int kAlignmentMatched = std::numeric_limits<int>::max();

// How a level is built: as usual, in layout mode for the replay of the hitborders, or without decoration for a count.
enum class LevelLook { Usual, Layout, Bare };

struct Session {
    Stage stage = Stage::Idle;
    int levelID = -1;
    std::string levelKey;   // see levelKeyOf: online ID, or a hash of a local level
    // Hash of the level's objects: an uploaded level keeps its ID when it is edited.
    uint64_t levelHash = 0;

    // GD does not restore its tick counter when it loads a practice checkpoint, it keeps counting.
    std::unordered_map<CheckpointObject*, int> checkpointTicks;
    // What each checkpoint does not restore by itself, the checkpoint being loaded.
    std::unordered_map<CheckpointObject*, CheckpointExtra> checkpointExtras;
    // Macros counted one after another: the files still to count and the name of the one being counted.
    std::deque<std::filesystem::path> macroQueue;
    std::string queuedMacro;
    // Training of one click.
    struct Training {
        bool active = false;
        std::vector<size_t> clicks;   // the clicks trained, in order
        bool oneByOne = false;        // one click after another instead of all in a row
        size_t current = 0;           // one by one: the click trained now, in `clicks`
        size_t index = 0;             // the first click of the current try
        int stopTick = 0;
        int endTick = 0;              // the try ends here, after its last click
        int tries = 0;
        int inside = 0;               // tries with every click inside
        bool lastClean = false;
        bool judged = false;
        bool respawning = false;
        // The button is held at the checkpoint (a release): every try waits until the player holds it too.
        bool holdFirst = false;
        bool waitHold = false;
        bool physicalHeld = false;
    } training;
    CheckpointObject* loadingCheckpoint = nullptr;
    // Placed since the last physics step, and loaded but not settled on yet.
    std::vector<CheckpointObject*> freshCheckpoints;
    CheckpointObject* settlingCheckpoint = nullptr;
    // Keys pressed and recorded presses not given a key yet, matched in order (see notePressedKey).
    std::deque<std::pair<int, std::chrono::steady_clock::time_point>> pressedKeys;
    std::deque<std::pair<size_t, std::chrono::steady_clock::time_point>> keylessPresses;
    // The random salts of the attempt being recorded.
    std::vector<std::pair<int, uint32_t>> recordSeeds;
    // Repeated practice respawns: the tick of the last one, whether its reset runs now, its checkpoint.
    int respawnedTo = 0;
    bool repeatingRespawn = false;
    geode::Ref<CheckpointObject> respawnCheckpoint;
    // What the player really holds after a respawn, if not what the checkpoint says.
    std::array<std::optional<bool>, 2> heldAfterRespawn;
    std::array<bool, 2> wasDashing{};   // at the step before (turnAfterDash)
    std::vector<EnhancedGameObject*> usableObjects;
    bool usableObjectsFound = false;
    int tickOffset = 0;
    bool resettingFromStart = false;

    // Recording is opt-in: the pause menu button "Start Recording" enables it.
    bool recordingEnabled = false;

    // Live Counter (practice mode): the window of every click is simulated shortly after it.
    std::deque<LiveJob> liveJobs;
    std::deque<LiveSnapshot> liveSnapshots;
    std::map<std::pair<int, bool>, bool> liveHeld;
    std::map<std::pair<int, bool>, bool> liveAnchorHeld;
    size_t liveBase = 0;        // index of the first recorded input inside the simulated slice
    size_t liveArrayBase = 0;   // size of the player's own checkpoint list
    CheckpointObject* liveAnchor = nullptr;
    geode::Ref<CheckpointObject> liveRestore;
    size_t liveIndex = 0;
    int liveSavedAttempts = 0;
    bool liveSim = false;
    bool liveRestorePending = false;
    bool liveRestoring = false;
    // The Start Pos you had chosen, while a count or replay uses the one its run began at.
    StartPosObject* userStartPos = nullptr;
    bool startPosSwapped = false;
    bool liveDisabled = false;  // switched off for this level after a failed simulation
    bool liveHasResult = false;
    WindowResult liveResult;

    // Attempt in progress.
    std::vector<InputEvent> recording;
    // Inputs of the current attempt, recorded or not: they explain a death.
    std::vector<InputEvent> attemptInputs;
    std::map<std::pair<int, bool>, bool> recordHeld;
    int recordingDeathTick = -1;
    std::vector<int> recordingHits;
    std::vector<Respawn> recordingRespawns;
    // Noclip run: the current trial is only judged until the next recorded hit.
    int trialHitLimit = std::numeric_limits<int>::max();
    // Hits before this tick happen before the moved click and match the attempt.
    int trialHitFrom = 0;
    // Until this tick a trial must follow the recorded attempt exactly.
    int trialVerifyUntil = std::numeric_limits<int>::min();
    // Practice checkpoints do not always restore the level exactly.
    std::map<int, int> checkpointGoodUntil;
    std::map<int, int> checkpointBadFrom;
    // The current run only checks a checkpoint.
    bool verifyingCheckpoint = false;
    // Correcting the next click after a moved click that died only after it.
    int adaptMode = 0;
    int adaptAfterTick = std::numeric_limits<int>::max();
    // Ship, wave and swing: a death from this raw tick on may be steered around by re-timing the next click.
    int adaptSteerFrom = std::numeric_limits<int>::max();
    bool deathWatch = false;   // the player was alive at the last check (catchMissedDeath)
    int lastProbeDeathTick = 0;
    uintptr_t lastProbeKiller = 0;
    // Trials this count has run already, the key of the current one and how it ended (empty: not known exactly).
    KnownRuns knownRuns;
    KnownRuns::Key trialKey;
    MergeState merge;
    std::optional<RunOutcome> trialEnded;
    uint64_t trialPath = 0;   // hash of the way the players took after the first moved input
    int deathIgnoreUntilTick = 0;
    // After every moved input of a trial.
    int trialConvergeAfter = std::numeric_limits<int>::max();
    int trialConvergedSince = -1;
    // The current trial survived only by coming back near the baseline path, an approximation.
    bool trialNear = false;
    // Which player died in a failed trial of (input, shift): true for player 2.
    std::map<std::pair<size_t, int>, bool> trialDeathP2;
    bool lastDeathP2 = false;
    // Deep Count, duals: the player that cannot die while the other one is measured alone.
    int immunePlayer = 0;
    std::vector<char> otherMarker;
    // Deep Count ran on these results.
    bool deepCounted = false;
    // Make Hitborders is running.
    bool borderMode = false;
    Hitborders borders;
    // The replay of the hitborders.
    bool borderReplay = false;
    bool borderReplayRan = false;

    // The mod leaves the level and opens it again in another look (reopenLevel).
    LevelLook levelLook = LevelLook::Usual;   // of the open level
    LevelLook nextLook = LevelLook::Usual;
    enum class Reopening { No, Leaving, Opened };
    Reopening reopening = Reopening::No;
    std::function<void(PlayLayer*)> afterReopen;
    // What to show once the usual level is back after a count.
    std::function<void()> showWhenBack;
    // Practice mode and the Start Pos the player had before the count.
    bool practiceBefore = false;
    float startBefore = -1.f;
    // The replay did not follow the attempt without the decoration: these counts keep the usual level.
    bool countInUsual = false;
    // The trail behind the players while the hitborders are shown.
    int trailTick = -1;

    // Baseline replay: its own trace, the first raw tick where it left the recorded attempt.
    std::vector<TraceState> baselineTrace;
    int baselineDivergeTick = -1;
    int baselineRejoined = 0;
    size_t slippedInputs = 0;         // inputs right after which the replay was off (noteSlip)
    size_t lastSlipCursor = 0;
    std::array<int, kAlignmentCandidates.size()> alignmentScores{};
    bool baselineFinal = false;       // the best alignment was chosen, accept it
    int baselineMismatchTick = -1;    // accepted baseline left the recording here
    // The failed baseline replay that followed the attempt the longest: what the error message describes.
    struct BaselineFailure {
        int reach = -1;       // raw tick where it left the attempt (or died)
        int deathTick = -1;
        int offset = 0;
        size_t cursor = 0;    // inputs replayed
        std::string killer;
    } bestFailure;
    std::string baselineKiller;   // what the game killed the replay with, also right after a reset

    // Why the last count of a level stopped: the menu shows it until the next one.
    struct CountFailure {
        std::string levelKey;
        std::string where;     // "Count stopped at click 12 of 90"
        std::string tip;       // what to do, in one line
        std::string reason;
        std::string details;
    } lastFailure;
    std::string failureTip;

    // Finished attempts of the current level.
    RunRecord previousRun;
    RunRecord previousCompletion;
    // The attempt of this level that got furthest (Always record).
    RunRecord bestRun;
    // A stopped count this one goes on with (see resumeCount).
    struct CountProgress {
        int index = -1;
        std::vector<WindowResult> windows;
        std::vector<char> earlyAtPress;
        std::vector<char> dependent;
        std::string signature;
    };
    std::optional<CountProgress> resume;

    // Analysis / replay of one run.
    RunRecord source;
    ProbePlanner planner;
    Trial activeTrial;
    std::vector<InputEvent> currentTrial;
    std::vector<CheckpointInfo> checkpoints;
    size_t replayCursor = 0;
    int lastInjectedTick = -1;
    int lastCheckpointTick = 0;
    int trialEndTick = 0;
    int trialsFinished = 0;
    // Runs that re-time later clicks of a trial; they do not count as trials.
    int correctionRuns = 0;
    int baseOffset = 0;
    int stepTicks = 2;       // shift granularity of the current measurement
    bool precise = false;    // windows are measured in fractions of a frame

    // Measurement units per raw tick, more for fractions of a frame.
    int units = 1;

    // Click Between Frames recording.
    int cbfAccTick = std::numeric_limits<int>::min();
    float cbfAcc1 = 0.f;
    float cbfAcc2 = 0.f;
    std::vector<std::pair<size_t, double>> cbfPending;
    // Player 1 and 2: the game moves them in this step right now, from its commands to its collisions. Any other update
    // is not part of the run: a trajectory hack moves the player hundreds of times per frame to draw its line.
    std::array<bool, 2> stepOpen{};

    // Live Counter, trajectory mode.
    std::deque<TrajSnapshot> trajSnapshots;
    std::vector<geode::Ref<PlayerObject>> trajPool;
    geode::Ref<PlayerObject> trajSim;
    std::vector<std::unique_ptr<LiveMeasure>> liveMeasures;
    // While a copy simulates one step: the real flags of the orbs and pads it touched.
    std::map<EnhancedGameObject*, ActivationFlags> simSavedFlags;
    std::map<EnhancedGameObject*, ActivationFlags>* simRunFlags = nullptr;
    std::vector<size_t> liveStartQueue;
    std::array<std::vector<LiveState>, 2> liveStates;
    bool trajSimulating = false;
    bool trajDead = false;
    // A teleport or a spider jump moved the copy in its last step.
    bool trajJumped = false;
    float simStepDt = 0.25f;   // player update delta of one physics step

    // Started on the end screen: runs once the level restarted.
    std::function<void()> afterRestart;
    // The normal count goes on with Deep Count (Deep Count without a count, Recount of a deep run).
    bool deepAfterCount = false;
    // The next count starts in a moment: the counting screen stays until then.
    bool nextCountQueued = false;
    // Recount of a saved run: the new count replaces that file, under its name.
    std::optional<std::filesystem::path> recountPath;
    std::string recountName;
    // A reset the analysis asked for.
    enum class PendingReset { None, Level, FromStart };
    PendingReset pendingReset = PendingReset::None;

    // Click Between Frames replay: state of the step that was split by the mod.
    bool cbfMidStep = false;
    bool cbfSplitP1 = false;
    bool cbfSplitP2 = false;
    int cbfSplitTick = std::numeric_limits<int>::min();
    float cbfRotDelta = 0.f;
    cocos2d::CCPoint cbfP1Pos;
    cocos2d::CCPoint cbfP2Pos;

    // State of the players per raw tick of the attempt being recorded and of the run being counted.
    std::vector<TraceState> trace;
    std::vector<StepDt> stepDts;     // recording: player step lengths (see StepDt)
    std::vector<TraceState> sourceTrace;

    size_t alignmentIndex = 0;
    bool injecting = false;
    bool startFromBeginning = false;
    bool replayDiedAtEnd = false;
    bool baselineRetry = false;
    // Layout mode: while counting, decoration is hidden and visual-only triggers do not fire.
    std::vector<std::pair<geode::Ref<GameObject>, bool>> layoutHidden;
    bool layoutActive = false;
    bool layoutOff = false;
    int layoutLeftAt = -1;   // where the replay without decoration left the attempt
    bool wasPracticeMode = false;

    // The attempt, jump and click counters from before a count or a replay.
    struct PlayerStats {
        int attempts = 0;
        int jumps = 0;
        int clicks = 0;
        double attemptTime = 0.0;
        geode::SeedValueRSV levelAttempts;
        geode::SeedValueRSV levelJumps;
        geode::SeedValueRSV levelClicks;
        geode::SeedValueRSV levelAttemptTime;
        int totalJumps = 0;
        int totalAttempts = 0;
        bool testMode = false;
    };
    std::optional<PlayerStats> frozenStats;
    ProbeOutcome pendingOutcome = ProbeOutcome::None;

    // Results and what is currently shown.
    std::vector<WindowResult> windows;
    bool hasResults = false;
    std::string resultsKey;    // level the results belong to (levelKeyOf)
    bool resultsSaved = false; // the shown results are already in a saved run file
    std::filesystem::path resultsPath; // that file
    size_t displayCursor = 0;
    std::array<int, kBucketCount> visibleCounts{};
    // Strong references: a label of a level that is gone stays safe to touch.
    std::array<geode::Ref<cocos2d::CCLabelBMFont>, kBucketCount> countLabels{};
    std::array<geode::Ref<cocos2d::CCLabelBMFont>, kBucketCount> bucketTextLabels{};
    geode::Ref<cocos2d::CCLabelBMFont> msLabel;
    geode::Ref<cocos2d::CCLabelBMFont> hzLabel;
    geode::Ref<cocos2d::CCLabelBMFont> progressLabel;
    geode::Ref<cocos2d::CCLabelBMFont> lstarLabel;
    geode::Ref<cocos2d::CCLabelBMFont> linkedLabel;
    bool linkedShown = false;
    bool replayBeaten = false;      // the replay reached the end: the counter stays for the level-complete animation
    bool hudPrecise = false;        // bucket scheme of the counter (ranges or whole frames)
    // Inputs at or before this raw tick were passed before the current respawn.
    int displaySilentUntil = std::numeric_limits<int>::min();
    // Window of the last click shown (ms) and L* (sigma/s) up to it.
    double lastShownMs = 0.0;
    double lastShownLStar = 0.0;
    // Boxes of the rings and texts already placed.
    std::vector<cocos2d::CCRect> markerBoxes;

    // Per input of the results: swift level (see swiftLevels) and L* after it.
    std::vector<int> sourceSwift;
    std::vector<double> lstar;      // NaN for inputs that are not counted
    double lstarTotal = 0.0;
    double nervesTotal = 0.0;       // L* w/ Nerves of the whole run
    int lstarGeneration = 0;
    bool lstarReady = false;
    // The baseline replay of the results left the recorded attempt here.
    int resultsMismatchTick = -1;
    std::string resultsName;        // name of the loaded saved run, if any
    int resultsEdited = 0;          // see SavedRun::edited
    std::vector<PathPoint> resultsPath1;   // see SavedRun::path1
    std::vector<PathPoint> resultsPath2;
    std::string resultsVersion;     // mod version that counted the results, empty: before 0.3.0
    // "~" per input: a shift of the previous click only survived when this one was re-timed.
    std::vector<char> dependent;
    std::vector<char> edgeUncertain;   // per input: marked "?" in a Deep Count before 1.2.0
    std::vector<char> antiCbf;         // per input: works only exactly on a frame ("*")
    // Baseline replay, per input: the press set off a trigger at once (1), and the check of it was made (2).
    std::vector<char> reacts;
    // The count waits while a click is tried between frames.
    struct CbfCheck {
        size_t index = 0;
        ProbePlanner planner;
        int units = 1;
        int stepTicks = 2;
    };
    std::optional<CbfCheck> cbfCheck;
    // The last press of the run: measured with the hold that suits it best.
    struct HoldRun {
        size_t press = 0;
        size_t release = 0;
        HoldSearch search;
        std::map<HoldSearch::Try, bool> deathP2;   // the tries that died: player 2 did
    };
    std::optional<HoldRun> hold;
    std::vector<DeepRange> deep;    // Deep Count per input

    // Deep Count in progress: windows of the normal count, the jobs and what they found.
    bool deepMode = false;
    std::vector<WindowResult> deepBase;
    std::vector<DeepJob> deepJobs;
    size_t deepJobsTotal = 0;
    bool deepJobActive = false;
    DeepJob deepCurrent;
    std::vector<std::vector<DeepSample>> deepSamples;      // per input
    std::vector<std::optional<WindowResult>> deepHoles;    // per input
    std::map<size_t, ApproachState> approach;              // easier approach search per hard click
    // Deep Count: the window of each click measured again with the deeper and wider corrections.
    std::vector<std::optional<WindowResult>> deepRebase;
    // Deep Count: inputs the run survives without (see leftOutWith).
    std::vector<char> unneeded;
    bool strictTrials = false;   // no "Back on path"
    // Inputs a trial starts from.
    std::vector<InputEvent> trialBase;
    // Earliest raw tick any input of the current trial was moved from or to.
    int trialEarliestMove = 0;
    // Input re-timed by the correction attempts of the current trial.
    size_t adaptNext = std::string::npos;
    // Per recorded input: made in a free-flight mode.
    std::vector<char> freeFlight;
    // Correction chain of the current trial and the trials it has used.
    CorrectionChain adaptChain;
    CorrectionStage adaptStage = CorrectionStage::Known;
    AdaptLevel adaptRoot;        // how the first search starts
    size_t adaptKnown = 0;       // next one of savedBy
    int adaptTrials = 0;         // of the current stage
    WideSearch wideSearch;
    WindowFinder fineSearch;
    // Per input: the corrections that saved it at another shift.
    std::map<size_t, std::vector<CorrectionChain>> savedBy;
    // Click after the last re-timed one: a death after it goes one level deeper.
    size_t adaptAfterIndex = std::string::npos;
    // Counting skips the drawing work of the level while trials keep matching the baseline.
    bool skipVisuals = false;
    int skipVisualsRejections = 0;
    // The running checkpoint check finds out if skipping it is why checkpoints fail.
    bool checkingVisuals = false;
    // Area triggers move only the blocks that can come near the player (AreaBlocks.cpp).
    bool areasRead = false;
    bool nearBlocksOnly = false;
    bool blocksLeftOut = false;    // since the last rejected checkpoint
    bool checkingBlocks = false;   // the running checkpoint check moves all blocks, to find out if that is why they fail
    // Game time added inside one drawn frame, after its first part.
    bool extraChunk = false;
    // The setting "path-tolerance" as the trials use it.
    float nearPath = 0.f;

    // Replay corrections: a run of consecutive real corrections means the replay really went elsewhere.
    int fixRun = 0;
    int fixRunLastTick = -100;
    bool fixesGaveUp = false;
    float fixLargest = 0.f;
    // Practice recording: after a respawn the held buttons are compared with the game once.
    bool syncHeldAfterRespawn = false;

    // Live Counter simulates with its own slice of the recording.
    struct LiveStash {
        RunRecord source;
        int units = 1;
        int stepTicks = 2;
        bool precise = false;
        bool hasResults = false;
        int baseOffset = 0;
        size_t alignmentIndex = 0;
    };
    std::optional<LiveStash> liveStash;

    // Audio muting while counting.
    bool audioMuted = false;
    float savedMusicVolume = 1.f;
    float savedSfxVolume = 1.f;

    static Session& get() {
        static Session value;
        return value;
    }

    bool isAnalyzing() const {
        return stage == Stage::BaselineReplay || stage == Stage::Probing;
    }

    // Trials run behind the counting screen: what only draws or plays sound is skipped.
    bool runsUnseen() const {
        return skipVisuals && isAnalyzing() && !liveSim;
    }

    // Training: the bot runs up to the click sped up, behind the counting screen.
    bool trainingFastForward() const {
        return training.active && stage == Stage::Replay;
    }

    // Real input is blocked and replaced by the recorded one.
    // GD pauses or resumes the level: it lets go of the players' buttons then.
    bool pausing = false;

    bool drivesInput() const {
        return isAnalyzing() || stage == Stage::Replay;
    }

    // The planner of the count itself.
    ProbePlanner const& countPlanner() const { return cbfCheck ? cbfCheck->planner : planner; }

    int activeOffset() const {
        return baseOffset + kAlignmentCandidates[std::min(alignmentIndex, kAlignmentCandidates.size() - 1)];
    }

    void resetProbeState() {
        cbfCheck.reset();
        nextCountQueued = false;
        currentTrial.clear();
        checkpoints.clear();
        replayCursor = 0;
        lastInjectedTick = -1;
        lastCheckpointTick = 0;
        trialEndTick = 0;
        trialHitLimit = std::numeric_limits<int>::max();
        trialHitFrom = 0;
        trialVerifyUntil = std::numeric_limits<int>::min();
        checkpointGoodUntil.clear();
        checkpointBadFrom.clear();
        verifyingCheckpoint = false;
        adaptMode = 0;
        adaptAfterTick = std::numeric_limits<int>::max();
        adaptSteerFrom = std::numeric_limits<int>::max();
        adaptChain.clear();
        adaptTrials = 0;
        savedBy.clear();
        adaptAfterIndex = std::string::npos;
        skipVisuals = false;
        skipVisualsRejections = 0;
        checkingVisuals = false;
        areasRead = false;
        nearBlocksOnly = false;
        blocksLeftOut = false;
        checkingBlocks = false;
        lastProbeDeathTick = 0;
        knownRuns.clear();
        merge = {};
        trialEnded.reset();
        trialConvergeAfter = std::numeric_limits<int>::max();
        trialConvergedSince = -1;
        baselineTrace.clear();
        baselineDivergeTick = -1;
        alignmentScores.fill(kAlignmentUntried);
        baselineFinal = false;
        baselineMismatchTick = -1;
        bestFailure = {};
        baselineKiller.clear();
        trialsFinished = 0;
        correctionRuns = 0;
        alignmentIndex = 0;
        injecting = false;
        startFromBeginning = false;
        replayDiedAtEnd = false;
        baselineRetry = false;
        pendingReset = PendingReset::None;
        pendingOutcome = ProbeOutcome::None;
    }

    // Puts the player copies of the snapshots after `tick` back into the pool.
    void dropTrajSnapshotsAfter(int tick) {
        while (!trajSnapshots.empty() && trajSnapshots.back().tick > tick) {
            if (trajSnapshots.back().p1) trajPool.push_back(trajSnapshots.back().p1);
            if (trajSnapshots.back().p2) trajPool.push_back(trajSnapshots.back().p2);
            trajSnapshots.pop_back();
        }
    }

    void resetTrajectory() {
        liveMeasures.clear();
        liveStartQueue.clear();
        for (auto& ring : liveStates) ring.clear();
        trajSnapshots.clear();
        trajPool.clear();
        trajSim = nullptr;
        trajSimulating = false;
        trajDead = false;
    }

    void resetCbfStep() {
        cbfAccTick = std::numeric_limits<int>::min();
        cbfAcc1 = 0.f;
        cbfAcc2 = 0.f;
        stepOpen = {};
        cbfPending.clear();
        cbfMidStep = false;
        cbfSplitP1 = false;
        cbfSplitP2 = false;
        cbfSplitTick = std::numeric_limits<int>::min();
    }

    void resetLive() {
        liveJobs.clear();
        liveSnapshots.clear();
        liveHeld.clear();
        liveAnchorHeld.clear();
        liveAnchor = nullptr;
        liveRestore = nullptr;
        liveSim = false;
        liveRestorePending = false;
        liveRestoring = false;
        liveDisabled = false;
        liveHasResult = false;
    }

    void resetDisplay() {
        displayCursor = 0;
        visibleCounts.fill(0);
        lastShownMs = 0.0;
        lastShownLStar = 0.0;
        markerBoxes.clear();
    }

    void resetHudPointers() {
        for (auto& label : countLabels) label = nullptr;
        for (auto& label : bucketTextLabels) label = nullptr;
        msLabel = nullptr;
        hzLabel = nullptr;
        progressLabel = nullptr;
        lstarLabel = nullptr;
        linkedLabel = nullptr;
        linkedShown = false;
        resetDisplay();
    }

    size_t betweenStepInputs() const {
        size_t count = 0;
        for (auto const& event : source.events) count += event.betweenSteps ? 1 : 0;
        return count;
    }
};

} // namespace tc
