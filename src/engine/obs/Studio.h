#pragma once
#include "Geometry.h"
#include "ObsRefs.h"
#include "ObsRuntime.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace getup::obs {

using Id = std::string; // GetUp UUID; stable for the session, never a libobs pointer or name

// Success is an empty error code.
struct Status {
	Error error;
	bool ok() const { return error.code.empty(); }
};

struct ItemTransform {
	float posX = 0, posY = 0;     // canvas pixels, top-left alignment
	float scaleX = 1, scaleY = 1; // multiplier on the source size
	float rotation = 0;           // degrees
	int cropLeft = 0, cropTop = 0, cropRight = 0, cropBottom = 0; // source pixels
};

using getup::boundsOf;
using getup::Point;
using getup::Rect;

struct ItemInfo {
	Id id, sourceId;
	std::string sourceName;
	bool visible = true, locked = false;
	ItemTransform transform;
	uint32_t sourceWidth = 0, sourceHeight = 0; // 0 until the source produced a frame
	// Where the item is drawn, in canvas pixels: the corners of its box in the order top-left, top-right, bottom-left,
	// bottom-right of the SOURCE (a flip or rotation permutes/moves them). All zero until the source has a size.
	Point corners[4];
};

enum class Arrange { FlipH, FlipV, Fit, Stretch, Center, CenterH, CenterV };

struct SceneInfo {
	Id id;
	std::string name;
	std::vector<ItemInfo> items; // draw order: first = bottom, last = top
};

struct SourceInfo {
	Id id;
	std::string name, typeId;
	uint32_t width = 0, height = 0; // 0 until the source produced a frame
	bool active = false;            // libobs: in the live program tree (refcounted by libobs)
};

struct ItemState { // everything an item edit can change; used by undo/redo
	ItemTransform transform;
	bool visible = true, locked = false;
	int order = 0;    // libobs order position, 0 = bottom
	// Vertical format only. off: hidden there by itself, so showing it in the horizontal one does not bring it back. waiting: no size yet, see settle.
	bool off = false, waiting = false;
};

// The vertical format (ADR-0003): a second canvas in which every scene has the same sources, arranged in its own way. A scene and an item
// have the same id there with a prefix, and the calls for items take either.
constexpr int kVerticalWidth = 1080, kVerticalHeight = 1920;
inline Id verticalOf(const Id &id) { return "v:" + id; }
inline bool isVertical(const Id &id) { return id.starts_with("v:"); }
inline Id horizontalOf(const Id &id) { return isVertical(id) ? id.substr(2) : id; }
enum class Format { Both, Horizontal, Vertical }; // what an edit was about
enum class Layout { CameraAbove, FullGame, WholeGame }; // saved as a number: add at the end

enum class Move { Up, Down, Top, Bottom };

struct FilterType {
	std::string id, name; // libobs type id (e.g. "color_filter_v2") and display name
	bool audio = false;   // false = video filter
};
struct FilterInfo {
	Id id;
	std::string typeId, name;
	bool enabled = true, audio = false;
};

struct TransitionType {
	std::string id, name; // libobs type id (e.g. "fade_transition") and its display name
};
std::vector<TransitionType> transitionTypes(); // every registered transition type; needs a running ObsRuntime
constexpr const char *kCutTransition = "cut_transition";
constexpr const char *kTransitionSourceId = "transition"; // Id under which the program transition's settings are edited (sourcePtr)

// Scene collection of the studio: scenes, sources, scene items, program selection and bounded
// undo/redo of item edits. Everything is a private libobs object (no global name uniqueness, no
// canvas retention) addressed by UUID. Owner-thread only (PLAN 2.4). Create after ObsRuntime,
// destroy before it; the destructor clears the program channel and drains libobs' destroy queue.
class Studio {
public:
	explicit Studio(ObsRuntime &runtime);
	~Studio();
	Studio(const Studio &) = delete;
	Studio &operator=(const Studio &) = delete;

	// --- scenes
	Result<Id> createScene(const std::string &name);
	Status renameScene(const Id &scene, const std::string &name);
	Result<Id> duplicateScene(const Id &scene, const std::string &name); // items reference the same sources
	Status deleteScene(const Id &scene); // refused while it is the program scene; undoable
	Status moveScene(const Id &scene, Move move); // position in the scene list (Up = earlier); not undoable

	// --- sources (settingsJson may be empty; typeId must be a registered input type)
	Result<Id> createSource(const std::string &typeId, const std::string &name, const std::string &settingsJson = {});
	Status updateSource(const Id &source, const std::string &settingsJson);
	Status renameSource(const Id &source, const std::string &name);
	Status deleteSource(const Id &source); // also removes its items from every scene

