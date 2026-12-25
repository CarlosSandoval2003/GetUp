#include "Studio.h"

#include "Redact.h"
#include "Utf8.h"
#include "Uuid.h"

#include <obs.h>
#include <graphics/matrix4.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <set>

namespace getup::obs {

namespace {
constexpr size_t kMaxScenes = 500, kMaxSources = 2000, kMaxItems = 5000; // of a collection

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

// Corners of the item's box (unit square through the item's box transform), canvas pixels. Zero while the source has no size.
void readCorners(obs_sceneitem_t *it, Point (&out)[4])
{
	matrix4 m;
	obs_sceneitem_get_box_transform(it, &m);
	const float unit[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
	for (int i = 0; i < 4; ++i) {
		vec3 in, v;
		vec3_set(&in, unit[i][0], unit[i][1], 0.0f);
		vec3_transform(&v, &in, &m);
		out[i] = {v.x, v.y};
	}
}

Point centerOf(const Point (&c)[4]) { return {(c[0].x + c[3].x) / 2, (c[0].y + c[3].y) / 2}; }

void shiftPos(obs_sceneitem_t *it, float dx, float dy)
{
	vec2 pos;
	obs_sceneitem_get_pos(it, &pos);
	pos.x += dx;
	pos.y += dy;
	obs_sceneitem_set_pos(it, &pos);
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
	releasePrepared();
	obs_set_output_source(0, nullptr); // program channel stops referencing the scene first
	if (tall_)
		obs_canvas_set_channel(tall_.get(), 0, nullptr);
	tallTransition_.reset();
	transition_.reset();
	transitionType_ = kCutTransition;
	durationMs_ = 300;
	undo_.clear();
	redo_.clear();
	items_.clear();
	scenes_.clear();
	tall_.reset(); // after its scenes
	filters_.clear();
	sources_.clear();
	sceneOrder_.clear();
	program_.clear();
	preview_.clear();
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
	scenes_[id] = SceneRec{std::move(scene), name};
	sceneOrder_.push_back(id);
	if (tall_)
		buildVertical(id);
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
	scenes_[nid] = SceneRec{std::move(copy), name, it->second.layout};
	sceneOrder_.push_back(nid);
	syncItems(nid);
	const SceneInfo from = scene(id), to = scene(nid); // the same items in the same order
	for (size_t i = 0; i < std::min(from.items.size(), to.items.size()); ++i)
		items_.at(to.items[i].id).tall = tallState(from.items[i].id);
	if (tall_)
		buildVertical(nid);
	return R{nid, {}};
}

Status Studio::deleteScene(const Id &id)
{
	REQUIRE_OWNER();
	// The scene itself waits in the history with its items and their ids, so the older entries about them still work after an undo.
	struct Kept { SceneRec scene; std::map<Id, ItemRec> items; std::ptrdiff_t place = 0; };
	auto kept = std::make_shared<Kept>();
	auto take = [this, id, kept]() -> Status {
		auto it = scenes_.find(id);
		if (it == scenes_.end())
			return err("not_found", "Unknown scene.");
		if (id == program_)
			return err("scene_active", "The scene on air cannot be deleted; switch to another scene first.");
		if (id == preview_)
			preview_.clear();
		if (id == prepared_)
			releasePrepared();
		dropVertical(id); // its arrangement waits in the items
		for (auto i = items_.begin(); i != items_.end();) {
			const auto next = std::next(i);
			if (i->second.scene == id)
				kept->items.insert(items_.extract(i));
			i = next;
		}
		kept->scene = std::move(it->second);
		scenes_.erase(it);
		const auto at = std::find(sceneOrder_.begin(), sceneOrder_.end(), id);
		kept->place = at - sceneOrder_.begin();
		sceneOrder_.erase(at);
		return {};
	};
	auto put = [this, id, kept]() -> Status {
		scenes_[id] = std::move(kept->scene);
		items_.merge(kept->items);
		sceneOrder_.insert(sceneOrder_.begin() + std::min(kept->place, std::ptrdiff_t(sceneOrder_.size())), id);
		return tall_ ? buildVertical(id) : Status{};
	};
	if (Status s = take(); !s.ok())
		return s;
	std::set<Id> sources;
	for (const auto &[item, rec] : kept->items)
		sources.insert(rec.source);
	push({put, take, std::move(sources)});
	return {};
}

Status Studio::moveScene(const Id &id, Move m)
{
	REQUIRE_OWNER();
	auto it = std::find(sceneOrder_.begin(), sceneOrder_.end(), id);
	if (it == sceneOrder_.end())
		return err("not_found", "Unknown scene.");
	const auto pos = it - sceneOrder_.begin();
	const auto last = std::ptrdiff_t(sceneOrder_.size()) - 1;
	const auto to = m == Move::Up ? std::max<std::ptrdiff_t>(pos - 1, 0)
			: m == Move::Down ? std::min(pos + 1, last)
			: m == Move::Top  ? 0
					  : last;
	if (to != pos) {
		sceneOrder_.erase(it);
		sceneOrder_.insert(sceneOrder_.begin() + to, id);
	}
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
	DataRef settings(settingsJson.empty() ? obs_data_create() : obs_data_create_from_json(settingsJson.c_str()));
	if (!settings)
		return R{std::nullopt, {"config_invalid", "Source settings are not valid JSON.", {}}};
	// The module's "Automatic" is BitBlt for every program it does not know, and games and emulators freeze in it (measured).
	if (typeId == "window_capture" && !obs_data_has_user_value(settings.get(), "method"))
		obs_data_set_int(settings.get(), "method", 2); // METHOD_WGC, Windows Graphics Capture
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
	for (auto f = filters_.begin(); f != filters_.end();)
		f = f->second.parent == id ? filters_.erase(f) : std::next(f);
	sources_.erase(it);
	dropOrphans(); // the history that held them is gone
	return {};
}

// ---- filters --------------------------------------------------------------------------------

std::vector<FilterType> Studio::filterTypes(const Id &sourceId) const
{
	std::vector<FilterType> out;
	obs_source_t *src = sourcePtr(sourceId);
	if (!src)
		return out;
	const uint32_t have = obs_source_get_output_flags(src);
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &id); ++i) {
		const uint32_t f = obs_get_source_output_flags(id);
		if (f & (OBS_SOURCE_DEPRECATED | OBS_SOURCE_CAP_DISABLED))
			continue;
		const bool video = (f & OBS_SOURCE_VIDEO) && (have & OBS_SOURCE_VIDEO), audio = !(f & OBS_SOURCE_VIDEO) && (f & OBS_SOURCE_AUDIO) && (have & OBS_SOURCE_AUDIO);
		if (video || audio) {
			const char *name = obs_source_get_display_name(id);
			out.push_back({id, name ? name : id, audio});
		}
	}
	return out;
}

Result<Id> Studio::addFilter(const Id &sourceId, const std::string &typeId, const std::string &name)
{
	using R = Result<Id>;
	if (!rt_.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	auto it = sources_.find(sourceId);
	if (it == sources_.end())
		return R{std::nullopt, {"not_found", "Unknown source.", {}}};
	bool ok = false;
	for (const FilterType &t : filterTypes(sourceId))
		ok |= t.id == typeId;
	if (!ok)
		return R{std::nullopt, {"filter_unsupported", "That filter cannot be added to this source.", {}}};
	if (name.empty())
		return R{std::nullopt, {"config_invalid", "A filter needs a name.", {}}};
	SourceRef filter(obs_source_create_private(typeId.c_str(), name.c_str(), nullptr));
	if (!filter)
		return R{std::nullopt, {"filter_failed", "libobs could not create the filter.", {}}};
	obs_source_filter_add(it->second.source.get(), filter.get());
	const Id id = newUuid();
	filters_[id] = FilterRec{std::move(filter), sourceId, typeId};
	return R{id, {}};
}

Status Studio::removeFilter(const Id &id)
{
	REQUIRE_OWNER();
	auto it = filters_.find(id);
	if (it == filters_.end())
		return err("not_found", "Unknown filter.");
	if (obs_source_t *parent = sourcePtr(it->second.parent))
		obs_source_filter_remove(parent, it->second.filter.get());
	filters_.erase(it);
	return {};
}

Status Studio::moveFilter(const Id &id, Move m)
{
	REQUIRE_OWNER();
	auto it = filters_.find(id);
	if (it == filters_.end())
		return err("not_found", "Unknown filter.");
	if (m != Move::Up && m != Move::Down)
		return err("config_invalid", "Filters move one step up or down.");
	// libobs: a filter renders the one at the next higher index, so higher = applied earlier, and MOVE_UP goes that way.
	obs_source_filter_set_order(sourcePtr(it->second.parent), it->second.filter.get(), m == Move::Up ? OBS_ORDER_MOVE_UP : OBS_ORDER_MOVE_DOWN);
	return {};
}

Status Studio::setFilterEnabled(const Id &id, bool enabled)
{
	REQUIRE_OWNER();
	auto it = filters_.find(id);
	if (it == filters_.end())
		return err("not_found", "Unknown filter.");
	obs_source_set_enabled(it->second.filter.get(), enabled);
	return {};
}

Status Studio::renameFilter(const Id &id, const std::string &name)
{
	REQUIRE_OWNER();
	auto it = filters_.find(id);
	if (it == filters_.end())
		return err("not_found", "Unknown filter.");
	if (name.empty())
		return err("config_invalid", "A filter needs a name.");
	obs_source_set_name(it->second.filter.get(), name.c_str());
	return {};
}

Status Studio::resetFilter(const Id &id)
{
	REQUIRE_OWNER();
	auto it = filters_.find(id);
	if (it == filters_.end())
		return err("not_found", "Unknown filter.");
	DataRef empty(obs_data_create());
	obs_source_reset_settings(it->second.filter.get(), empty.get());
	return {};
}

std::vector<FilterInfo> Studio::filters(const Id &sourceId) const
{
	std::vector<FilterInfo> out;
	obs_source_t *src = sourcePtr(sourceId);
	if (!src)
		return out;
	struct Ctx { const Studio *self; std::vector<FilterInfo> *out; } ctx{this, &out};
	obs_source_enum_filters(
		src,
		[](obs_source_t *, obs_source_t *filter, void *p) {
			auto *c = static_cast<Ctx *>(p);
			for (const auto &[id, rec] : c->self->filters_)
				if (rec.filter.get() == filter) {
					const uint32_t f = obs_source_get_output_flags(filter);
					c->out->push_back({id, rec.typeId, obs_source_get_name(filter), obs_source_enabled(filter), !(f & OBS_SOURCE_VIDEO)});
					break;
				}
		},
		&ctx);
	return out;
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
	if (auto src = sources_.find(source); src != sources_.end())
		src->second.attached = true;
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
	dropOrphans();
}

void Studio::dropOrphans()
{
	std::set<Id> used, keep;
	for (const auto &[id, item] : items_)
		used.insert(item.source);
	for (const auto *history : {&undo_, &redo_})
		for (const Command &c : *history)
			keep.insert(c.sources.begin(), c.sources.end());
	for (auto it = sources_.begin(); it != sources_.end();) {
		const bool inScene = used.count(it->first) > 0;
		if (!it->second.attached || inScene || keep.count(it->first)) {
			rest(it->second, it->second.attached && !inScene);
			++it;
			continue;
		}
		for (auto f = filters_.begin(); f != filters_.end();)
			f = f->second.parent == it->first ? filters_.erase(f) : std::next(f);
		it = sources_.erase(it);
	}
}

// A camera is open while its source exists. The user sees it as removed, so it is switched off until an undo brings it back.
void Studio::rest(SourceRec &rec, bool on)
{
	const bool media = rec.typeId == "ffmpeg_source";
	if (rec.resting == on || (!media && rec.typeId != "dshow_input"))
		return;
	obs_source_t *src = rec.source.get();
	DataRef settings(obs_source_get_settings(src));
	if (media) { // without a name it closes the file, which could not be moved or deleted until then
		if (on) {
			rec.restingFile = obs_data_get_string(settings.get(), "local_file");
			rec.restingInput = obs_data_get_string(settings.get(), "input");
		}
		DataRef change(obs_data_create());
		obs_data_set_string(change.get(), "local_file", on ? "" : rec.restingFile.c_str());
		obs_data_set_string(change.get(), "input", on ? "" : rec.restingInput.c_str());
		obs_source_update(src, change.get());
		rec.resting = on;
		return;
	}
	if (on && !obs_data_get_bool(settings.get(), "active")) // it was off already, and stays so if it comes back
		return;
	calldata_t cd = {};
	calldata_set_bool(&cd, "active", !on);
	proc_handler_call(obs_source_get_proc_handler(src), "activate", &cd);
	calldata_free(&cd);
	rec.resting = on;
}

Result<Id> Studio::addItem(const Id &anyScene, const Id &sourceId)
{
	using R = Result<Id>;
	if (!rt_.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	const Id id = newUuid(), sceneId = horizontalOf(anyScene);
	if (Status s = attachItem(id, sceneId, sourceId, nullptr); !s.ok())
		return R{std::nullopt, s.error};
	auto state = std::make_shared<ItemPair>(); // filled in when it is undone
	push({[this, id, state] { return detachItem(id, state.get()); },
	      [this, id, sceneId, sourceId, state] { return attachItem(id, sceneId, sourceId, state.get()); }, {sourceId}});
	return R{id, {}};
}

Status Studio::removeItem(const Id &either)
{
	REQUIRE_OWNER();
	const Id id = horizontalOf(either);
	auto rec = items_.find(id);
	if (rec == items_.end())
		return err("not_found", "Unknown item.");
	const Id sceneId = rec->second.scene, sourceId = rec->second.source;
	auto state = std::make_shared<ItemPair>();
	if (Status s = detachItem(id, state.get()); !s.ok())
		return s;
	push({[this, id, sceneId, sourceId, state] { return attachItem(id, sceneId, sourceId, state.get()); },
	      [this, id, state] { return detachItem(id, state.get()); }, {sourceId}});
	return {};
}

// Adds the source to the scene under a GetUp item id; `state` (if given) is applied afterwards.
Status Studio::attachOne(const Id &id, const Id &sceneId, const Id &sourceId, const ItemState *state)
{
	auto sc = scenes_.find(sceneId);
	auto src = sources_.find(sourceId);
	if (sc == scenes_.end() || src == sources_.end())
		return err("not_found", "Unknown scene or source.");
	obs_sceneitem_t *p = obs_scene_add(sc->second.scene.get(), src->second.source.get()); // owned by the scene
	if (!p)
		return err("scene_failed", "libobs could not add the source to the scene.");
	items_[id] = ItemRec{sceneId, sourceId, obs_sceneitem_get_id(p)};
	src->second.attached = true;
	if (state) {
		writeTransform(p, state->transform);
		obs_sceneitem_set_visible(p, state->visible);
		obs_sceneitem_set_locked(p, state->locked);
		obs_sceneitem_set_order_position(p, state->order);
		items_[id].off = state->off;
	} else if (isVertical(id)) {
		obs_sceneitem_set_visible(p, obs_sceneitem_visible(itemPtr(horizontalOf(id))));
	}
	return {};
}

// In both formats, or only ready for the vertical one while that is off.
Status Studio::attachItem(const Id &id, const Id &sceneId, const Id &sourceId, const ItemPair *state)
{
	if (Status s = attachOne(id, sceneId, sourceId, state ? &state->wide : nullptr); !s.ok())
		return s;
	const std::optional<ItemState> tall = state ? state->tall : std::nullopt;
	if (!tall_) {
		items_.at(id).tall = tall;
		return {};
	}
	if (Status s = attachOne(verticalOf(id), verticalOf(sceneId), sourceId, tall ? &*tall : nullptr); !s.ok()) {
		detachItem(id, nullptr);
		return s;
	}
	if (!tall || tall->waiting)
		placeVertical(id);
	return {};
}

// Removes the item from its scene in both formats, saving its state first so attachItem can restore it.
Status Studio::detachItem(const Id &id, ItemPair *saved)
{
	obs_sceneitem_t *p = itemPtr(id);
	if (!p)
		return err("not_found", "Unknown item.");
	if (saved)
		*saved = {readState(p), tallState(id)};
	if (obs_sceneitem_t *v = itemPtr(verticalOf(id)))
		obs_sceneitem_remove(v);
	obs_sceneitem_remove(p);
	items_.erase(verticalOf(id));
	items_.erase(id);
	return {};
}

Studio::Command Studio::stateCommand(const Id &id, const ItemState &before, const ItemState &after)
{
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
	return {setter(before), setter(after), {}, isVertical(id) ? Format::Vertical : Format::Horizontal};
}

// Applies an edit and records its inverse. `apply` must be callable again for redo/undo.
Status Studio::edit(const Id &id, const std::function<void(obs_sceneitem_t *)> &apply)
{
	obs_sceneitem_t *p = itemPtr(id);
	if (!p)
		return err("not_found", "Unknown item.");
	const ItemState before = readState(p);
	apply(p);
	push(stateCommand(id, before, readState(p)));
	return {};
}

Status Studio::setVisible(const Id &either, bool visible)
{
	REQUIRE_OWNER();
	const Id id = horizontalOf(either);
	if (!itemPtr(either))
		return err("not_found", "Unknown item.");
	struct Eyes { bool wide, tall, off; };
	auto write = [this, id](Eyes e) -> Status {
		obs_sceneitem_t *p = itemPtr(id), *v = itemPtr(verticalOf(id));
		if (!p)
			return err("not_found", "Item no longer exists.");
		obs_sceneitem_set_visible(p, e.wide);
		if (v) {
			obs_sceneitem_set_visible(v, e.tall);
			items_.at(verticalOf(id)).off = e.off;
		} else if (auto &t = items_.at(id).tall) {
			t->visible = e.tall;
			t->off = e.off;
		}
		return {};
	};
	obs_sceneitem_t *v = itemPtr(verticalOf(id));
	const auto &kept = items_.at(id).tall;
	Eyes was{obs_sceneitem_visible(itemPtr(id)), v ? obs_sceneitem_visible(v) : !kept || kept->visible, v ? items_.at(verticalOf(id)).off : kept && kept->off}, now = was;
	if (isVertical(either)) {
		now.tall = visible;
		now.off = !visible;
	} else {
		now.wide = visible;
		now.tall = visible && !was.off;
	}
	write(now);
	push({[write, was] { return write(was); }, [write, now] { return write(now); }, {}, isVertical(either) ? Format::Vertical : Format::Both});
	return {};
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

Status Studio::arrangeItem(const Id &id, Arrange how)
{
	REQUIRE_OWNER();
	obs_sceneitem_t *p = itemPtr(id);
	if (!p)
		return err("not_found", "Unknown item.");
	if (obs_sceneitem_locked(p))
		return err("item_locked", "The item is locked; unlock it to move or resize it.");
	obs_video_info ovi{};
	obs_source_t *src = obs_sceneitem_get_source(p);
	const ItemTransform cur = readTransform(p);
	const int cw = int(obs_source_get_width(src)) - cur.cropLeft - cur.cropRight;
	const int ch = int(obs_source_get_height(src)) - cur.cropTop - cur.cropBottom;
	if (cw <= 0 || ch <= 0)
		return err("size_unknown", "The source has no picture size yet (or the crop leaves nothing), so it cannot be arranged.");
	if (!obs_get_video_info(&ovi))
		return err("engine_failed", "The canvas size is not available.");
	const float canvasW = float(isVertical(id) ? kVerticalWidth : ovi.base_width), canvasH = float(isVertical(id) ? kVerticalHeight : ovi.base_height);

	return edit(id, [&](obs_sceneitem_t *q) {
		ItemTransform t = readTransform(q);
		Point before[4];
		readCorners(q, before);
		const bool flipX = t.scaleX < 0, flipY = t.scaleY < 0;
		switch (how) {
		case Arrange::FlipH:
		case Arrange::FlipV: {
			if (how == Arrange::FlipH)
				t.scaleX = -t.scaleX;
			else
				t.scaleY = -t.scaleY;
			writeTransform(q, t);
			Point after[4];
			readCorners(q, after);
			const Point a = centerOf(before), b = centerOf(after); // flipping must not move the picture
			shiftPos(q, a.x - b.x, a.y - b.y);
			return;
		}
		case Arrange::Fit:
		case Arrange::Stretch: {
			const float sx = how == Arrange::Stretch ? canvasW / cw : std::min(canvasW / cw, canvasH / ch);
			const float sy = how == Arrange::Stretch ? canvasH / ch : sx;
			t.rotation = 0;
			t.scaleX = flipX ? -sx : sx;
			t.scaleY = flipY ? -sy : sy;
			// A flipped axis is anchored at its far edge.
			t.posX = (canvasW - cw * sx) / 2 + (flipX ? cw * sx : 0);
			t.posY = (canvasH - ch * sy) / 2 + (flipY ? ch * sy : 0);
			writeTransform(q, t);
			return;
		}
		default: {
			const Point c = centerOf(before);
			shiftPos(q, how == Arrange::CenterV ? 0 : canvasW / 2 - c.x, how == Arrange::CenterH ? 0 : canvasH / 2 - c.y);
			return;
		}
		}
	});
}

Status Studio::setTransformLive(const Id &id, const ItemTransform &t)
{
	REQUIRE_OWNER();
	obs_sceneitem_t *p = itemPtr(id);
	if (!p)
		return err("not_found", "Unknown item.");
	if (obs_sceneitem_locked(p))
		return err("item_locked", "The item is locked; unlock it to move or resize it.");
	if (t.scaleX == 0 || t.scaleY == 0 || t.cropLeft < 0 || t.cropTop < 0 || t.cropRight < 0 || t.cropBottom < 0)
		return err("config_invalid", "Scale must be non-zero and crop values non-negative.");
	writeTransform(p, t);
	return {};
}

Status Studio::commitTransform(const Id &id, const ItemTransform &beforeT)
{
	REQUIRE_OWNER();
	obs_sceneitem_t *p = itemPtr(id);
	if (!p)
		return err("not_found", "Unknown item.");
	ItemState after = readState(p), before = after;
	before.transform = beforeT;
	const ItemTransform &a = after.transform;
	if (std::memcmp(&a, &beforeT, sizeof a) == 0)
		return {};
	push(stateCommand(id, before, after));
	return {};
}

// ---- program --------------------------------------------------------------------------------

std::vector<TransitionType> transitionTypes()
{
	std::vector<TransitionType> out;
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_transition_types(i, &id); ++i)
		out.push_back({id, obs_source_get_display_name(id) ? obs_source_get_display_name(id) : id});
	return out;
}

Status Studio::ensureTransition()
{
	if (transition_)
		return {};
	transition_.reset(obs_source_create_private(transitionType_.c_str(), "GetUp program transition", nullptr));
	if (!transition_)
		return err("transition_unsupported", "The transition '" + transitionType_ + "' could not be created.");
	return {};
}

Status Studio::setTransition(const std::string &typeId, int durationMs)
{
	REQUIRE_OWNER();
	if (durationMs > 20000)
		return err("config_invalid", "A transition lasts at most 20 seconds.");
	if (!typeId.empty() && typeId != transitionType_) {
		bool known = false;
		for (const TransitionType &t : transitionTypes())
			known |= t.id == typeId;
		if (!known)
			return err("transition_unsupported", "Unknown transition type.");
		SourceRef next(obs_source_create_private(typeId.c_str(), "GetUp program transition", nullptr));
		if (!next)
			return err("transition_unsupported", "The transition '" + typeId + "' could not be created.");
		if (!program_.empty()) { // on air: the new transition takes over showing the current scene
			obs_transition_set(next.get(), obs_scene_get_source(scenes_.at(program_).scene.get()));
			obs_set_output_source(0, next.get());
		}
		transition_ = std::move(next);
		transitionType_ = typeId;
	}
	if (durationMs >= 0)
		durationMs_ = durationMs;
	return {};
}

Status Studio::setProgramScene(const Id &id)
{
	REQUIRE_OWNER();
	auto it = scenes_.find(id);
	if (it == scenes_.end())
		return err("not_found", "Unknown scene.");
	// Same arrangement as the OBS frontend: a transition source owns channel 0 and scenes are its
	// inputs. Swapping the channel's scene directly dropped ~20 ms of audio at the cut (measured).
	obs_source_t *scene = obs_scene_get_source(it->second.scene.get());
	const bool first = program_.empty();
	settle(); // the captures were waited for
	if (Status st = ensureTransition(); !st.ok()) {
		releasePrepared();
		return st;
	}
	if (first) {
		obs_transition_set(transition_.get(), scene);
		obs_set_output_source(0, transition_.get());
	} else {
		const int ms = transitionType_ == kCutTransition ? 0 : durationMs_;
		obs_transition_start(transition_.get(), OBS_TRANSITION_MODE_AUTO, uint32_t(ms), scene); // false = already on it
	}
	if (tall_ && id != program_)
		cutVertical(program_, id, transitionType_ == kCutTransition ? 0 : durationMs_);
	program_ = id;
	releasePrepared(); // after the transition took the scene, so its captures never stop in between
	return {};
}

Status Studio::prepareScene(const Id &id)
{
	REQUIRE_OWNER();
	if (!id.empty() && !scenes_.count(id))
		return err("not_found", "Unknown scene.");
	if (id == prepared_)
		return {};
	releasePrepared();
	for (const Id &either : {id, verticalOf(id)})
		if (obs_source_t *scene = sceneSource(either))
			obs_source_inc_showing(scene); // libobs keeps the count right when items change meanwhile
	prepared_ = id;
	return {};
}

void Studio::releasePrepared()
{
	for (const Id &either : {prepared_, verticalOf(prepared_)})
		if (obs_source_t *scene = sceneSource(either))
			obs_source_dec_showing(scene);
	prepared_.clear();
}

bool Studio::preparedReady() const
{
	if (prepared_ == program_)
		return true;
	for (const auto &[id, item] : items_) {
		// The item's own flag: off air, libobs puts off hiding a source that has sound, so its active tree still lists it.
		if (horizontalOf(item.scene) != prepared_ || !obs_sceneitem_visible(itemPtr(id)))
			continue;
		const SourceRec &s = sources_.at(item.source);
		if ((s.typeId == "monitor_capture" || s.typeId == "window_capture" || s.typeId == "game_capture") && obs_source_get_base_width(s.source.get()) == 0)
			return false;
	}
	return true;
}

Status Studio::setPreviewScene(const Id &id)
{
	REQUIRE_OWNER();
	if (!id.empty() && !scenes_.count(id))
		return err("not_found", "Unknown scene.");
	preview_ = id;
	return {};
}

Status Studio::transitionToProgram()
{
	REQUIRE_OWNER();
	if (preview_.empty())
		return err("no_preview", "Studio Mode has no preview scene.");
	if (preview_ == program_)
		return err("same_scene", "The preview and the program show the same scene: pick another scene in Preview first.");
	const Id next = preview_, old = program_;
	if (Status st = setProgramScene(next); !st.ok())
		return st;
	preview_ = old; // swap: the scene that just left the air is ready to be edited
	return {};
}

obs_source_t *Studio::sceneSource(const Id &id) const
{
	auto it = scenes_.find(id);
	return it == scenes_.end() ? nullptr : obs_scene_get_source(it->second.scene.get());
}

// ---- the vertical format ---------------------------------------------------------------------

Status Studio::setVertical(bool on)
{
	REQUIRE_OWNER();
	if (on == vertical())
		return {};
	const Id held = prepared_; // it is held in both formats
	if (on) {
		obs_video_info ovi{};
		if (!obs_get_video_info(&ovi))
			return err("engine_failed", "The video pipeline is not running.");
		ovi.base_width = ovi.output_width = kVerticalWidth;
		ovi.base_height = ovi.output_height = kVerticalHeight;
		// Not a private one: obs_reset_video passes over those, and they keep a picture that it has already freed.
		CanvasRef canvas(obs_canvas_create("GetUp vertical", &ovi, ACTIVATE | EPHEMERAL));
		if (!canvas || !obs_canvas_get_video(canvas.get()))
			return err("vertical_failed", "The graphics card could not make the vertical picture.");
		releasePrepared();
		tall_ = std::move(canvas);
		for (const Id &id : sceneOrder_)
			buildVertical(id);
		if (!program_.empty())
			cutVertical({}, program_, 0);
		return prepareScene(held);
	}
	if (obs_canvas_video_active(tall_.get()))
		return err("vertical_active", "Stop what is streaming or recording in vertical first.");
	releasePrepared();
	for (auto *history : {&undo_, &redo_})
		std::erase_if(*history, [](const Command &c) { return c.format == Format::Vertical; });
	obs_canvas_set_channel(tall_.get(), 0, nullptr);
	tallTransition_.reset();
	for (const Id &id : sceneOrder_)
		dropVertical(id);
	tall_.reset();
	return prepareScene(held);
}

Status Studio::videoChanged()
{
	REQUIRE_OWNER();
	obs_video_info ovi{}, tall{};
	if (!tall_ || !obs_get_video_info(&ovi) || !obs_canvas_get_video_info(tall_.get(), &tall))
		return {};
	tall.fps_num = ovi.fps_num;
	tall.fps_den = ovi.fps_den;
	return obs_canvas_reset_video(tall_.get(), &tall) ? Status{} : err("vertical_failed", "The vertical picture could not take the new frame rate. Turn it off and on.");
}

std::optional<ItemState> Studio::tallState(const Id &id) const
{
	const auto v = items_.find(verticalOf(id));
	if (v == items_.end())
		return items_.at(id).tall;
	ItemState s = readState(itemPtr(v->first));
	s.off = v->second.off;
	s.waiting = v->second.waiting;
	return s;
}

Status Studio::buildVertical(const Id &sceneId)
{
	const Id vid = verticalOf(sceneId);
	scenes_[vid].scene.reset(obs_canvas_scene_create(tall_.get(), vid.c_str()));
	std::vector<std::pair<int, Id>> order; // as it was left; what is new to this format goes on top
	for (const auto &[id, item] : items_)
		if (item.scene == sceneId)
			order.emplace_back(item.tall ? item.tall->order : int(kMaxItems) + obs_sceneitem_get_order_position(itemPtr(id)), id);
	std::sort(order.begin(), order.end());
	for (const auto &[place, id] : order) {
		const ItemRec &item = items_.at(id);
		if (Status s = attachOne(verticalOf(id), vid, item.source, item.tall ? &*item.tall : nullptr); !s.ok())
			return s;
	}
	for (const auto &[place, id] : order) // once all are there: the place of the game depends on whether there is a camera
		if (const auto &tall = items_.at(id).tall; !tall || tall->waiting)
			placeVertical(id);
	return {};
}

// Of the vertical side of a scene only the arrangement stays, in the items of the horizontal one.
void Studio::dropVertical(const Id &sceneId)
{
	for (auto &[id, item] : items_)
		if (item.scene == sceneId)
			item.tall = tallState(id);
	std::erase_if(items_, [&](const auto &i) { return i.second.scene == verticalOf(sceneId); });
	scenes_.erase(verticalOf(sceneId));
}

// Where the scene's layout wants an item that nobody has placed yet. The camera and the game (what is captured) have a place of their own;
// the rest goes where it is over the horizontal picture.
// shortcut: a rotated camera or game is put straight; keep the angle when someone streams with a camera on its side.
void Studio::placeVertical(const Id &id)
{
	ItemRec &rec = items_.at(verticalOf(id));
	obs_sceneitem_t *p = itemPtr(id), *v = itemPtr(verticalOf(id));
	Id camera, game;
	int best = 0;
	for (const ItemInfo &i : scene(horizontalOf(rec.scene)).items) {
		static const std::map<std::string, int> kGames{{"ffmpeg_source", 1}, {"monitor_capture", 2}, {"window_capture", 3}, {"game_capture", 4}};
		const std::string &type = sources_.at(i.sourceId).typeId;
		if (type == "dshow_input" && (camera.empty() || i.visible))
			camera = i.id;
		const auto rank = kGames.find(type);
		if (const int r = rank == kGames.end() ? 0 : rank->second + (i.visible ? 10 : 0); r > best) {
			best = r;
			game = i.id;
		}
	}
	const Layout layout = scenes_.at(horizontalOf(rec.scene)).layout;
	const float w = kVerticalWidth, h = kVerticalHeight, third = h / 3; // TikTok's chat covers the lower third
	Rect gameBox{0, 0, w, h}, cameraBox{0, 0, w, h};
	bool fillGame = layout != Layout::WholeGame, fillCamera = true;
	if (!camera.empty() && !game.empty()) {
		cameraBox.h = third;
		if (layout == Layout::CameraAbove)
			gameBox = {0, third, w, h - third};
		else if (layout == Layout::WholeGame)
			gameBox = {0, third, w, third};
		else {
			cameraBox = {w / 4, h / 8, w / 2, w / 2}; // under the name of the channel
			fillCamera = false;
		}
	}

	obs_source_t *src = obs_sceneitem_get_source(p);
	ItemTransform t = readTransform(p);
	const int cw = int(obs_source_get_width(src)) - t.cropLeft - t.cropRight, ch = int(obs_source_get_height(src)) - t.cropTop - t.cropBottom;
	rec.waiting = cw <= 0 || ch <= 0;
	const bool slot = id == camera || id == game;
	if (slot) {
		const Rect &box = id == camera ? cameraBox : gameBox;
		const bool fill = id == camera ? fillCamera : fillGame;
		if (id == game && !camera.empty()) // never over the camera
			if (const int under = obs_sceneitem_get_order_position(itemPtr(verticalOf(camera))); under < obs_sceneitem_get_order_position(v))
				obs_sceneitem_set_order_position(v, under);
		const vec2 size{{{box.w, box.h}}};
		obs_sceneitem_set_bounds(v, &size);
		obs_sceneitem_set_bounds_crop(v, fill);
		obs_sceneitem_set_bounds_type(v, !rec.waiting ? OBS_BOUNDS_NONE : fill ? OBS_BOUNDS_SCALE_OUTER : OBS_BOUNDS_SCALE_INNER);
		if (rec.waiting) {
			t.posX = box.x;
			t.posY = box.y;
		} else {
			const Placement at = placeIn(cw, ch, box, fill);
			t.cropLeft += at.cutX;
			t.cropRight += at.cutX;
			t.cropTop += at.cutY;
			t.cropBottom += at.cutY;
			t.posX = at.x + (t.scaleX < 0 ? (cw - 2 * at.cutX) * at.scale : 0); // a flipped axis is anchored at its far edge
			t.posY = at.y + (t.scaleY < 0 ? (ch - 2 * at.cutY) * at.scale : 0);
			t.scaleX = t.scaleX < 0 ? -at.scale : at.scale;
			t.scaleY = t.scaleY < 0 ? -at.scale : at.scale;
		}
		t.rotation = 0;
		return writeTransform(v, t);
	}
	obs_video_info ovi{};
	if (rec.waiting || !obs_get_video_info(&ovi))
		return;
	obs_sceneitem_defer_update_begin(p); // libobs works out the box of a new item, or of a new size, only at the next frame
	obs_sceneitem_defer_update_end(p);
	Point corners[4];
	readCorners(p, corners);
	const Rect box = boundsOf(corners);
	const bool cover = box.w >= ovi.base_width * 0.9f && box.h >= ovi.base_height * 0.9f; // a background or a frame
	const float k = cover ? std::max(w / box.w, h / box.h) : w / ovi.base_width;
	const Point c = box.center(), to = cover ? Point{w / 2, h / 2} : Point{c.x * k, c.y / ovi.base_height * h};
	t.posX = to.x + (t.posX - c.x) * k;
	t.posY = to.y + (t.posY - c.y) * k;
	t.scaleX *= k;
	t.scaleY *= k;
	writeTransform(v, t);
}

bool Studio::settle()
{
	bool more = false;
	std::vector<Id> late;
	for (const auto &[id, item] : items_)
		if (item.waiting)
			late.push_back(id);
	for (const Id &id : late) {
		obs_source_t *src = sources_.at(items_.at(id).source).source.get();
		if (obs_source_get_width(src) > 0 && obs_source_get_height(src) > 0)
			placeVertical(horizontalOf(id));
		else
			more |= obs_source_showing(src);
	}
	return more;
}

Status Studio::arrangeVertical(const Id &either, Layout layout)
{
	REQUIRE_OWNER();
	const Id id = horizontalOf(either);
	if (!scenes_.count(id) || !tall_)
		return err("not_found", "The vertical format is off, or the scene is gone.");
	struct Look { Layout layout; std::vector<std::pair<Id, ItemState>> items; };
	auto look = [this, id] {
		Look l{scenes_.at(id).layout, {}};
		for (const ItemInfo &i : scene(verticalOf(id)).items) // from the bottom up, so putting each at its place gives the order back
			l.items.emplace_back(i.id, readState(itemPtr(i.id)));
		return l;
	};
	auto put = [this, id](const Look &l) -> Status {
		if (!scenes_.count(id))
			return err("not_found", "The scene no longer exists.");
		scenes_.at(id).layout = l.layout;
		for (const auto &[item, s] : l.items)
			if (obs_sceneitem_t *v = itemPtr(item)) {
				writeTransform(v, s.transform);
				obs_sceneitem_set_order_position(v, s.order);
			}
		return {};
	};
	const Look before = look();
	scenes_.at(id).layout = layout;
	for (const auto &[item, s] : before.items)
		if (!s.locked)
			placeVertical(horizontalOf(item));
	push({[put, before] { return put(before); }, [put, after = look()] { return put(after); }, {}, Format::Vertical});
	return {};
}

// The same scene in the vertical canvas, with the transition of the program: one for each cut, so it always has its type and settings.
void Studio::cutVertical(const Id &from, const Id &to, int ms)
{
	const bool video = transitionType_ == "obs_stinger_transition"; // made for the horizontal picture
	DataRef settings(transition_ && !video ? obs_source_get_settings(transition_.get()) : nullptr);
	SourceRef next(obs_source_create_private(video ? "fade_transition" : transitionType_.c_str(), "GetUp vertical transition", settings.get()));
	obs_source_t *old = sceneSource(verticalOf(from)), *scene = sceneSource(verticalOf(to));
	obs_transition_set(next.get(), old ? old : scene);
	obs_canvas_set_channel(tall_.get(), 0, next.get());
	if (old)
		obs_transition_start(next.get(), OBS_TRANSITION_MODE_AUTO, uint32_t(ms), scene);
	tallTransition_ = std::move(next);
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
	dropOrphans();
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
	else if (s.error.code == "scene_active")
		redo_.push_back(std::move(c)); // it works once another scene is on air
	dropOrphans();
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
		info.sourceWidth = obs_source_get_width(obs_sceneitem_get_source(p));
		info.sourceHeight = obs_source_get_height(obs_sceneitem_get_source(p));
		readCorners(p, info.corners);
	}
	return info;
}

ItemInfo Studio::itemInfo(const Id &id) const
{
	return items_.count(id) ? describe(id) : ItemInfo{};
}

SceneInfo Studio::scene(const Id &sid) const
{
	const auto rec = scenes_.find(sid);
	if (rec == scenes_.end())
		return {};
	SceneInfo info{sid, rec->second.name, {}};
	std::vector<std::pair<int, Id>> ordered;
	for (const auto &[iid, ir] : items_)
		if (ir.scene == sid)
			if (obs_sceneitem_t *p = itemPtr(iid))
				ordered.emplace_back(obs_sceneitem_get_order_position(p), iid);
	std::sort(ordered.begin(), ordered.end());
	for (const auto &o : ordered)
		info.items.push_back(describe(o.second));
	return info;
}

std::vector<SceneInfo> Studio::scenes() const
{
	std::vector<SceneInfo> out;
	for (const Id &sid : sceneOrder_)
		out.push_back(scene(sid));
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
	if (id == kTransitionSourceId)
		return transition_.get();
	if (auto f = filters_.find(id); f != filters_.end())
		return f->second.filter.get();
	auto it = sources_.find(id);
	return it == sources_.end() ? nullptr : it->second.source.get();
}

// ---- persistence ----------------------------------------------------------------------------

namespace {
bool validId(const std::string &s) { return !s.empty() && s.size() <= 64 && !isVertical(s); }

// Settings keys that name a file on disk in the stock sources (image, media, text from file, luma/stinger files).
const char *const kFileKeys[] = {"file", "local_file", "path"};

std::string str(obs_data_t *d, const char *k) { const char *v = obs_data_get_string(d, k); return v ? v : ""; }

void writeItem(obs_data_t *d, const ItemState &s)
{
	obs_data_set_bool(d, "visible", s.visible);
	obs_data_set_bool(d, "locked", s.locked);
	const ItemTransform &t = s.transform;
	obs_data_set_double(d, "posX", t.posX);
	obs_data_set_double(d, "posY", t.posY);
	obs_data_set_double(d, "scaleX", t.scaleX);
	obs_data_set_double(d, "scaleY", t.scaleY);
	obs_data_set_double(d, "rotation", t.rotation);
	obs_data_set_int(d, "cropLeft", t.cropLeft);
	obs_data_set_int(d, "cropTop", t.cropTop);
	obs_data_set_int(d, "cropRight", t.cropRight);
	obs_data_set_int(d, "cropBottom", t.cropBottom);
}

ItemState parseItem(obs_data_t *d, int order)
{
	ItemState s;
	ItemTransform &t = s.transform;
	auto num = [&](const char *k, double dflt) {
		const double v = obs_data_has_user_value(d, k) ? obs_data_get_double(d, k) : dflt;
		return float(std::isfinite(v) ? v : dflt);
	};
	t.posX = num("posX", 0);
	t.posY = num("posY", 0);
	t.scaleX = num("scaleX", 1);
	t.scaleY = num("scaleY", 1);
	t.rotation = num("rotation", 0);
	t.cropLeft = std::max(0, int(obs_data_get_int(d, "cropLeft")));
	t.cropTop = std::max(0, int(obs_data_get_int(d, "cropTop")));
	t.cropRight = std::max(0, int(obs_data_get_int(d, "cropRight")));
	t.cropBottom = std::max(0, int(obs_data_get_int(d, "cropBottom")));
	if (t.scaleX == 0 || t.scaleY == 0)
		t = {};
	s.visible = !obs_data_has_user_value(d, "visible") || obs_data_get_bool(d, "visible");
	s.locked = obs_data_get_bool(d, "locked");
	s.order = order;
	return s;
}
} // namespace

std::string Studio::exportJson() const
{
	DataRef root(obs_data_create());
	obs_data_set_int(root.get(), "version", 1);
	obs_data_set_bool(root.get(), "vertical", vertical());
	obs_data_set_string(root.get(), "program", (prepared_.empty() ? program_ : prepared_).c_str()); // a scene about to go on air counts as on air
	{
		DataRef t(obs_data_create());
		obs_data_set_string(t.get(), "type", transitionType_.c_str());
		obs_data_set_int(t.get(), "durationMs", durationMs_);
		if (transition_) {
			DataRef settings(obs_source_get_settings(transition_.get()));
			obs_data_set_obj(t.get(), "settings", settings.get());
		}
		obs_data_set_obj(root.get(), "transition", t.get());
	}
	DataArrayRef scenes(obs_data_array_create()), sources(obs_data_array_create());
	for (const SceneInfo &sc : this->scenes()) {
		DataRef s(obs_data_create());
		obs_data_set_string(s.get(), "id", sc.id.c_str());
		obs_data_set_string(s.get(), "name", sc.name.c_str());
		obs_data_set_int(s.get(), "verticalLayout", int(scenes_.at(sc.id).layout));
		DataArrayRef items(obs_data_array_create());
		for (const ItemInfo &it : sc.items) {
			DataRef i(obs_data_create());
			obs_data_set_string(i.get(), "source", it.sourceId.c_str());
			writeItem(i.get(), {it.transform, it.visible, it.locked});
			if (const auto tall = tallState(it.id)) {
				DataRef v(obs_data_create());
				writeItem(v.get(), *tall);
				obs_data_set_int(v.get(), "order", tall->order);
				obs_data_set_bool(v.get(), "off", tall->off);
				obs_data_set_bool(v.get(), "waiting", tall->waiting);
				obs_data_set_obj(i.get(), "vertical", v.get());
			}
			obs_data_array_push_back(items.get(), i.get());
		}
		obs_data_set_array(s.get(), "items", items.get());
		obs_data_array_push_back(scenes.get(), s.get());
	}
	std::set<Id> used; // a source that only the history holds was removed by the user
	for (const auto &[id, item] : items_)
		used.insert(item.source);
	for (const auto &[id, rec] : sources_) {
		if (!used.count(id))
			continue;
		DataRef s(obs_data_create());
		obs_data_set_string(s.get(), "id", id.c_str());
		obs_data_set_string(s.get(), "name", obs_source_get_name(rec.source.get()));
		obs_data_set_string(s.get(), "typeId", rec.typeId.c_str());
		DataRef settings(obs_source_get_settings(rec.source.get()));
		obs_data_set_obj(s.get(), "settings", settings.get());
		DataArrayRef fl(obs_data_array_create());
		for (const FilterInfo &f : filters(id)) {
			DataRef fd(obs_data_create());
			obs_data_set_string(fd.get(), "id", f.id.c_str());
			obs_data_set_string(fd.get(), "typeId", f.typeId.c_str());
			obs_data_set_string(fd.get(), "name", f.name.c_str());
			obs_data_set_bool(fd.get(), "enabled", f.enabled);
			DataRef fs(obs_source_get_settings(filters_.at(f.id).filter.get()));
			obs_data_set_obj(fd.get(), "settings", fs.get());
			obs_data_array_push_back(fl.get(), fd.get());
		}
		obs_data_set_array(s.get(), "filters", fl.get());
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
	std::set<std::string> sourceIds, sceneIds, used;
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
			used.insert(str(it.get(), "source"));
		}
	}
	const std::string program = str(root.get(), "program");
	if (!program.empty() && !sceneIds.count(program))
		return err("collection_invalid", "The program scene of the collection does not exist.");

	// -- build
	clearAll();
	if (DataRef t(obs_data_get_obj(root.get(), "transition")); t) {
		const int ms = obs_data_has_user_value(t.get(), "durationMs") ? int(std::clamp<long long>(obs_data_get_int(t.get(), "durationMs"), 0, 20000)) : -1;
		Status st = setTransition(str(t.get(), "type"), ms);
		if (st.ok())
			if (DataRef settings(obs_data_get_obj(t.get(), "settings")); settings && ensureTransition().ok())
				obs_source_update(transition_.get(), settings.get());
		if (!st.ok())
			warnings.push_back("The saved transition could not be restored (using Cut): " + st.error.message);
	}
	std::set<std::string> failed;
	auto rekey = [](auto &map, const Id &from, const Id &to) {
		auto node = map.extract(from);
		node.key() = to;
		map.insert(std::move(node));
	};
	for (size_t i = 0; i < nSources; ++i) {
		DataRef s(obs_data_array_item(sourcesArr.get(), i));
		const std::string id = str(s.get(), "id"), name = str(s.get(), "name"), type = str(s.get(), "typeId");
		if (!used.count(id)) // older files also have the removed ones, and creating a camera opens it
			continue;
		DataRef settings(obs_data_get_obj(s.get(), "settings"));
		const char *sj = settings ? obs_data_get_json(settings.get()) : nullptr;
		auto made = createSource(type, name, sj ? sj : "");
		if (!made) {
			failed.insert(id);
			warnings.push_back("Source '" + name + "' was left out: " + made.error.message);
			continue;
		}
		rekey(sources_, *made.value, id);
		DataArrayRef fl(obs_data_get_array(s.get(), "filters"));
		for (size_t k = 0, n = fl ? obs_data_array_count(fl.get()) : 0; k < n; ++k) {
			DataRef fd(obs_data_array_item(fl.get(), k));
			auto f = addFilter(id, str(fd.get(), "typeId"), str(fd.get(), "name"));
			if (!f) {
				warnings.push_back("Filter '" + str(fd.get(), "name") + "' of source '" + name + "' was left out: " + f.error.message);
				continue;
			}
			obs_source_t *fsrc = filters_.at(*f.value).filter.get();
			if (DataRef fs(obs_data_get_obj(fd.get(), "settings")); fs)
				obs_source_update(fsrc, fs.get());
			if (obs_data_has_user_value(fd.get(), "enabled"))
				obs_source_set_enabled(fsrc, obs_data_get_bool(fd.get(), "enabled"));
		}
		if (settings)
			for (const char *k : kFileKeys) {
				const std::string path = str(settings.get(), k);
				std::error_code ec;
				if (!path.empty() && !std::filesystem::exists(fromUtf8(path), ec))
					warnings.push_back("Source '" + name + "': the file is missing: " + toUtf8(fromUtf8(path).filename()));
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
		if (const auto layout = obs_data_get_int(s.get(), "verticalLayout"); layout >= 0 && layout <= int(Layout::WholeGame))
			scenes_.at(id).layout = Layout(layout);
		DataArrayRef items(obs_data_get_array(s.get(), "items"));
		int order = 0;
		for (size_t j = 0, n = items ? obs_data_array_count(items.get()) : 0; j < n; ++j) {
			DataRef it(obs_data_array_item(items.get(), j));
			if (failed.count(str(it.get(), "source")))
				continue;
			ItemPair state{parseItem(it.get(), order++), std::nullopt};
			if (DataRef v(obs_data_get_obj(it.get(), "vertical")); v) {
				state.tall = parseItem(v.get(), int(std::clamp<long long>(obs_data_get_int(v.get(), "order"), 0, kMaxItems)));
				state.tall->off = obs_data_get_bool(v.get(), "off");
				state.tall->waiting = obs_data_get_bool(v.get(), "waiting");
			}
			if (Status st = attachItem(newUuid(), id, str(it.get(), "source"), &state); !st.ok())
				warnings.push_back("An item of scene '" + str(s.get(), "name") + "' could not be restored: " + st.error.message);
		}
	}
	if (obs_data_get_bool(root.get(), "vertical"))
		if (Status st = setVertical(true); !st.ok())
			warnings.push_back("The vertical format was left off: " + st.error.message);
	const Id target = program.empty() ? firstScene : program;
	if (!target.empty())
		return setProgramScene(target);
	return {};
}

} // namespace getup::obs
