#include "Audio.h"

#include "Redact.h"
#include "Uuid.h"

#include <obs.h>
#include <obs-audio-controls.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace getup::obs {

namespace {

int64_t nowMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

float clampDb(float v) { return std::isnan(v) || v < kSilenceDb ? kSilenceDb : v; } // also maps -inf

} // namespace

AudioMixer::Strip::~Strip()
{
	if (!source)
		return;
	obs_set_output_source(spec.channel, nullptr);
	for (const Filter &f : filters)
		obs_source_filter_remove(source.get(), f.source.get());
}

AudioMixer::AudioMixer(ObsRuntime &runtime) : rt_(runtime) {}

AudioMixer::~AudioMixer()
{
	strips_.clear(); // each strip releases its meter, then its source
	// A WASAPI source is destroyed on libobs' queue and joins its capture threads: they must be gone before obs_shutdown.
	for (int i = 0; i < 5; ++i)
		obs_wait_for_destroy_queue();
}

Status AudioMixer::err(const char *code, std::string msg) const
{
	return Status{Error{code, getup::redactSecrets(msg), {}}};
}

AudioMixer::Strip *AudioMixer::find(const std::string &key) const
{
	for (const auto &s : strips_)
		if (s->spec.key == key)
			return s.get();
	return nullptr;
}

#define REQUIRE_OWNER()                                                                  \
	if (!rt_.onOwnerThread())                                                        \
	return err("wrong_thread", "Engine calls must run on the thread that created the runtime.")

Status AudioMixer::addStrip(const StripSpec &spec)
{
	REQUIRE_OWNER();
	if (spec.key.empty() || spec.label.empty() || spec.channel < 1 || spec.channel >= MAX_CHANNELS)
		return err("config_invalid", "An audio strip needs a key, a label and an output channel from 1 to 63.");
	if (find(spec.key))
		return err("config_invalid", "An audio strip with that key already exists.");
	for (const auto &s : strips_)
		if (s->spec.channel == spec.channel)
			return err("config_invalid", "That output channel is already used by another strip.");
	if (!(obs_get_source_output_flags(spec.typeId.c_str()) & OBS_SOURCE_AUDIO))
		return err("source_unsupported", "'" + spec.typeId + "' is not an audio source in this runtime (is the win-wasapi module loaded?).");
	auto s = std::make_unique<Strip>();
	s->spec = spec;
	s->info.key = spec.key;
	s->info.label = spec.label;
	strips_.push_back(std::move(s));
	return {};
}

void AudioMixer::onLevels(void *meter, const float *magnitude, const float *peak, const float *)
{
	auto *m = static_cast<Meter *>(meter);
	for (int i = 0; i < 2; ++i) {
		m->magnitude[i].store(clampDb(magnitude[i]), std::memory_order_relaxed);
		m->peak[i].store(clampDb(peak[i]), std::memory_order_relaxed);
	}
	m->lastMs.store(nowMs(), std::memory_order_release);
}

void AudioMixer::teardown(Strip &s)
{
	if (s.source)
		obs_set_output_source(s.spec.channel, nullptr);
	s.volmeter.reset(); // synchronous: no callback runs after this returns
	s.meter.reset();
	if (s.source) // detach before the deferred destroy, which would otherwise clear the parent of a re-used filter
		for (const Filter &f : s.filters)
			obs_source_filter_remove(s.source.get(), f.source.get());
	s.source.reset();
}