	// --- filters on a source (not undoable: structure edits). The list is in APPLICATION order: the first filter sees the raw
	// source, the next one sees its output (libobs keeps the chain the other way round; Up/Down here follow this order).
	// Filter settings are edited through the property editor under the filter's id (sourcePtr resolves it). A filter is
	// shared by every scene that shows the source, like OBS.
	std::vector<FilterType> filterTypes(const Id &source) const; // types that can be added to this source (video and/or audio)
	Result<Id> addFilter(const Id &source, const std::string &typeId, const std::string &name); // appended = applied last
	Status removeFilter(const Id &filter);
	Status moveFilter(const Id &filter, Move move); // Up = applied earlier; only Up/Down
	Status setFilterEnabled(const Id &filter, bool enabled);
	Status renameFilter(const Id &filter, const std::string &name);
	Status resetFilter(const Id &filter); // back to the module's default settings
	std::vector<FilterInfo> filters(const Id &source) const;

	// --- scene items (undoable). Adding and removing count for both formats; place, size, crop, order and lock are of each one. Hiding in the
	// horizontal format hides in both (whoever hides the camera wants it off the air); the vertical one can also hide by itself.
	Result<Id> addItem(const Id &scene, const Id &source); // the id is the horizontal one
	Status removeItem(const Id &item);
	Status setVisible(const Id &item, bool visible);
	Status setLocked(const Id &item, bool locked);
	Status setTransform(const Id &item, const ItemTransform &t); // refused while locked
	Status moveItem(const Id &item, Move move);
	// Flip / fit inside the canvas keeping the aspect ratio (rotation reset) / stretch to the canvas (rotation reset) /
	// center. One undo step each. Refused while locked or while the source has no size yet.
	Status arrangeItem(const Id &item, Arrange how);
	// Live edits (a drag): setTransform without an undo entry, then ONE entry for the whole gesture. `before` is the
	// transform when the gesture began; nothing is recorded when the item ended where it started.
	Status setTransformLive(const Id &item, const ItemTransform &t);
	Status commitTransform(const Id &item, const ItemTransform &before);

	// --- program (cut). Safe while an output is running: libobs swaps the channel source atomically.
	Status setProgramScene(const Id &scene);
	Id programScene() const { return program_; }
	// libobs stops captures while their scene is off air, and Windows Graphics Capture needs some frames to start again: a cut straight
	// to them opens black. prepareScene keeps a scene showing, still off air, until it goes on air, is deleted or another one is prepared
	// ("" lets go). preparedReady: every visible capture in it has a picture. One without a target never does: set a time limit.
	Status prepareScene(const Id &scene);
	Id preparedScene() const { return prepared_; }
	bool preparedReady() const;
	// The transition used by setProgramScene: type (empty = keep) and duration in ms (negative = keep; ignored by "cut").
	// Changing the type while on air swaps the program channel's source (OBS does the same); its settings (direction, color,
	// file...) are edited through the property editor under kTransitionSourceId and saved with the collection.
	// Studio Mode, engine side: a preview scene that is NOT on air. transitionToProgram() puts it on air with the current
	// transition and then swaps (the old program scene becomes the preview). setPreviewScene("") clears it. Deleting the
	// preview scene clears it. Not part of the saved collection (it is a session state).
	Status setPreviewScene(const Id &scene);
	Id previewScene() const { return preview_; }
	Status transitionToProgram();
	// Borrowed scene source for a display (Preview takes its own weak reference); null for an unknown id.
	obs_source_t *sceneSource(const Id &scene) const;
	Status setTransition(const std::string &typeId, int durationMs);
	std::string transitionType() const { return transitionType_; }
	int transitionDurationMs() const { return durationMs_; }

	// --- the vertical format. While it is off it costs nothing, and the arrangement stays with the collection. Refused while an output uses it.
	Status setVertical(bool on);
	bool vertical() const { return tall_ != nullptr; }
	obs_canvas_t *verticalCanvas() const { return tall_.get(); } // borrowed
	Status videoChanged(); // after ObsRuntime::resetVideo, which leaves this canvas with the old frame rate
	// Puts the scene's sources in one of the ready-made arrangements, except the locked ones. One undo step. New sources follow it too.
	Status arrangeVertical(const Id &scene, Layout layout);
	// A capture has no size until its first picture. libobs keeps it in its place meanwhile, and this turns that into a position that can be
	// edited. Returns true while something that is showing still waits: call it again.
	bool settle();

