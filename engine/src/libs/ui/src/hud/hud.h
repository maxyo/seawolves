// The in-game HUD: state channels of the game become the props of the HUD elements that
// hud-layout.json of the pack places in a scene, and component events become engine input.
// See README.md in ../screens ("The HUD") for how to port a scene.
#pragma once

#include "../screens/screen.h"
#include "../text_utf8.h"
#include "storm_ui/hud_command.h"
#include "storm_ui/hud_state.h"
#include "storm_ui/script_screens.h"

#include <cstdint>
#include <algorithm>
#include <bitset>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace storm::ui
{
struct ComponentSpec;
}

namespace storm::ui::hud
{

// A message shown again while its toast is still up: one toast, "text ×N". Shared by the
// HUD's event log and the runtime's toast stack (every game log line comes through these).
inline std::string RepeatedText(const std::string &text, int count)
{
    return count > 1 ? text + " \u00D7" + std::to_string(count) : text;
}

// How long a toast or event line stays. A repeat («×N») starts it again; a finger on it stops it.
inline double ToastSeconds(const std::string &text)
{
    const size_t characters = Rml::StringUtilities::LengthUTF8(text);
    return std::clamp(2.5 + 0.06 * static_cast<double>(characters), 3.0, 7.0);
}

// A picture's rectangle as ui-game-image takes it: "left,top,right,bottom", each the shortest that reads back.
std::string PictureUv(const Picture &picture);

using screens::Event;

// --- states: the channels (storm_ui/hud_state.h) as the scenes read them ----------------

struct States
{
    Gameplay gameplay;
    Combat combat;
    Vitals vitals;
    GameNotes game_notes;
    GameTask game_task;
    std::string world_info;     // channel "worldInfo": lines of the location text
    std::string context_action; // channel "contextAction": the script's quick action, "" = none
    Door door;                  // channel "reloadPlace": the door the hero stands at
    LandCommands land_commands;
    Ship ship;
    SeaOrders sea_orders;
    SeaQuick sea_quick;
    WorldMap world_map;
    Presentation presentation;
    Spyglass spyglass;
};

// --- view -----------------------------------------------------------------------------

// What a scene shows. `elements` holds the live props of the layout elements by id; an
// element of the layout scene that is left out is not mounted at all.
struct View
{
    std::string layout; // scene of hud-layout.json
    Json elements = Json::object();
    std::vector<std::string> dimmed; // elements drawn subdued (under an open wheel)
    std::string sheet;               // pack part over the scene ("s-hud-sheet"), "" = none
    Json sheet_props = Json::object();
    bool modal = false;                  // the sheet takes every touch and the back key
    bool back = false;                   // the scene takes the back key without a sheet (the raised spyglass)
    bool log = false;                    // event lines are shown now (Hud::LogLines in the `log` element)
    std::string overlay;                 // pack part over the scene and under the sheet, takes no touches
    Json overlay_props = Json::object(); // (the spyglass target card, laid by the Hud over any scene)
    bool operator==(const View &) const = default;
};

// Connects element ids of the view to what happens on their events (Scene::Build).
class Input
{
  public:
    using Handler = std::function<void(const Event &)>;
    // An empty verb takes every verb of the element.
    void On(const std::string &id, const std::string &verb, Handler handler);
    // Expected and needs no action. An event that is neither bound nor ignored is an error.
    void Ignore(const std::string &id, const std::string &verb);

  private:
    friend class Hud;
    std::unordered_map<std::string, Handler> handlers_;
};

// The state channels by the index of their type in HudState.
using Channels = std::bitset<std::variant_size_v<HudState>>;

// The props that changed in a view already shown: element id and prop.
using Patches = std::set<std::pair<std::string, std::string>>;

class Hud;

// A picker of the HUD (the sea ammunition fan, the abilities): a button that, tapped, lays its options
// out as ordinary HUD buttons in the layout's slots <button>-1…N (hud-layout.json), beside it. The
// slots take the place of the buttons under them (their "replaces"): the scene leaves those out
// while Open(). The button again, a pick, Back or the pack's time pickerFoldMs untouched fold it. An option without a
// pick is not tappable: greyed by its props ("disabled") when it cannot be used, its tap (or the press
// behaviour's "refused") does nothing.
class Fan
{
  public:
    struct Option
    {
        Json props;                 // the c-hud-button props of the slot (icon, label, badge, fill, disabled)
        std::function<void()> pick; // empty: not tappable now
    };
    Fan(Hud &hud, std::string button) : hud_(hud), button_(std::move(button))
    {
    }
    // The button (`props`, the open look added) and, while open, the options in its slots. Without
    // options the button stays and opens nothing. `opened` runs when a tap opens it (a scene folds
    // its other picker there).
    void Build(Json props, const std::vector<Option> &options, View &view, Input &input,
               const std::function<void()> &opened = {});
    bool Open() const
    {
        return open_;
    }
    void Close()
    {
        open_ = false;
    }
    // The back key: folds an open picker (true), else leaves the key to the scene.
    bool Back();
    // Folds the picker once its time is up (a rebuild); lowers `next` to the seconds until then.
    void Expire(double now, double &next);