Status AudioMixer::build(Strip &s)
{
	DataRef settings(obs_data_create());
	obs_data_set_string(settings.get(), s.spec.property.c_str(), s.info.deviceId.c_str());
	if (s.spec.property == "window")
		obs_data_set_int(settings.get(), "priority", 2); // follow the executable, not the window class or title
	s.source.reset(obs_source_create_private(s.spec.typeId.c_str(), s.spec.label.c_str(), settings.get()));
	if (!s.source)
		return err("source_failed", "libobs could not create the audio source '" + s.spec.typeId + "'.");
	applyMix(s);
	for (const Filter &f : s.filters)
		obs_source_filter_add(s.source.get(), f.source.get());
	s.meter = std::make_unique<Meter>();
	s.volmeter.reset(obs_volmeter_create(OBS_FADER_LOG));
	if (!s.volmeter || !obs_volmeter_attach_source(s.volmeter.get(), s.source.get())) {
		teardown(s);
		return err("meter_failed", "libobs could not attach a level meter to the audio source.");
	}
	obs_volmeter_add_callback(s.volmeter.get(), &AudioMixer::onLevels, s.meter.get());
	obs_set_output_source(s.spec.channel, s.source.get());
	return {};
}

void AudioMixer::applyMix(Strip &s)
{
	obs_source_t *src = s.source.get();
	if (!src)
		return; // Off: the values are kept and applied when the strip is switched on
	obs_source_set_muted(src, s.info.muted);
	obs_source_set_volume(src, s.info.volumeDb <= kFaderMinDb ? 0.0f : obs_db_to_mul(s.info.volumeDb));
	obs_source_set_audio_mixers(src, s.info.monitor == Monitor::Only ? 0u : uint32_t(s.info.tracks));
	obs_source_set_balance_value(src, (s.info.balance + 1.0f) / 2.0f);
	obs_source_set_sync_offset(src, int64_t(s.info.syncMs) * 1000000);
	obs_source_set_monitoring_enabled(src, s.info.monitor != Monitor::Off);
}

Status AudioMixer::setBalance(const std::string &key, float balance)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	if (!(balance >= -1.0f && balance <= 1.0f))
		return err("config_invalid", "Balance goes from full left to full right.");
	s->info.balance = balance;
	applyMix(*s);
	return {};
}

Status AudioMixer::setSyncMs(const std::string &key, int ms)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	if (ms < kSyncMinMs || ms > kSyncMaxMs)
		return err("config_invalid", "The sync offset must be between -950 and 20000 ms.");
	s->info.syncMs = ms;
	applyMix(*s);
	return {};
}

Status AudioMixer::setMonitor(const std::string &key, Monitor mode)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	if (mode != Monitor::Off && !obs_audio_monitoring_available())
		return err("monitor_unavailable", "Audio monitoring is not available on this system.");
	s->info.monitor = mode;
	applyMix(*s);
	return {};
}

Status AudioMixer::setDevice(const std::string &key, const std::string &deviceId)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	if (deviceId.size() > 512 || std::any_of(deviceId.begin(), deviceId.end(), [](unsigned char c) { return c < 0x20; }))
		return err("config_invalid", "The device id is not valid.");
	if (deviceId.empty()) {
		teardown(*s);
		s->info.deviceId.clear();
		s->info.state = DeviceState::Off;
		return {};
	}
	s->info.deviceId = deviceId;
	if (s->source) {
		DataRef d(obs_data_create());
		obs_data_set_string(d.get(), s->spec.property.c_str(), deviceId.c_str());
		obs_source_update(s->source.get(), d.get()); // the module restarts its capture on the new device
	} else if (Status st = build(*s); !st.ok()) {
		s->info.deviceId.clear();
		return st;
	}
	s->info.state = DeviceState::Present;
	checkDevices();
	return {};
}

Status AudioMixer::setMuted(const std::string &key, bool muted)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	s->info.muted = muted; // kept while Off: it applies when the strip is switched on
	if (s->source)
		obs_source_set_muted(s->source.get(), muted);
	return {};
}

Status AudioMixer::setTracks(const std::string &key, int mask)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	if (mask < 1 || mask > 63)
		return err("config_invalid", "A strip must be mixed into at least one of the six tracks.");
	s->info.tracks = mask; // kept while Off: it applies when the strip is switched on
	applyMix(*s);
	return {};
}