	// --- undo/redo of item edits and of deleting a scene. Other changes of scenes, sources and filters are not undoable.
	bool canUndo() const { return !undo_.empty(); }
	bool canRedo() const { return !redo_.empty(); }
	Status undo();
	Status redo();
	Format undoFormat() const { return undo_.empty() ? Format::Both : undo_.back().format; } // so the change can be shown where it happens
	Format redoFormat() const { return redo_.empty() ? Format::Both : redo_.back().format; }

	// --- persistence. exportJson: the whole collection (scenes, items in draw order, sources with their settings, program) as
	// JSON, schemaVersion 1. Scene and source ids are kept; items get new ids on load. importJson replaces everything with a
	// collection: the document is validated before anything changes (a malformed one leaves the studio as it was), a source
	// whose type is not registered here is left out with a warning, a source whose file is missing is kept with a warning.
	// Clears the program channel while loading, so callers should not run it during an output (the controller refuses).
	std::string exportJson() const;
	Status importJson(const std::string &json, std::vector<std::string> &warnings);

	// --- snapshots for the UI adapter
	ItemInfo itemInfo(const Id &item) const; // cheap single lookup (a drag asks on every mouse move); empty id when unknown
	std::vector<SceneInfo> scenes() const; // the horizontal ones
	SceneInfo scene(const Id &scene) const; // of either format; empty id when unknown
	std::vector<SourceInfo> sources() const;
	// Raw borrowed pointer for engine-internal users (property inspector); never store it.
	obs_source_t *sourcePtr(const Id &source) const;

private:
	struct SceneRec { SceneRef scene; std::string name; Layout layout = Layout::CameraAbove; };
	struct SourceRec {
		SourceRef source;
		std::string typeId;
		bool attached = false; // has been in a scene (never drop a source still being set up)
		bool resting = false;  // a camera or a media file that rest() switched off
		std::string restingFile, restingInput; // what the media source had open
	};
	struct FilterRec { SourceRef filter; Id parent; std::string typeId; };
	struct ItemRec {
		Id scene, source;
		int64_t obsId = 0;
		bool off = false, waiting = false; // vertical items, as in ItemState
		std::optional<ItemState> tall;     // horizontal items: the place in the vertical format while that is off
	};
	struct ItemPair { ItemState wide; std::optional<ItemState> tall; }; // an item in both formats; no tall = it was never there
	struct Command {
		std::function<Status()> undo, redo;
		std::set<Id> sources; // undo/redo can re-attach these: they must stay alive while the command is in the history
		Format format = Format::Both; // those about the vertical one go away with it
	};

	obs_sceneitem_t *itemPtr(const Id &item) const;
	Command stateCommand(const Id &id, const ItemState &before, const ItemState &after);
	Status attachOne(const Id &id, const Id &scene, const Id &source, const ItemState *state);
	Status attachItem(const Id &id, const Id &scene, const Id &source, const ItemPair *state);
	Status detachItem(const Id &id, ItemPair *saved);
	std::optional<ItemState> tallState(const Id &item) const; // by the horizontal id
	Status buildVertical(const Id &scene);
	void dropVertical(const Id &scene);
	void placeVertical(const Id &item);
	void cutVertical(const Id &from, const Id &to, int ms);
	Status edit(const Id &id, const std::function<void(obs_sceneitem_t *)> &apply);
	Id registerItem(const Id &scene, const Id &source, obs_sceneitem_t *obsItem);
	void syncItems(const Id &scene); // rebuild item records of a scene after libobs-side copy
	ItemInfo describe(const Id &itemId) const;
	void push(Command c);
	void dropOrphans(); // frees attached sources that no scene uses and no history entry can bring back; one that only the history holds rests
	void rest(SourceRec &rec, bool on);
	void clearAll();
	void releasePrepared();
	Status err(const char *code, std::string msg) const;

	ObsRuntime &rt_;
	std::map<Id, SceneRec> scenes_;
	std::map<Id, SourceRec> sources_;
	std::map<Id, FilterRec> filters_;
	std::map<Id, ItemRec> items_;
	std::vector<Id> sceneOrder_;
	Status ensureTransition();
	SourceRef transition_; // owns program channel 0 once a scene is on air (created on first use)
	std::string transitionType_ = kCutTransition;
	int durationMs_ = 300;
	CanvasRef tall_;           // the vertical format, only while it is on
	SourceRef tallTransition_; // the last cut in it
	Id program_, preview_, prepared_;
	std::vector<Command> undo_, redo_;
	static constexpr size_t kMaxUndo = 100;
};

} // namespace getup::obs