  private:
    Hud &hud_;
    std::string button_;
    bool open_ = false;
    double until_ = 0.0;
};

struct LayoutElement;

// One ported gameplay zone (land, sea, world map). The instance lives while the gameplay
// mode stays in its zone, so members hold local state (an open wheel, a held stick).
class Scene
{
  public:
    virtual ~Scene() = default;
    // Called for every state change while the HUD is visible and after Hud::Rebuild().
    virtual void Build(const States &states, View &view, Input &input) = 0;
    // Nothing but the states of `moved` changed since the last Build or Follow: true when the scene shows them by
    // changing props of `view` (the view shown), each named in `patches`; false when it must be built.
    virtual bool Follow(const States &, const Channels & /*moved*/, View & /*view*/, Patches & /*patches*/)
    {
        return false;
    }
    // The states changed while the HUD cannot be seen (a menu, loading, a cutscene).
    virtual void Hidden(const States &)
    {
    }
    // Timed work (heartbeats); returns the seconds until it must be called again.
    virtual double Tick(const States &, double /*now*/)
    {
        return 3600.0;
    }
    // The current view is on the screen (coverage acknowledgements): called after a drawn frame and after a state
    // change that needed none. `placed`: an element can be elsewhere than at the last call.
    virtual void Drawn(const States &, bool /*placed*/)
    {
    }
    // Every held control was let go (the platform cancelled input).
    virtual void Released(const States &)
    {
    }
    // The player cannot act any more (the game lost the screen): give up what the HUD owns.
    virtual void Suspended(const States &)
    {
    }
    // The engine reports no gameplay mode ("unknown") while something of this scene is
    // still open (the land menu blocks gameplay): true keeps the scene until it closes.
    virtual bool Holds(const States &) const
    {
        return false;
    }
    // The back key; true when the scene used it (an open sheet).
    virtual bool Back(const States &)
    {
        return false;
    }
};

struct SceneEntry
{
    const char *name;
    std::span<const char *const> modes; // gameplay modes it draws
    std::unique_ptr<Scene> (*create)(Hud &);
    // The engine's name for this HUD in "hudowner:<name>", declared at startup and after
    // a long gap between UI ticks so the engine knows which presenters are available.
    const char *presents = nullptr;
    // Or, without `create`, the capability of the scene's script (Hud::SetScriptScenes), "hud_world_map": a game whose
    // scripts give none has only the game-menu button in these modes.
    const char *script = nullptr;
};
// The HUD scenes by gameplay mode (hud.cpp).
std::span<const SceneEntry> Scenes();

// Where a part of a mounted HUD element is on the screen, in physical pixels.
struct Placement
{
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f; // the box
    float layer_x = 0.0f, layer_y = 0.0f;                  // the origin of the HUD layer (the safe area)
    float screen_width = 0.0f, screen_height = 0.0f;
    float density = 1.0f;                          // pixels per dp
    float layer_width = 0.0f, layer_height = 0.0f; // the size of the HUD layer (the safe area)
};

// What the HUD needs from the host; unit tests give it a fake.
class Mount
{
  public:
    virtual ~Mount() = default;
    // The box of the mounted element `id`, or of the part inside it that `selector` names,
    // as the last frame laid it out. False while it is not on the screen.
    virtual bool Measure(const std::string &id, const std::string &selector, Placement &out) const = 0;
    // Mounts the layout scene with these element props, patching what is already there.
    // False when the pack cannot draw it (unknown scene or element); the reason is reported.
    virtual bool ShowHud(const View &view) = 0;
    // The props `patches` names of the view shown last have the values of `view` now.
    virtual void PatchHud(const View &view, const Patches &patches) = 0;
    virtual void HideHud() = 0;
    virtual void Send(const Action &action) = 0;
    // The game language of the HUD ("russian"): tr() in templates and Text() follow it.
    virtual void SetLanguage(const std::string &game_language) = 0;
    virtual std::string Text(const std::string &key) = 0;
    virtual void Log(const std::string &line) = 0;
    virtual void Error(const std::string &line) = 0;
    virtual double Now() const = 0;
    // A game interface is mounted over the game: the HUD stays out of the way.
    virtual bool InterfaceActive() const = 0;
    // A screen is mounted (a game interface, the dialogue panel), shown or held under a
    // full-screen video: what the player can still reach.
    virtual bool ScreenMounted() const = 0;
    // A notice for the player that survives the change of screen (the danger toast).
    virtual void Alert(const std::string &text) = 0;
    // «Под левую руку»: the layout is mounted mirrored (scenes that reason about which side an element is on
    // measure in the design's own orientation and mirror their result). Hosts without the option: never.
    virtual bool Mirrored() const
    {
        return false;
    }
    // The tap being handled is answered in the game's own picture (the sea radar's scale), not in the UI's frames:
    // the host's flicker check says so instead of timing the UI's next change as its answer. Hosts without it: nothing.
    virtual void AnsweredByGame()
    {
    }
    // The spec of the pack component `tag` (a script scene's props are converted by it); nullptr when the pack has
    // none.
    virtual const ComponentSpec *PackComponent(const std::string &tag) const = 0;
    // The element `element` of layout scene `layout` (its `replaces`), nullptr when there is none.
    virtual const LayoutElement *HudElement(const std::string &layout, const std::string &element) const = 0;
    // A time of the pack's design tokens (pack.json "settings": "…Ms" in milliseconds, the others in seconds) in
    // seconds; throws for one it lacks.
    virtual double Seconds(const std::string &token) const = 0;
};

// Where a script scene puts a reading (script_states.cpp): `readings` names one or more ("worldMap.course"), `as`
// their formats, one each ("degrees"); several go into `fill` ("{1} · {2}"). The runtime resolves it whenever the
// state changes, without the script.
struct ReadingRef
{
    std::vector<std::string> readings, as;
    std::string fill;
    // From the view's words, separated by spaces; throws unless there is one format per reading.
    ReadingRef(const std::string &names, const std::string &formats, std::string fill_text);
    // The engine gives every reading of it now.
    bool Known(const States &states, Hud &hud) const;
    // Its value as the view takes it; throws for an unknown reading or format, or one the engine does not give.
    Json Resolve(const States &states, Hud &hud) const;
};
// The combat state is of the gameplay the HUD shows (its revision and mode): its actions may be sent.
bool CombatCurrent(const States &states);
// The state of HUD channel `channel` as a scene script reads it (UiState), without its readings; throws for a channel
// that is not given to scripts. What the engine should have given and did not is reported through `hud`.
Json ScriptState(const std::string &channel, const States &states, Hud &hud);
// The states whose readings move all the time, without them and without what no script reads: while two of a kind are
// equal, ScriptState gives the same for both.
struct Steady
{
    std::optional<Combat> combat;
    std::optional<Vitals> vitals;
    std::optional<Ship> ship;
    std::optional<WorldMap> world_map;
};
// Puts the state of now into `steady`; true when it was there already. Nothing for a channel Steady does not hold.
std::optional<bool> KeepSteady(size_t channel, const States &states, Steady &steady);
// A HUD scene written in script: its build, taps, the runtime's readings, controls and prediction (script_scene.cpp).
std::unique_ptr<Scene> CreateScriptScene(Hud &hud, const ScriptScreen &screen, ScriptPort &port);

using screens::SubjectRequest;

class Hud
{
  public:
    // `scenes`: the ported scenes; unit tests give their own.
    explicit Hud(Mount &mount, std::span<const SceneEntry> scenes = Scenes());
    ~Hud();

