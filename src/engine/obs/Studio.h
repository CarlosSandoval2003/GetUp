#pragma once
#include "ObsRefs.h"
#include "ObsRuntime.h"

#include <cstdint>
#include <functional>
#include <map>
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

struct ItemInfo {
	Id id, sourceId;
	std::string sourceName;
	bool visible = true, locked = false;
	ItemTransform transform;
};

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
	int order = 0; // libobs order position, 0 = bottom
};

enum class Move { Up, Down, Top, Bottom };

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
	Status deleteScene(const Id &scene); // refused while it is the program scene

	// --- sources (settingsJson may be empty; typeId must be a registered input type)
	Result<Id> createSource(const std::string &typeId, const std::string &name, const std::string &settingsJson = {});
	Status updateSource(const Id &source, const std::string &settingsJson);
	Status renameSource(const Id &source, const std::string &name);
	Status deleteSource(const Id &source); // also removes its items from every scene

	// --- scene items (undoable)
	Result<Id> addItem(const Id &scene, const Id &source);
	Status removeItem(const Id &item);
	Status setVisible(const Id &item, bool visible);
	Status setLocked(const Id &item, bool locked);
	Status setTransform(const Id &item, const ItemTransform &t); // refused while locked
	Status moveItem(const Id &item, Move move);

	// --- program (cut). Safe while an output is running: libobs swaps the channel source atomically.
	Status setProgramScene(const Id &scene);
	Id programScene() const { return program_; }

	// --- undo/redo of item edits only: structure changes (delete scene/source) are not undoable.
	bool canUndo() const { return !undo_.empty(); }
	bool canRedo() const { return !redo_.empty(); }
	Status undo();
	Status redo();

	// --- persistence. exportJson: the whole collection (scenes, items in draw order, sources with their settings, program) as
	// JSON, schemaVersion 1. Scene and source ids are kept; items get new ids on load. importJson replaces everything with a
	// collection: the document is validated before anything changes (a malformed one leaves the studio as it was), a source
	// whose type is not registered here is left out with a warning, a source whose file is missing is kept with a warning.
	// Clears the program channel while loading, so callers should not run it during an output (the controller refuses).
	std::string exportJson() const;
	Status importJson(const std::string &json, std::vector<std::string> &warnings);

	// --- snapshots for the UI adapter
	std::vector<SceneInfo> scenes() const;
	std::vector<SourceInfo> sources() const;
	// Raw borrowed pointer for engine-internal users (property inspector); never store it.
	obs_source_t *sourcePtr(const Id &source) const;

private:
	struct SceneRec { SceneRef scene; std::string name; std::vector<Id> items; };
	struct SourceRec { SourceRef source; std::string typeId; };
	struct ItemRec { Id scene, source; int64_t obsId = 0; };
	struct Command {
		std::function<Status()> undo, redo;
	};

	obs_sceneitem_t *itemPtr(const Id &item) const;
	Status attachItem(const Id &id, const Id &scene, const Id &source, const ItemState *state);
	Status detachItem(const Id &id, ItemState *saved);
	Status edit(const Id &id, const std::function<void(obs_sceneitem_t *)> &apply);
	Id registerItem(const Id &scene, const Id &source, obs_sceneitem_t *obsItem);
	void syncItems(const Id &scene); // rebuild item records of a scene after libobs-side copy
	ItemInfo describe(const Id &itemId) const;
	void push(Command c);
	void clearAll();
	Status err(const char *code, std::string msg) const;

	ObsRuntime &rt_;
	std::map<Id, SceneRec> scenes_;
	std::map<Id, SourceRec> sources_;
	std::map<Id, ItemRec> items_;
	std::vector<Id> sceneOrder_;
	SourceRef transition_; // cut transition that owns program channel 0 (created on first program set)
	Id program_;
	std::vector<Command> undo_, redo_;
	static constexpr size_t kMaxUndo = 100;
};

} // namespace getup::obs
