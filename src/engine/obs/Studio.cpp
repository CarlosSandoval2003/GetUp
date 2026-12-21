#include "Studio.h"

#include "Redact.h"
#include "Uuid.h"

#include <obs.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

namespace getup::obs {

namespace {

ItemTransform readTransform(obs_sceneitem_t *it)
{
	ItemTransform t;
	vec2 v{};
	obs_sceneitem_get_pos(it, &v);
	t.posX = v.x;
	t.posY = v.y;
	obs_sceneitem_get_scale(it, &v);
	t.scaleX = v.x;
	t.scaleY = v.y;
	t.rotation = obs_sceneitem_get_rot(it);
	obs_sceneitem_crop c{};
	obs_sceneitem_get_crop(it, &c);
	t.cropLeft = c.left;
	t.cropTop = c.top;
	t.cropRight = c.right;
	t.cropBottom = c.bottom;
	return t;
}

void writeTransform(obs_sceneitem_t *it, const ItemTransform &t)
{
	obs_sceneitem_defer_update_begin(it); // one atomic update for the render thread
	const vec2 pos{{{t.posX, t.posY}}};
	const vec2 scale{{{t.scaleX, t.scaleY}}};
	obs_sceneitem_set_pos(it, &pos);
	obs_sceneitem_set_scale(it, &scale);
	obs_sceneitem_set_rot(it, t.rotation);
	const obs_sceneitem_crop c{t.cropLeft, t.cropTop, t.cropRight, t.cropBottom};
	obs_sceneitem_set_crop(it, &c);
	obs_sceneitem_defer_update_end(it);
}

ItemState readState(obs_sceneitem_t *it)
{
	return {readTransform(it), obs_sceneitem_visible(it), obs_sceneitem_locked(it), obs_sceneitem_get_order_position(it)};
}

obs_order_movement toObs(Move m)
{
	switch (m) {
	case Move::Up: return OBS_ORDER_MOVE_UP;
	case Move::Down: return OBS_ORDER_MOVE_DOWN;
	case Move::Top: return OBS_ORDER_MOVE_TOP;
	default: return OBS_ORDER_MOVE_BOTTOM;
	}
}

} // namespace

Studio::Studio(ObsRuntime &runtime) : rt_(runtime) {}

Studio::~Studio() { clearAll(); }

void Studio::clearAll()
{
	obs_set_output_source(0, nullptr); // program channel stops referencing the scene first
	transition_.reset();
	undo_.clear();
	redo_.clear();
	items_.clear();
	scenes_.clear();
	sources_.clear();
	sceneOrder_.clear();
	program_.clear();
	// Source destruction is queued; capture threads must be gone before obs_shutdown (see ObsRuntime), and a device
	// (camera) must be released before a collection that uses it again is loaded.
	for (int i = 0; i < 5; ++i)
		obs_wait_for_destroy_queue();
}

Status Studio::err(const char *code, std::string msg) const
{
	return Status{Error{code, getup::redactSecrets(msg), {}}};
}

#define REQUIRE_OWNER()                                                                  \
	if (!rt_.onOwnerThread())                                                        \
	return err("wrong_thread", "Engine calls must run on the thread that created the runtime.")

// ---- scenes ---------------------------------------------------------------------------------

Result<Id> Studio::createScene(const std::string &name)
{
	using R = Result<Id>;
	if (!rt_.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	if (name.empty())
		return R{std::nullopt, {"config_invalid", "A scene needs a name.", {}}};
	SceneRef scene(obs_scene_create_private(name.c_str()));
	if (!scene)
		return R{std::nullopt, {"scene_failed", "libobs could not create the scene.", {}}};
	const Id id = newUuid();
	scenes_[id] = SceneRec{std::move(scene), name, {}};
	sceneOrder_.push_back(id);
	return R{id, {}};
}

Status Studio::renameScene(const Id &id, const std::string &name)
{
	REQUIRE_OWNER();
	auto it = scenes_.find(id);
	if (it == scenes_.end())
		return err("not_found", "Unknown scene.");
	if (name.empty())
		return err("config_invalid", "A scene needs a name.");
	it->second.name = name;
	obs_source_set_name(obs_scene_get_source(it->second.scene.get()), name.c_str());
	return {};
}

Result<Id> Studio::duplicateScene(const Id &id, const std::string &name)
{
	using R = Result<Id>;
	if (!rt_.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	auto it = scenes_.find(id);
	if (it == scenes_.end())
		return R{std::nullopt, {"not_found", "Unknown scene.", {}}};
	if (name.empty())
		return R{std::nullopt, {"config_invalid", "A scene needs a name.", {}}};
	// Same source objects in the copy (one capture instance, two scenes), not new capture devices.
	SceneRef copy(obs_scene_duplicate(it->second.scene.get(), name.c_str(), OBS_SCENE_DUP_PRIVATE_REFS));
	if (!copy)
		return R{std::nullopt, {"scene_failed", "libobs could not duplicate the scene.", {}}};
	const Id nid = newUuid();
	scenes_[nid] = SceneRec{std::move(copy), name, {}};
	sceneOrder_.push_back(nid);
	syncItems(nid);
	return R{nid, {}};
}

Status Studio::deleteScene(const Id &id)
{
	REQUIRE_OWNER();
	auto it = scenes_.find(id);
	if (it == scenes_.end())
		return err("not_found", "Unknown scene.");
	if (id == program_)
		return err("scene_active", "The program scene cannot be deleted; switch to another scene first.");
	for (auto i = items_.begin(); i != items_.end();)
		i = (i->second.scene == id) ? items_.erase(i) : std::next(i);
	undo_.clear(); // history may reference this scene's items
	redo_.clear();
	scenes_.erase(it);
	sceneOrder_.erase(std::remove(sceneOrder_.begin(), sceneOrder_.end(), id), sceneOrder_.end());
	return {};
}

// ---- sources --------------------------------------------------------------------------------

Result<Id> Studio::createSource(const std::string &typeId, const std::string &name, const std::string &settingsJson)
{
	using R = Result<Id>;
	if (!rt_.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	if (name.empty())
		return R{std::nullopt, {"config_invalid", "A source needs a name.", {}}};
	if (!obs_source_get_display_name(typeId.c_str()) || obs_source_type_is_scene(typeId.c_str()))
		return R{std::nullopt, {"source_unsupported", "Source type '" + typeId + "' is not registered in this build.", {}}};
	DataRef settings;
	if (!settingsJson.empty()) {
		settings.reset(obs_data_create_from_json(settingsJson.c_str()));
		if (!settings)
			return R{std::nullopt, {"config_invalid", "Source settings are not valid JSON.", {}}};
	}
	SourceRef src(obs_source_create_private(typeId.c_str(), name.c_str(), settings.get()));
	if (!src)
		return R{std::nullopt, {"source_failed", "libobs could not create the source '" + typeId + "'.", {}}};
	const Id id = newUuid();
	sources_[id] = SourceRec{std::move(src), typeId};
	return R{id, {}};
}

Status Studio::updateSource(const Id &id, const std::string &settingsJson)
{
	REQUIRE_OWNER();
	auto it = sources_.find(id);
	if (it == sources_.end())
		return err("not_found", "Unknown source.");
	DataRef settings(obs_data_create_from_json(settingsJson.c_str()));
	if (!settings)
		return err("config_invalid", "Source settings are not valid JSON.");
	obs_source_update(it->second.source.get(), settings.get());
	return {};
}

Status Studio::renameSource(const Id &id, const std::string &name)
{
	REQUIRE_OWNER();
	auto it = sources_.find(id);
	if (it == sources_.end())
		return err("not_found", "Unknown source.");
	if (name.empty())
		return err("config_invalid", "A source needs a name.");
	obs_source_set_name(it->second.source.get(), name.c_str());
	return {};
}

Status Studio::deleteSource(const Id &id)
{
	REQUIRE_OWNER();
	auto it = sources_.find(id);
	if (it == sources_.end())
		return err("not_found", "Unknown source.");
	for (auto i = items_.begin(); i != items_.end();) {
		if (i->second.source != id) {
			++i;
			continue;
		}
		if (auto sc = scenes_.find(i->second.scene); sc != scenes_.end())
			if (obs_sceneitem_t *item = obs_scene_find_sceneitem_by_id(sc->second.scene.get(), i->second.obsId))
				obs_sceneitem_remove(item);
		i = items_.erase(i);
	}
	undo_.clear();
	redo_.clear();
	sources_.erase(it);
	return {};
}

// ---- items ----------------------------------------------------------------------------------

obs_sceneitem_t *Studio::itemPtr(const Id &item) const
{
	auto it = items_.find(item);
	if (it == items_.end())
		return nullptr;
	auto sc = scenes_.find(it->second.scene);
	return sc == scenes_.end() ? nullptr : obs_scene_find_sceneitem_by_id(sc->second.scene.get(), it->second.obsId);
}

Id Studio::registerItem(const Id &scene, const Id &source, obs_sceneitem_t *obsItem)
{
	const Id id = newUuid();
	items_[id] = ItemRec{scene, source, obs_sceneitem_get_id(obsItem)};
	return id;
}

void Studio::syncItems(const Id &sceneId)
{
	struct Ctx { Studio *self; Id scene; } ctx{this, sceneId};
	obs_scene_enum_items(
		scenes_.at(sceneId).scene.get(),
		[](obs_scene_t *, obs_sceneitem_t *item, void *p) {
			auto *c = static_cast<Ctx *>(p);
			obs_source_t *src = obs_sceneitem_get_source(item);
			for (const auto &[sid, rec] : c->self->sources_)
				if (rec.source.get() == src) {
					c->self->registerItem(c->scene, sid, item);
					break;
				}
			return true;
		},
		&ctx);
}

void Studio::push(Command c)
{
	undo_.push_back(std::move(c));
	if (undo_.size() > kMaxUndo)
		undo_.erase(undo_.begin());
	redo_.clear();
}

Result<Id> Studio::addItem(const Id &sceneId, const Id &sourceId)
{
	using R = Result<Id>;
	if (!rt_.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	const Id id = newUuid();
	if (Status s = attachItem(id, sceneId, sourceId, nullptr); !s.ok())
		return R{std::nullopt, s.error};
	auto state = std::make_shared<ItemState>(readState(itemPtr(id)));
	push({[this, id, state] { return detachItem(id, state.get()); },
	      [this, id, sceneId, sourceId, state] { return attachItem(id, sceneId, sourceId, state.get()); }});
	return R{id, {}};
}

Status Studio::removeItem(const Id &id)
{
	REQUIRE_OWNER();
	auto rec = items_.find(id);
	if (rec == items_.end())
		return err("not_found", "Unknown item.");
	const Id sceneId = rec->second.scene, sourceId = rec->second.source;
	auto state = std::make_shared<ItemState>();
	if (Status s = detachItem(id, state.get()); !s.ok())
		return s;
	push({[this, id, sceneId, sourceId, state] { return attachItem(id, sceneId, sourceId, state.get()); },
	      [this, id, state] { return detachItem(id, state.get()); }});
	return {};
}

// Adds the source to the scene under a GetUp item id; `state` (if given) is applied afterwards.
Status Studio::attachItem(const Id &id, const Id &sceneId, const Id &sourceId, const ItemState *state)
{
	auto sc = scenes_.find(sceneId);
	auto src = sources_.find(sourceId);
	if (sc == scenes_.end() || src == sources_.end())
		return err("not_found", "Unknown scene or source.");
	obs_sceneitem_t *p = obs_scene_add(sc->second.scene.get(), src->second.source.get()); // owned by the scene
	if (!p)
		return err("scene_failed", "libobs could not add the source to the scene.");
	items_[id] = ItemRec{sceneId, sourceId, obs_sceneitem_get_id(p)};
	if (state) {
		writeTransform(p, state->transform);
		obs_sceneitem_set_visible(p, state->visible);
		obs_sceneitem_set_locked(p, state->locked);
		obs_sceneitem_set_order_position(p, state->order);
	}
	return {};
}

// Removes the item from its scene, saving its state first so attachItem can restore it.
Status Studio::detachItem(const Id &id, ItemState *saved)
{
	obs_sceneitem_t *p = itemPtr(id);
	if (!p)
		return err("not_found", "Unknown item.");
	if (saved)
		*saved = readState(p);
	obs_sceneitem_remove(p);
	items_.erase(id);
	return {};
}

// Applies an edit and records its inverse. `apply` must be callable again for redo/undo.
Status Studio::edit(const Id &id, const std::function<void(obs_sceneitem_t *)> &apply)
{
	obs_sceneitem_t *p = itemPtr(id);
	if (!p)
		return err("not_found", "Unknown item.");
	const ItemState before = readState(p);
	apply(p);
	const ItemState after = readState(p);
	auto setter = [this, id](ItemState s) {
		return [this, id, s]() -> Status {
			obs_sceneitem_t *q = itemPtr(id);
			if (!q)
				return err("not_found", "Item no longer exists.");
			writeTransform(q, s.transform);
			obs_sceneitem_set_visible(q, s.visible);
			obs_sceneitem_set_locked(q, s.locked);
			obs_sceneitem_set_order_position(q, s.order);
			return {};
		};
	};
	push({setter(before), setter(after)});
	return {};
}

Status Studio::setVisible(const Id &id, bool visible)
{
	REQUIRE_OWNER();
	return edit(id, [&](obs_sceneitem_t *p) { obs_sceneitem_set_visible(p, visible); });
}

Status Studio::setLocked(const Id &id, bool locked)
{
	REQUIRE_OWNER();
	return edit(id, [&](obs_sceneitem_t *p) { obs_sceneitem_set_locked(p, locked); });
}

Status Studio::setTransform(const Id &id, const ItemTransform &t)
{
	REQUIRE_OWNER();
	obs_sceneitem_t *p = itemPtr(id);
	if (p && obs_sceneitem_locked(p))
		return err("item_locked", "The item is locked; unlock it to edit its position or size.");
	if (t.scaleX == 0 || t.scaleY == 0 || t.cropLeft < 0 || t.cropTop < 0 || t.cropRight < 0 || t.cropBottom < 0)
		return err("config_invalid", "Scale must be non-zero and crop values non-negative.");
	return edit(id, [&](obs_sceneitem_t *q) { writeTransform(q, t); });
}

Status Studio::moveItem(const Id &id, Move m)
{
	REQUIRE_OWNER();
	return edit(id, [&](obs_sceneitem_t *p) { obs_sceneitem_set_order(p, toObs(m)); });
}

// ---- program --------------------------------------------------------------------------------

Status Studio::setProgramScene(const Id &id)
{
	REQUIRE_OWNER();
	auto it = scenes_.find(id);
	if (it == scenes_.end())
		return err("not_found", "Unknown scene.");
	// Same arrangement as the OBS frontend: a transition source owns channel 0 and scenes are its
	// inputs. Swapping the channel's scene directly dropped ~20 ms of audio at the cut (measured).
	obs_source_t *scene = obs_scene_get_source(it->second.scene.get());
	if (!transition_) {
		transition_.reset(obs_source_create_private("cut_transition", "GetUp program transition", nullptr));
		if (!transition_)
			return err("transition_unsupported", "The cut transition is not available (obs-transitions module).");
		obs_transition_set(transition_.get(), scene);
		obs_set_output_source(0, transition_.get());
	} else {
		obs_transition_start(transition_.get(), OBS_TRANSITION_MODE_AUTO, 0, scene); // false = already on it
	}
	program_ = id;
	return {};
}

// ---- undo / redo ----------------------------------------------------------------------------

Status Studio::undo()
{
	REQUIRE_OWNER();
	if (undo_.empty())
		return err("nothing_to_undo", "Nothing to undo.");
	Command c = std::move(undo_.back());
	undo_.pop_back();
	Status s = c.undo();
	if (s.ok())
		redo_.push_back(std::move(c));
	return s;
}

Status Studio::redo()
{
	REQUIRE_OWNER();
	if (redo_.empty())
		return err("nothing_to_redo", "Nothing to redo.");
	Command c = std::move(redo_.back());
	redo_.pop_back();
	Status s = c.redo();
	if (s.ok())
		undo_.push_back(std::move(c));
	return s;
}

// ---- snapshots ------------------------------------------------------------------------------

ItemInfo Studio::describe(const Id &itemId) const
{
	ItemInfo info;
	info.id = itemId;
	obs_sceneitem_t *p = itemPtr(itemId);
	const ItemRec &rec = items_.at(itemId);
	info.sourceId = rec.source;
	info.sourceName = obs_source_get_name(sources_.at(rec.source).source.get());
	if (p) {
		info.visible = obs_sceneitem_visible(p);
		info.locked = obs_sceneitem_locked(p);
		info.transform = readTransform(p);
	}
	return info;
}

std::vector<SceneInfo> Studio::scenes() const
{
	std::vector<SceneInfo> out;
	for (const Id &sid : sceneOrder_) {
		const SceneRec &rec = scenes_.at(sid);
		SceneInfo info{sid, rec.name, {}};
		std::vector<std::pair<int, Id>> ordered;
		for (const auto &[iid, ir] : items_)
			if (ir.scene == sid)
				if (obs_sceneitem_t *p = itemPtr(iid))
					ordered.emplace_back(obs_sceneitem_get_order_position(p), iid);
		std::sort(ordered.begin(), ordered.end());
		for (const auto &o : ordered)
			info.items.push_back(describe(o.second));
		out.push_back(std::move(info));
	}
	return out;
}

std::vector<SourceInfo> Studio::sources() const
{
	std::vector<SourceInfo> out;
	for (const auto &[id, rec] : sources_) {
		obs_source_t *s = rec.source.get();
		out.push_back({id, obs_source_get_name(s), rec.typeId, obs_source_get_width(s), obs_source_get_height(s),
			       obs_source_active(s)});
	}
	return out;
}

obs_source_t *Studio::sourcePtr(const Id &id) const
{
	auto it = sources_.find(id);
	return it == sources_.end() ? nullptr : it->second.source.get();
}

// ---- persistence ----------------------------------------------------------------------------

namespace {
constexpr size_t kMaxScenes = 500, kMaxSources = 2000, kMaxItems = 5000;

bool validId(const std::string &s) { return !s.empty() && s.size() <= 64; }

// Settings keys that name a file on disk in the stock sources (image, media, text from file, luma/stinger files).
const char *const kFileKeys[] = {"file", "local_file", "path"};

std::filesystem::path utf8Path(const std::string &s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

std::string str(obs_data_t *d, const char *k) { const char *v = obs_data_get_string(d, k); return v ? v : ""; }
} // namespace

std::string Studio::exportJson() const
{
	DataRef root(obs_data_create());
	obs_data_set_int(root.get(), "version", 1);
	obs_data_set_string(root.get(), "program", program_.c_str());
	DataArrayRef scenes(obs_data_array_create()), sources(obs_data_array_create());
	for (const SceneInfo &sc : this->scenes()) {
		DataRef s(obs_data_create());
		obs_data_set_string(s.get(), "id", sc.id.c_str());
		obs_data_set_string(s.get(), "name", sc.name.c_str());
		DataArrayRef items(obs_data_array_create());
		for (const ItemInfo &it : sc.items) {
			DataRef i(obs_data_create());
			obs_data_set_string(i.get(), "source", it.sourceId.c_str());
			obs_data_set_bool(i.get(), "visible", it.visible);
			obs_data_set_bool(i.get(), "locked", it.locked);
			const ItemTransform &t = it.transform;
			obs_data_set_double(i.get(), "posX", t.posX);
			obs_data_set_double(i.get(), "posY", t.posY);
			obs_data_set_double(i.get(), "scaleX", t.scaleX);
			obs_data_set_double(i.get(), "scaleY", t.scaleY);
			obs_data_set_double(i.get(), "rotation", t.rotation);
			obs_data_set_int(i.get(), "cropLeft", t.cropLeft);
			obs_data_set_int(i.get(), "cropTop", t.cropTop);
			obs_data_set_int(i.get(), "cropRight", t.cropRight);
			obs_data_set_int(i.get(), "cropBottom", t.cropBottom);
			obs_data_array_push_back(items.get(), i.get());
		}
		obs_data_set_array(s.get(), "items", items.get());
		obs_data_array_push_back(scenes.get(), s.get());
	}
	for (const auto &[id, rec] : sources_) {
		DataRef s(obs_data_create());
		obs_data_set_string(s.get(), "id", id.c_str());
		obs_data_set_string(s.get(), "name", obs_source_get_name(rec.source.get()));
		obs_data_set_string(s.get(), "typeId", rec.typeId.c_str());
		DataRef settings(obs_source_get_settings(rec.source.get()));
		obs_data_set_obj(s.get(), "settings", settings.get());
		obs_data_array_push_back(sources.get(), s.get());
	}
	obs_data_set_array(root.get(), "scenes", scenes.get());
	obs_data_set_array(root.get(), "sources", sources.get());
	const char *json = obs_data_get_json(root.get());
	return json ? json : "";
}

Status Studio::importJson(const std::string &json, std::vector<std::string> &warnings)
{
	REQUIRE_OWNER();
	warnings.clear();
	DataRef root(json.empty() ? nullptr : obs_data_create_from_json(json.c_str()));
	if (!root)
		return err("collection_invalid", "The scene collection is not valid JSON.");

	// -- validate everything before touching the studio
	DataArrayRef scenesArr(obs_data_get_array(root.get(), "scenes")), sourcesArr(obs_data_get_array(root.get(), "sources"));
	const size_t nScenes = scenesArr ? obs_data_array_count(scenesArr.get()) : 0, nSources = sourcesArr ? obs_data_array_count(sourcesArr.get()) : 0;
	if (nScenes > kMaxScenes || nSources > kMaxSources)
		return err("collection_invalid", "The scene collection has too many scenes or sources.");
	std::set<std::string> sourceIds, sceneIds;
	for (size_t i = 0; i < nSources; ++i) {
		DataRef s(obs_data_array_item(sourcesArr.get(), i));
		if (!validId(str(s.get(), "id")) || !sourceIds.insert(str(s.get(), "id")).second || str(s.get(), "name").empty() || str(s.get(), "typeId").empty())
			return err("collection_invalid", "A source in the scene collection has no valid id, name or type, or its id is repeated.");
	}
	for (size_t i = 0; i < nScenes; ++i) {
		DataRef s(obs_data_array_item(scenesArr.get(), i));
		if (!validId(str(s.get(), "id")) || !sceneIds.insert(str(s.get(), "id")).second || str(s.get(), "name").empty())
			return err("collection_invalid", "A scene in the scene collection has no valid id or name, or its id is repeated.");
		DataArrayRef items(obs_data_get_array(s.get(), "items"));
		const size_t n = items ? obs_data_array_count(items.get()) : 0;
		if (n > kMaxItems)
			return err("collection_invalid", "A scene has too many items.");
		for (size_t j = 0; j < n; ++j) {
			DataRef it(obs_data_array_item(items.get(), j));
			if (!sourceIds.count(str(it.get(), "source")))
				return err("collection_invalid", "An item of scene '" + str(s.get(), "name") + "' refers to a source that is not in the collection.");
		}
	}
	const std::string program = str(root.get(), "program");
	if (!program.empty() && !sceneIds.count(program))
		return err("collection_invalid", "The program scene of the collection does not exist.");

	// -- build
	clearAll();
	std::set<std::string> failed;
	auto rekey = [](auto &map, const Id &from, const Id &to) {
		auto node = map.extract(from);
		node.key() = to;
		map.insert(std::move(node));
	};
	for (size_t i = 0; i < nSources; ++i) {
		DataRef s(obs_data_array_item(sourcesArr.get(), i));
		const std::string id = str(s.get(), "id"), name = str(s.get(), "name"), type = str(s.get(), "typeId");
		DataRef settings(obs_data_get_obj(s.get(), "settings"));
		const char *sj = settings ? obs_data_get_json(settings.get()) : nullptr;
		auto made = createSource(type, name, sj ? sj : "");
		if (!made) {
			failed.insert(id);
			warnings.push_back("Source '" + name + "' was left out: " + made.error.message);
			continue;
		}
		rekey(sources_, *made.value, id);
		if (settings)
			for (const char *k : kFileKeys) {
				const std::string path = str(settings.get(), k);
				std::error_code ec;
				if (!path.empty() && !std::filesystem::exists(utf8Path(path), ec))
					warnings.push_back("Source '" + name + "': the file is missing: " + [&] { const auto u = utf8Path(path).filename().u8string(); return std::string(u.begin(), u.end()); }());
			}
	}
	Id firstScene;
	for (size_t i = 0; i < nScenes; ++i) {
		DataRef s(obs_data_array_item(scenesArr.get(), i));
		const std::string id = str(s.get(), "id");
		auto made = createScene(str(s.get(), "name"));
		if (!made)
			return err("collection_invalid", "A scene could not be created: " + made.error.message);
		rekey(scenes_, *made.value, id);
		std::replace(sceneOrder_.begin(), sceneOrder_.end(), *made.value, id);
		if (firstScene.empty())
			firstScene = id;
		DataArrayRef items(obs_data_get_array(s.get(), "items"));
		for (size_t j = 0, n = items ? obs_data_array_count(items.get()) : 0; j < n; ++j) {
			DataRef it(obs_data_array_item(items.get(), j));
			if (failed.count(str(it.get(), "source")))
				continue;
			auto item = addItem(id, str(it.get(), "source"));
			if (!item) {
				warnings.push_back("An item of scene '" + str(s.get(), "name") + "' could not be restored: " + item.error.message);
				continue;
			}
			ItemTransform t;
			auto num = [&](const char *k, double dflt) { return obs_data_has_user_value(it.get(), k) ? obs_data_get_double(it.get(), k) : dflt; };
			auto fin = [](double v, double dflt) { return std::isfinite(v) ? v : dflt; };
			t.posX = float(fin(num("posX", 0), 0));
			t.posY = float(fin(num("posY", 0), 0));
			t.scaleX = float(fin(num("scaleX", 1), 1));
			t.scaleY = float(fin(num("scaleY", 1), 1));
			t.rotation = float(fin(num("rotation", 0), 0));
			t.cropLeft = std::max(0, int(obs_data_get_int(it.get(), "cropLeft")));
			t.cropTop = std::max(0, int(obs_data_get_int(it.get(), "cropTop")));
			t.cropRight = std::max(0, int(obs_data_get_int(it.get(), "cropRight")));
			t.cropBottom = std::max(0, int(obs_data_get_int(it.get(), "cropBottom")));
			setTransform(*item.value, t);
			if (obs_data_has_user_value(it.get(), "visible"))
				setVisible(*item.value, obs_data_get_bool(it.get(), "visible"));
			if (obs_data_get_bool(it.get(), "locked"))
				setLocked(*item.value, true);
		}
	}
	undo_.clear(); // loading is not an edit
	redo_.clear();
	const Id target = program.empty() ? firstScene : program;
	if (!target.empty())
		return setProgramScene(target);
	return {};
}

} // namespace getup::obs