    // --- for consumers ---
    States &Edit()
    {
        changed_ = true;
        return states_;
    }
    // The new state of one channel (states.cpp).
    void Set(const HudState &state);
    // The components of the shown scene could not draw its view (`what`: the first error): the scene is off, as one
    // that threw (Disable).
    void DrawFailed(const std::string &what);
    // A fixture of a channel does not have its shape: logged once per distinct text, shown in debug hosts.
    void Reject(const std::string &channel, const std::string &why);

    // --- for scenes ---
    const States &Current() const
    {
        return states_;
    }
    // A command for the engine (storm_ui/hud_command.h). A `slot` marks a latest-value input (a stick position, a
    // geometry): only the newest one of a slot matters.
    void Send(Command command, const std::string &slot = {});
    // The tap being handled is answered in the game's picture (Mount::AnsweredByGame).
    void AnsweredByGame()
    {
        mount_.AnsweredByGame();
    }
    // A command the engine answers (a menu step, a map command, the sails: their `request`), numbered in the
    // router's request ledger and sent. The scene holds what the tap shows while Answered() is Waiting or Applied.
    template <class T> uint64_t Request(T command);
    RequestLedger::Status Answered(uint64_t request) const
    {
        return router_ ? router_->Requests().Of(request) : RequestLedger::Status::None;
    }
    // From a tap of the scene's open menu: the game opens a dialogue for it a moment after the menu closes (its scripts
    // may delay it), so the view stays until the dialogue's panel, instead of the HUD between the two.
    void AwaitDialogue(bool awaited)
    {
        leads_to_dialogue_ = awaited;
    }
    void Rebuild()
    {
        changed_ = true;
    }
    // «Под левую руку»: the layout is mounted mirrored (Mount::Mirrored).
    bool Mirrored() const
    {
        return mount_.Mirrored();
    }
    double Now() const
    {
        return mount_.Now();
    }
    bool Measure(const std::string &id, const std::string &selector, Placement &out) const
    {
        return mount_.Measure(id, selector, out);
    }
    // Logged once per distinct text.
    void Log(const std::string &line)
    {
        if (reported_.insert(line).second)
            mount_.Log(line);
    }
    // A string of the pack's table in the game language of the gameplay state. Every text
    // of the HUD that the game does not send comes from here.
    std::string Text(const std::string &key)
    {
        return mount_.Text(key);
    }
    // Reported once per distinct text.
    void Error(const std::string &line);
    // Event lines shown top-centre by the scene's `log` element; newest first.
    Json LogLines() const;

