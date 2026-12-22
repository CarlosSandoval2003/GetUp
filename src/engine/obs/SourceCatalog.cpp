#include "SourceCatalog.h"

#include <obs.h>

#include <charconv>
#include <cstdio>
#include <memory>

namespace getup::obs {

namespace {

struct KindDef {
	const char *key, *label, *upstreamId, *module;
};
// Ids confirmed against the pinned build's registered inputs (out/.../capabilities.json, P01-02).
// The three DirectShow-backed classes of PLAN 3.1 (webcam, capture card) share dshow_input.
constexpr KindDef kKinds[] = {
	{"color", "Color", "color_source_v3", "libobs"},
	{"image", "Image", "image_source", "image-source"},
	{"media", "Media file", "ffmpeg_source", "obs-ffmpeg"},
	{"text", "Text", "text_gdiplus_v3", "obs-text"},
	{"display", "Display capture", "monitor_capture", "win-capture"},
	{"window", "Window capture", "window_capture", "win-capture"},
	{"game", "Game capture", "game_capture", "win-capture"},
	{"video_device", "Webcam / capture card", "dshow_input", "win-dshow"},
};

std::string numToString(double v)
{
	char b[64];
	std::snprintf(b, sizeof b, "%.17g", v);
	return b;
}

} // namespace

std::vector<SourceKind> sourceKinds()
{
	std::vector<SourceKind> out;
	for (const KindDef &d : kKinds) {
		SourceKind k{d.key, d.label, d.upstreamId, false, {}};
		k.available = obs_source_get_display_name(d.upstreamId) != nullptr;
		if (!k.available)
			k.reason = std::string("The '") + d.module + "' module did not register " + d.upstreamId + " in this runtime.";
		out.push_back(std::move(k));
	}
	return out;
}

const SourceKind *findKind(const std::vector<SourceKind> &kinds, const std::string &key)
{
	for (const SourceKind &k : kinds)
		if (k.key == key)
			return &k;
	return nullptr;
}

Result<std::vector<PropertyDesc>> describeProperties(const Studio &studio, const Id &source)
{
	return describeProperties(studio.sourcePtr(source));
}

Result<std::vector<PropertyDesc>> describeProperties(obs_source_t *src)
{
	using R = Result<std::vector<PropertyDesc>>;
	if (!src)
		return R{std::nullopt, {"not_found", "Unknown source.", {}}};
	obs_properties_t *props = obs_source_properties(src);
	if (!props) // many sources (e.g. audio_line) simply have none
		return R{std::vector<PropertyDesc>{}, {}};

	DataRef settings(obs_source_get_settings(src));
	std::vector<PropertyDesc> out;
	for (obs_property_t *p = obs_properties_first(props); p; obs_property_next(&p)) {
		PropertyDesc d;
		d.name = obs_property_name(p);
		const char *desc = obs_property_description(p);
		d.label = desc ? desc : d.name;
		const char *longDesc = obs_property_long_description(p);
		d.description = longDesc ? longDesc : "";
		d.visible = obs_property_visible(p);
		d.enabled = obs_property_enabled(p);
		switch (obs_property_get_type(p)) {
		case OBS_PROPERTY_BOOL:
			d.type = PropType::Bool;
			d.value = obs_data_get_bool(settings.get(), d.name.c_str()) ? "true" : "false";
			break;
		case OBS_PROPERTY_INT:
			d.type = PropType::Int;
			d.min = obs_property_int_min(p);
			d.max = obs_property_int_max(p);
			d.step = obs_property_int_step(p);
			d.value = std::to_string(obs_data_get_int(settings.get(), d.name.c_str()));
			break;
		case OBS_PROPERTY_FLOAT:
			d.type = PropType::Float;
			d.min = obs_property_float_min(p);
			d.max = obs_property_float_max(p);
			d.step = obs_property_float_step(p);
			d.value = numToString(obs_data_get_double(settings.get(), d.name.c_str()));
			break;
		case OBS_PROPERTY_TEXT:
			d.type = obs_property_text_type(p) == OBS_TEXT_INFO ? PropType::Info : PropType::Text; // Info: a note, not a field
			d.value = obs_data_get_string(settings.get(), d.name.c_str());
			break;
		case OBS_PROPERTY_PATH:
			d.type = PropType::Path;
			d.value = obs_data_get_string(settings.get(), d.name.c_str());
			break;
		case OBS_PROPERTY_COLOR:
		case OBS_PROPERTY_COLOR_ALPHA:
			d.type = PropType::Color;
			d.alpha = obs_property_get_type(p) == OBS_PROPERTY_COLOR_ALPHA;
			d.value = std::to_string(static_cast<uint32_t>(obs_data_get_int(settings.get(), d.name.c_str())));
			break;
		case OBS_PROPERTY_BUTTON: d.type = PropType::Button; break;
		case OBS_PROPERTY_FONT: {
			d.type = PropType::Font;
			DataRef f(obs_data_get_obj(settings.get(), d.name.c_str()));
			if (f)
				d.value = obs_data_get_json(f.get());
			break;
		}
		case OBS_PROPERTY_EDITABLE_LIST: d.type = PropType::EditableList; break;
		case OBS_PROPERTY_FRAME_RATE: d.type = PropType::FrameRate; break;
		case OBS_PROPERTY_GROUP: d.type = PropType::Group; break;
		case OBS_PROPERTY_LIST: {
			d.type = PropType::List;
			const obs_combo_format fmt = obs_property_list_format(p);
			d.listFormat = fmt == OBS_COMBO_FORMAT_INT ? "int" : fmt == OBS_COMBO_FORMAT_FLOAT ? "float"
				       : fmt == OBS_COMBO_FORMAT_BOOL ? "bool" : "string";
			d.editableList = obs_property_list_type(p) == OBS_COMBO_TYPE_EDITABLE;
			const char *n = d.name.c_str();
			switch (fmt) {
			case OBS_COMBO_FORMAT_INT: d.value = std::to_string(obs_data_get_int(settings.get(), n)); break;
			case OBS_COMBO_FORMAT_FLOAT: d.value = numToString(obs_data_get_double(settings.get(), n)); break;
			case OBS_COMBO_FORMAT_BOOL: d.value = obs_data_get_bool(settings.get(), n) ? "true" : "false"; break;
			default: d.value = obs_data_get_string(settings.get(), n);
			}
			for (size_t i = 0, count = obs_property_list_item_count(p); i < count; ++i) {
				Choice c;
				const char *nm = obs_property_list_item_name(p, i);
				c.label = nm ? nm : "";
				switch (fmt) {
				case OBS_COMBO_FORMAT_INT: c.value = std::to_string(obs_property_list_item_int(p, i)); break;
				case OBS_COMBO_FORMAT_FLOAT: c.value = numToString(obs_property_list_item_float(p, i)); break;
				case OBS_COMBO_FORMAT_BOOL: c.value = obs_property_list_item_bool(p, i) ? "true" : "false"; break;
				default: {
					const char *sv = obs_property_list_item_string(p, i);
					c.value = sv ? sv : "";
				}
				}
				c.disabled = obs_property_list_item_disabled(p, i);
				c.placeholder = fmt == OBS_COMBO_FORMAT_STRING && (c.value.empty() || c.value == "DUMMY");
				d.choices.push_back(std::move(c));
			}
			break;
		}
		default: d.type = PropType::Unsupported; break; // shown as unsupported, never faked (PLAN 3.1)
		}
		out.push_back(std::move(d));
	}
	obs_properties_destroy(props);
	return R{std::move(out), {}};
}

Result<std::vector<Choice>> listChoices(const Studio &studio, const Id &source, const std::string &property)
{
	using R = Result<std::vector<Choice>>;
	auto props = describeProperties(studio, source);
	if (!props)
		return R{std::nullopt, props.error};
	for (const PropertyDesc &p : *props.value)
		if (p.name == property && p.type == PropType::List)
			return R{p.choices, {}};
	return R{std::nullopt, {"not_found", "The source has no list property '" + property + "'.", {}}};
}

Status setProperty(Studio &studio, const Id &source, const std::string &name, const std::string &value)
{
	return setProperty(studio.sourcePtr(source), name, value);
}

Status setProperty(obs_source_t *src, const std::string &name, const std::string &value)
{
	auto fail = [](const char *code, std::string msg) { return Status{Error{code, std::move(msg), {}}}; };
	if (!src)
		return fail("not_found", "Unknown source.");
	std::unique_ptr<obs_properties_t, decltype(&obs_properties_destroy)> props(obs_source_properties(src), &obs_properties_destroy);
	obs_property_t *p = props ? obs_properties_get(props.get(), name.c_str()) : nullptr;
	if (!p)
		return fail("not_found", "The source has no property '" + name + "'.");
	if (!obs_property_enabled(p))
		return fail("property_disabled", "This setting is not available with the current configuration.");

	DataRef settings(obs_source_get_settings(src));
	obs_data_t *d = settings.get();
	const char *n = name.c_str();
	auto parseInt = [&](long long &out) {
		auto r = std::from_chars(value.data(), value.data() + value.size(), out);
		return r.ec == std::errc() && r.ptr == value.data() + value.size();
	};
	auto parseDouble = [&](double &out) {
		auto r = std::from_chars(value.data(), value.data() + value.size(), out);
		return r.ec == std::errc() && r.ptr == value.data() + value.size();
	};
	switch (obs_property_get_type(p)) {
	case OBS_PROPERTY_BOOL:
		if (value != "true" && value != "false")
			return fail("config_invalid", "Expected true or false.");
		obs_data_set_bool(d, n, value == "true");
		break;
	case OBS_PROPERTY_INT: {
		long long v = 0;
		if (!parseInt(v) || v < obs_property_int_min(p) || v > obs_property_int_max(p))
			return fail("config_invalid", "Enter a whole number from " + std::to_string(obs_property_int_min(p)) + " to " +
							      std::to_string(obs_property_int_max(p)) + ".");
		obs_data_set_int(d, n, v);
		break;
	}
	case OBS_PROPERTY_FLOAT: {
		double v = 0;
		if (!parseDouble(v) || v < obs_property_float_min(p) || v > obs_property_float_max(p))
			return fail("config_invalid", "Enter a number from " + numToString(obs_property_float_min(p)) + " to " +
							      numToString(obs_property_float_max(p)) + ".");
		obs_data_set_double(d, n, v);
		break;
	}
	case OBS_PROPERTY_TEXT:
	case OBS_PROPERTY_PATH:
		obs_data_set_string(d, n, value.c_str());
		break;
	case OBS_PROPERTY_LIST: {
		const obs_combo_format fmt = obs_property_list_format(p);
		const bool editable = obs_property_list_type(p) == OBS_COMBO_TYPE_EDITABLE;
		bool member = false; // a stale or made-up device value must never overwrite a working configuration
		for (size_t i = 0, cnt = obs_property_list_item_count(p); i < cnt && !member; ++i) {
			if (obs_property_list_item_disabled(p, i))
				continue;
			switch (fmt) {
			case OBS_COMBO_FORMAT_INT: member = std::to_string(obs_property_list_item_int(p, i)) == value; break;
			case OBS_COMBO_FORMAT_FLOAT: member = numToString(obs_property_list_item_float(p, i)) == value; break;
			case OBS_COMBO_FORMAT_BOOL: member = (obs_property_list_item_bool(p, i) ? "true" : "false") == value; break;
			default: {
				const char *sv = obs_property_list_item_string(p, i);
				member = value == (sv ? sv : "");
			}
			}
		}
		if (!member && !(editable && fmt == OBS_COMBO_FORMAT_STRING))
			return fail("config_invalid", "That choice is not available. Refresh the list and pick again.");
		long long iv = 0;
		double dv = 0;
		switch (fmt) {
		case OBS_COMBO_FORMAT_INT:
			if (!parseInt(iv))
				return fail("config_invalid", "Expected a whole number.");
			obs_data_set_int(d, n, iv);
			break;
		case OBS_COMBO_FORMAT_FLOAT:
			if (!parseDouble(dv))
				return fail("config_invalid", "Expected a number.");
			obs_data_set_double(d, n, dv);
			break;
		case OBS_COMBO_FORMAT_BOOL: obs_data_set_bool(d, n, value == "true"); break;
		default: obs_data_set_string(d, n, value.c_str());
		}
		break;
	}
	case OBS_PROPERTY_COLOR:
	case OBS_PROPERTY_COLOR_ALPHA: {
		long long v = 0;
		if (!parseInt(v) || v < 0 || v > 0xFFFFFFFFll)
			return fail("config_invalid", "Enter a colour as 0xAABBGGRR.");
		if (obs_property_get_type(p) == OBS_PROPERTY_COLOR)
			v |= 0xFF000000ll; // no alpha channel on this property: always opaque
		obs_data_set_int(d, n, v);
		break;
	}
	case OBS_PROPERTY_FONT: {
		DataRef f(obs_data_create_from_json(value.c_str()));
		const std::string face = f ? obs_data_get_string(f.get(), "face") : "";
		const long long size = f ? obs_data_get_int(f.get(), "size") : 0;
		const long long flags = f ? obs_data_get_int(f.get(), "flags") : -1;
		if (face.empty() || size < 1 || size > 2000 || flags < 0 || flags > 15)
			return fail("config_invalid", "A font needs a name, a size from 1 to 2000 and valid style flags.");
		DataRef clean(obs_data_create()); // only the known keys: nothing else reaches the module
		obs_data_set_string(clean.get(), "face", face.c_str());
		obs_data_set_int(clean.get(), "size", size);
		obs_data_set_int(clean.get(), "flags", flags);
		const char *style = obs_data_get_string(f.get(), "style");
		obs_data_set_string(clean.get(), "style", style ? style : "");
		obs_data_set_obj(d, n, clean.get());
		break;
	}
	default:
		return fail("property_unsupported", "This kind of setting cannot be edited in GetUp yet.");
	}
	obs_property_modified(p, d); // lets the module adjust dependent settings, as OBS's own dialog does
	obs_source_update(src, d);
	return {};
}

std::vector<Choice> realChoices(const std::vector<Choice> &list)
{
	std::vector<Choice> out;
	for (const Choice &c : list)
		if (!c.placeholder)
			out.push_back(c);
	return out;
}

SelectionResolution resolveSelection(const std::string &saved, const std::vector<Choice> &current)
{
	SelectionResolution r;
	if (saved.empty() || saved == "DUMMY") // "DUMMY" is upstream's "nothing selected"
		return r;
	r.value = saved;
	r.state = SelectionState::Missing;
	for (const Choice &c : current)
		if (!c.placeholder && c.value == saved) {
			r.state = SelectionState::Present;
			r.label = c.label;
			break;
		}
	return r;
}

CaptureHealth captureHealth(const Studio &studio, const Id &source)
{
	obs_source_t *s = studio.sourcePtr(source);
	if (!s || !obs_source_active(s))
		return CaptureHealth::Inactive;
	return obs_source_get_width(s) > 0 && obs_source_get_height(s) > 0 ? CaptureHealth::Producing : CaptureHealth::NoFrames;
}

} // namespace getup::obs