Status AudioMixer::setVolumeDb(const std::string &key, float db)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	if (std::isnan(db))
		return err("config_invalid", "The volume is not a number.");
	db = std::min(db, kFaderMaxDb);
	s->info.volumeDb = db <= kFaderMinDb ? kFaderMinDb : db;
	if (s->source)
		obs_source_set_volume(s->source.get(), db <= kFaderMinDb ? 0.0f : obs_db_to_mul(db));
	return {};
}

Status AudioMixer::restart(const std::string &key)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	if (!s->source)
		return err("strip_off", "Choose a device first.");
	teardown(*s);
	if (Status st = build(*s); !st.ok()) {
		s->info.state = DeviceState::Off;
		s->info.deviceId.clear();
		return st;
	}
	checkDevices();
	return {};
}

Result<std::vector<AudioDevice>> AudioMixer::devices(const std::string &key) const
{
	using R = Result<std::vector<AudioDevice>>;
	if (!rt_.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	const Strip *s = find(key);
	if (!s)
		return R{std::nullopt, {"not_found", "Unknown audio strip.", {}}};
	// Properties of the type itself: no source instance is needed, so this also works while the strip is Off.
	std::unique_ptr<obs_properties_t, decltype(&obs_properties_destroy)> props(obs_get_source_properties(s->spec.typeId.c_str()), &obs_properties_destroy);
	obs_property_t *p = props ? obs_properties_get(props.get(), s->spec.property.c_str()) : nullptr;
	if (!p || obs_property_get_type(p) != OBS_PROPERTY_LIST || obs_property_list_format(p) != OBS_COMBO_FORMAT_STRING)
		return R{std::nullopt, {"no_device_list", "This audio source has no device list.", {}}};
	std::vector<AudioDevice> out;
	for (size_t i = 0, n = obs_property_list_item_count(p); i < n; ++i) {
		const char *name = obs_property_list_item_name(p, i), *value = obs_property_list_item_string(p, i);
		if (value && *value)
			out.push_back({name && *name ? name : value, value});
	}
	return R{std::move(out), {}};
}

void AudioMixer::checkDevices()
{
	if (!rt_.onOwnerThread())
		return;
	for (auto &s : strips_) {
		if (!s->source)
			continue;
		auto list = devices(s->spec.key);
		if (!list) // a type without a device list is simply present
			continue;
		const std::string &want = s->info.deviceId;
		// "default" follows Windows' default device: it exists as long as the module lists any device.
		const bool found = want == "default" ? !list.value->empty()
							: std::any_of(list.value->begin(), list.value->end(), [&](const AudioDevice &d) {
								  // An application's window title changes while it runs: match its executable ("title:class:exe").
								  if (s->spec.property == "window")
									  return d.value.substr(d.value.rfind(':') + 1) == want.substr(want.rfind(':') + 1);
								  return d.value == want;
							  });
		s->info.state = found ? DeviceState::Present : DeviceState::Missing;
	}
}

std::pair<AudioMixer::Strip *, size_t> AudioMixer::findFilter(const Id &filter) const
{
	for (const auto &s : strips_)
		for (size_t i = 0; i < s->filters.size(); ++i)
			if (s->filters[i].id == filter)
				return {s.get(), i};
	return {nullptr, 0};
}

std::vector<FilterType> AudioMixer::filterTypes() const
{
	std::vector<FilterType> out;
	const char *id = nullptr;
	for (size_t i = 0; obs_enum_filter_types(i, &id); ++i) {
		const uint32_t f = obs_get_source_output_flags(id);
		if ((f & (OBS_SOURCE_DEPRECATED | OBS_SOURCE_CAP_DISABLED | OBS_SOURCE_VIDEO)) || !(f & OBS_SOURCE_AUDIO))
			continue;
		const char *name = obs_source_get_display_name(id);
		out.push_back({id, name ? name : id, true});
	}
	return out;
}

Result<Id> AudioMixer::addFilter(const std::string &key, const std::string &typeId, const std::string &name)
{
	using R = Result<Id>;
	if (!rt_.onOwnerThread())
		return R{std::nullopt, {"wrong_thread", "Engine calls must run on the thread that created the runtime.", {}}};
	Strip *s = find(key);
	if (!s)
		return R{std::nullopt, {"not_found", "Unknown audio strip.", {}}};
	const auto types = filterTypes();
	if (std::none_of(types.begin(), types.end(), [&](const FilterType &t) { return t.id == typeId; }))
		return R{std::nullopt, {"filter_unsupported", "That filter cannot be added to an audio input.", {}}};
	if (name.empty() || s->filters.size() >= 32)
		return R{std::nullopt, {"config_invalid", name.empty() ? "A filter needs a name." : "An input takes at most 32 filters.", {}}};
	SourceRef filter(obs_source_create_private(typeId.c_str(), name.c_str(), nullptr));
	if (!filter)
		return R{std::nullopt, {"filter_failed", "libobs could not create the filter.", {}}};
	if (s->source)
		obs_source_filter_add(s->source.get(), filter.get());
	const Id id = newUuid();
	s->filters.push_back({id, typeId, std::move(filter)});
	return R{id, {}};
}

Status AudioMixer::removeFilter(const Id &filter)
{
	REQUIRE_OWNER();
	const auto [s, i] = findFilter(filter);
	if (!s)
		return err("not_found", "Unknown filter.");
	if (s->source)
		obs_source_filter_remove(s->source.get(), s->filters[i].source.get());
	s->filters.erase(s->filters.begin() + ptrdiff_t(i));
	return {};
}

Status AudioMixer::moveFilter(const Id &filter, Move move)
{
	REQUIRE_OWNER();
	const auto [s, i] = findFilter(filter);
	if (!s)
		return err("not_found", "Unknown filter.");
	if (move != Move::Up && move != Move::Down)
		return err("config_invalid", "Filters move one step up or down.");
	const size_t j = move == Move::Up ? i - 1 : i + 1;
	if (j >= s->filters.size()) // i - 1 wraps past the end for the first one
		return {};
	if (s->source)
		obs_source_filter_set_order(s->source.get(), s->filters[i].source.get(), move == Move::Up ? OBS_ORDER_MOVE_UP : OBS_ORDER_MOVE_DOWN);
	std::swap(s->filters[i], s->filters[j]);
	return {};
}

Status AudioMixer::setFilterEnabled(const Id &filter, bool enabled)
{
	REQUIRE_OWNER();
	obs_source_t *f = filterPtr(filter);
	if (!f)
		return err("not_found", "Unknown filter.");
	obs_source_set_enabled(f, enabled);
	return {};
}

Status AudioMixer::renameFilter(const Id &filter, const std::string &name)
{
	REQUIRE_OWNER();
	obs_source_t *f = filterPtr(filter);
	if (!f)
		return err("not_found", "Unknown filter.");
	if (name.empty())
		return err("config_invalid", "A filter needs a name.");
	obs_source_set_name(f, name.c_str());
	return {};
}

Status AudioMixer::resetFilter(const Id &filter)
{
	REQUIRE_OWNER();
	obs_source_t *f = filterPtr(filter);
	if (!f)
		return err("not_found", "Unknown filter.");
	DataRef empty(obs_data_create());
	obs_source_reset_settings(f, empty.get());
	return {};
}

obs_source_t *AudioMixer::filterPtr(const Id &filter) const
{
	const auto [s, i] = findFilter(filter);
	return s ? s->filters[i].source.get() : nullptr;
}

std::vector<FilterInfo> AudioMixer::filters(const std::string &key) const
{
	std::vector<FilterInfo> out;
	if (const Strip *s = find(key))
		for (const Filter &f : s->filters)
			out.push_back({f.id, f.typeId, obs_source_get_name(f.source.get()), obs_source_enabled(f.source.get()), true});
	return out;
}

std::string AudioMixer::exportFilters(const std::string &key) const
{
	DataRef root(obs_data_create());
	obs_data_array_t *list = obs_data_array_create();
	if (const Strip *s = find(key))
		for (const Filter &f : s->filters) {
			DataRef o(obs_data_create()), settings(obs_source_get_settings(f.source.get()));
			obs_data_set_string(o.get(), "type", f.typeId.c_str());
			obs_data_set_string(o.get(), "name", obs_source_get_name(f.source.get()));
			obs_data_set_bool(o.get(), "enabled", obs_source_enabled(f.source.get()));
			obs_data_set_obj(o.get(), "settings", settings.get());
			obs_data_array_push_back(list, o.get());
		}
	obs_data_set_array(root.get(), "filters", list);
	obs_data_array_release(list);
	return obs_data_get_json(root.get());
}

Status AudioMixer::importFilters(const std::string &key, const std::string &json)
{
	REQUIRE_OWNER();
	Strip *s = find(key);
	if (!s)
		return err("not_found", "Unknown audio strip.");
	while (!s->filters.empty())
		removeFilter(s->filters.back().id);
	DataRef root(obs_data_create_from_json(json.c_str()));
	obs_data_array_t *list = root ? obs_data_get_array(root.get(), "filters") : nullptr;
	size_t skipped = 0;
	for (size_t i = 0, n = list ? obs_data_array_count(list) : 0; i < n; ++i) {
		DataRef o(obs_data_array_item(list, i));
		auto added = addFilter(key, obs_data_get_string(o.get(), "type"), obs_data_get_string(o.get(), "name"));
		if (!added) {
			++skipped;
			continue;
		}
		obs_source_t *f = filterPtr(*added.value);
		if (DataRef settings{obs_data_get_obj(o.get(), "settings")})
			obs_source_update(f, settings.get());
		obs_source_set_enabled(f, obs_data_get_bool(o.get(), "enabled"));
	}
	obs_data_array_release(list);
	return skipped ? err("filter_unsupported", std::to_string(skipped) + " saved audio filter(s) are not available and were left out.") : Status{};
}

std::vector<AudioDevice> AudioMixer::monitorDevices() const
{
	std::vector<AudioDevice> out{{"Windows default", "default"}};
	if (rt_.onOwnerThread())
		obs_enum_audio_monitoring_devices(
			[](void *list, const char *name, const char *id) {
				static_cast<std::vector<AudioDevice> *>(list)->push_back({name, id});
				return true;
			},
			&out);
	return out;
}

Status AudioMixer::setMonitorDevice(const std::string &id, const std::string &name)
{
	REQUIRE_OWNER();
	if (id.empty() || id.size() > 512 || !obs_set_audio_monitoring_device(name.empty() ? id.c_str() : name.c_str(), id.c_str()))
		return err("monitor_unavailable", "That monitoring device cannot be used.");
	return {};
}

std::vector<StripInfo> AudioMixer::strips() const
{
	std::vector<StripInfo> out;
	for (const auto &s : strips_)
		out.push_back(s->info);
	return out;
}

Levels AudioMixer::levels(const std::string &key) const
{
	Levels l;
	const Strip *s = find(key);
	if (!s || !s->meter)
		return l;
	for (int i = 0; i < 2; ++i) {
		l.magnitudeDb[i] = s->meter->magnitude[i].load(std::memory_order_relaxed);
		l.peakDb[i] = s->meter->peak[i].load(std::memory_order_relaxed);
	}
	l.receiving = nowMs() - s->meter->lastMs.load(std::memory_order_acquire) < 1000;
	l.channels = obs_volmeter_get_nr_channels(s->volmeter.get());
	if (l.channels == 1) { // mono input is played on both sides
		l.magnitudeDb[1] = l.magnitudeDb[0];
		l.peakDb[1] = l.peakDb[0];
	}
	return l;
}

} // namespace getup::obs