    // A tap on a party portrait or a squadron ship opens a game screen on that subject: the scene sends the opening
    // shortcut and passes the subject to that screen (Router::Pass), which takes it once (UiTake); one nobody takes
    // lapses after kSubjectSeconds (the game may refuse to open the screen).
    static constexpr double kSubjectSeconds = 5.0;
    void RequestSubject(const SubjectRequest &request);
    // The router the subjects go to (Router::AttachHud).
    void AttachRouter(screens::Router *router)
    {
        router_ = router;
    }
    screens::Router *Router() const
    {
        return router_;
    }
    // The HUD scenes of the scripts attached to the game's program (interface "hud" of scripts.json) and the VM that
    // runs them; a new program replaces them, and the scene of one gone ends as on a mode change.
    void SetScriptScenes(std::vector<ScriptScreen> scenes, ScriptPort *port);
    // The pack component of element `element` of layout scene `layout`; nullptr when there is no such element.
    const ComponentSpec *Component(const std::string &layout, const std::string &element) const;
    const ComponentSpec *Part(const std::string &tag) const
    {
        return mount_.PackComponent(tag);
    }
    const LayoutElement *Element(const std::string &layout, const std::string &element) const
    {
        return mount_.HudElement(layout, element);
    }
    double Seconds(const std::string &token) const
    {
        return mount_.Seconds(token);
    }

    // A scene sent what leads into a scene change (a fast-travel place chosen): the HUD stays
    // hidden from now until the game reports the transition (gameplay blocked "transition" or
    // "loading": its fader is up), so nothing of the HUD shows between the closing panel and the
    // fader. A change that does not come within kTransitionWait is logged and the HUD comes back.
    static constexpr double kTransitionWait = 1.5;
    void ExpectTransition(const std::string &what);
    void ExpectLandTransition(const std::string &what, const LandCommands &commands, const std::string &id);

    // --- for the host ---
    // The event lines are out for a moment: a sheet is open over the scene, or the scene is just coming back.
    bool LogComing() const;
    // An event line for the top-centre log; false while no scene shows one. `target`: where a
    // tap on it leads (Host::GameMessage), "" = nowhere; `picture`: the game's own, in place of the tone's icon.
    bool Notice(const std::string &text, const std::string &tone, const std::string &target = {},
                const Picture &picture = {});
    // False when the event belongs to nothing bound.
    bool OnEvent(const Event &event);
    // Applies pending state changes and timed work; returns seconds until the next call.
    double Tick();
    // The view is on the screen; `placed` as in Scene::Drawn.
    void Drawn(bool placed);
    // Every pointer was released by the platform.
    void Released();
    bool Back();
    bool Visible() const
    {
        return visible_;
    }
    // What is shown is only the game-menu button (layout "menu"): no scene draws this mode.
    bool MenuOnly() const
    {
        return visible_ && menu_only_;
    }
    // The game is in front and running (presentation "live").
    bool GameLive() const
    {
        return states_.presentation.known && states_.presentation.live;
    }
    // The player can act: touches on HUD elements belong to the HUD.
    bool Interactive() const
    {
        return visible_ && states_.presentation.live;
    }
    const View &Shown() const
    {
        return view_;
    }
    // The game is in a gameplay mode, or its scene holds through an "unknown" one (an open
    // sheet that blocks gameplay): from the states as they are now, not the last refresh.
    bool InGameplay() const
    {
        return states_.gameplay.mode != "unknown" || (scene_ && scene_->Holds(states_));
    }

  private:
    struct Line
    {
        std::string text, tone;
        double until = 0.0;
        std::string base; // the message itself; `text` adds the repeat count
        int count = 1;
        unsigned key = 0;      // the line's own element in the log (its row key)
        double leaving = -1.0; // when it started to animate out (-1 = shown); removed time.toastLeave later
        double held = -1.0;    // the seconds it had left when a finger stopped it (-1 = running)
        std::string target;    // where a tap on it leads, "" = nowhere
        Picture picture;       // the game's own, no texture = none
    };
    bool MenuClosing();
    bool Returning();
    void Refresh();
    // The states that moved go into the view shown when nothing else changed; false: Refresh is needed.
    bool Follow();
    void Conceal();
    bool ShowTip(const Presentation &shown);
    // The exception boundary of HUD component code: a scene's calls and handlers, the
    // spyglass overlay. Runs `call`; a throw is reported by Disable and false returned.
    template <class Call> bool Guarded(const std::string &component, const char *where, Call &&call);
    // A HUD component threw: an error line naming it, the call and the exception (shown as a toast in
    // debug builds only: Config::show_errors), and the component is off until the game mode changes
    // (a scene: its modes show the game-menu button meanwhile). The touch HUD is the only HUD: it
    // comes back by itself, and a component that throws on every state of a mode is said once.
    void Disable(const std::string &component, const char *where, const std::string &what);
    // The component threw and waits for another game mode (Disable).
    bool Off(const std::string &component) const
    {
        return failures_.count(component) != 0;
    }
    // The scene in use, or nothing; "?" when none.
    std::string SceneName() const
    {
        return entry_ ? entry_->name : "?";
    }
    // The game is changing scenes now (its fader is up, a load), or a scene asked to wait for it.
    bool InTransition(double now);
    double WatchDialogue(double now); // seconds until it must look again
    // A tap on an event line that leads somewhere: opens that screen on its subject.
    void Open(const std::string &target);
    void Present(bool visible, bool menu_only);

    // The scene of `entry`: its C++ scene, or its script's; nullptr (said once) when the game's scripts give none.
    std::unique_ptr<Scene> Create(const SceneEntry &entry);

    Mount &mount_;
    std::vector<ScriptScreen> script_scenes_;
    ScriptPort *script_port_ = nullptr;
    LandCommands::Activation transition_activation_;
    bool transition_accepted_ = false;
    double transition_until_ = -1.0; // ExpectTransition: hidden until then at most (-1 = none)
    std::string transition_what_;
    screens::Router *router_ = nullptr;
    std::span<const SceneEntry> scenes_;
    States states_;
    const SceneEntry *entry_ = nullptr;
    std::unique_ptr<Scene> scene_;
    Input input_;
    View view_;
    std::vector<Line> lines_;
    unsigned next_line_key_ = 0;
    std::set<std::string> reported_;
    // HUD components that threw (Disable), by scene name or "spyglass": the game mode they threw in.
    std::map<std::string, std::string> failures_;
    bool failing_ = false;
    bool menu_held_ = false;         // the scene held through its open menu at the last Refresh
    double menu_closed_at_ = -1.0;   // since when that menu is closed and the game does not play yet (MenuClosing)
    View covered_;                   // the scene's HUD as it was when a window covered it (Returning)
    double uncovered_at_ = -1.0;     // since when that window is closed and the game does not play yet
    bool scene_shown_ = false;       // the view shown is a scene's own
    bool returning_ = false;         // the view shown is covered_
    bool leads_to_dialogue_ = false; // the last tap chose something the game answers with a dialogue (AwaitDialogue)
    bool disabling_ = false;         // Disable is ending the held controls of the scene it turns off
    std::string language_;           // game language last given to the mount
    bool changed_ = true;            // the view must be built anew (Refresh)
    Channels moved_;                 // the channels that got a state since the last Refresh or Follow
    bool shown_due_ = true;          // the scene has not been told of the states and the view of now (Drawn)
    bool placed_due_ = true;         // nor that the elements were placed anew
    bool visible_ = false;
    bool menu_only_ = false; // shown is only the layout "menu" (the game-menu button)
    double menu_since_ = 0.0;
    bool live_ = false;
    bool interface_ = false;
    double dialogue_since_ = -1.0; // when the game's dialogue began (presentation), -1 = none
    double unseen_for_ = 0.0;      // the time of frames the game was in a dialogue with no screen mounted
    double unseen_tick_ = -1.0;    // mount clock of the last tick of that episode, -1 = none
    bool unseen_ended_ = false;    // the watchdog ended that dialogue (once per episode)
    bool declared_ = false;        // the "hudowner" declarations were sent
    double last_tick_ = -1.0;      // mount clock of the previous UI tick; -1 = not started
};

// The props of the spyglass overlay's part (spyglass.cpp).
Json SpyglassProps(const Spyglass &spyglass, Hud &hud);

// The analog sticks (the helm at sea and on the world map, the deck walk stick): how hard a
// deflection of the stick (0…100 of its travel) pushes, 0…100. A small dead zone in the middle,
// then a response curve, gentle near the middle and all the way at the end of the travel.
constexpr double kStickDead = 8.0;
int StickStrength(double deflection);

// The controls a scene holds in the engine by name (android_held_controls.hpp), at sea and on
// the world map: a Hold command once per change (the engine holds it until its release), each in
// its latest-value slot.
class HoldSet
{
  public:
    explicit HoldSet(Hud &hud) : hud_(hud)
    {
    }
    // `strength` 1…100 is the analog part of a hold (how far the helm is pulled); 0 is a button.
    void Hold(const std::string &control, bool down, int strength = 0);
    // The helm slider's value (-100…100): `left` or `right` held as hard as it is pulled.
    void Helm(const std::string &value, const std::string &left, const std::string &right);
    // A hold whose gameplay is gone: the engine has let go already.
    void Forget(const States &states);
    // Cancelled input: every hold let go.
    void Release(const Gameplay &gameplay);

  private:
    struct Held
    {
        bool down = false; // held until the pointer's up or cancel: the engine keeps it till then
        int strength = 0;
        unsigned press = 0; // counts the presses: each one is its own latest-value slot
    };
    void Send(const std::string &control, const Held &held, const Gameplay &gameplay);

    Hud &hud_;
    std::map<std::string, Held> held_;
    int turn_ = 0;        // the helm as said: negative to the left, 1…100
    std::string turning_; // the side it holds
};

// The fixture readers of the HUD channels, added to the router's list of state consumers (screens/registry.cpp).
void AddStateConsumers(std::vector<std::unique_ptr<screens::StateConsumer>> &consumers);

// One element of a layout scene as the pack holds it (hud-layout.json with the `rcss` the
// pack build adds).
struct LayoutElement
{
    std::string id, component, rcss, behavior;
    // «Под левую руку» (Host::SetDisplayOptions): the pack's mirrored placement and the props it changes
    // (mobile-ui/design build.py hud_mirrored), used instead of rcss and on top of props.
    std::string rcss_mirrored;
    Json props_mirrored = Json::object();
    Json props = Json::object();
    Json data = Json::object(); // data-* attributes: configuration of the behaviour
    // A top status the toasts must not cover (pack "toastClear": its bottom below the safe top, dp);
    // 0 = none. While it is shown the host's toast stack starts below it.
    float toast_clear = 0.0f;
    bool yields = false;               // a label not drawn under what the game draws itself (GameNotes)
    std::vector<std::string> replaces; // the elements an open picker's slot takes the place of
    std::vector<LayoutElement> children;
};
using Layout = std::unordered_map<std::string, std::vector<LayoutElement>>;
// False with `error` set when the file is not a layout this runtime understands.
bool ParseLayout(const Json &file, Layout &out, std::string *error);
// The element `id` of layout scene `scene`, a child too; nullptr when there is none.
const LayoutElement *FindLayoutElement(const Layout &layout, const std::string &scene, const std::string &id);
// Empty when `view` can be drawn with `layout`; otherwise what is wrong.
std::string CheckView(const Layout &layout, const View &view);

} // namespace storm::ui::hud
