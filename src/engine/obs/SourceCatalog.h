#pragma once
#include "Studio.h"

#include <string>
#include <vector>

namespace getup::obs {

// A source class GetUp offers, mapped to the upstream libobs type id (PLAN 3.1). `available` comes
// from the runtime registration table, never from a hard-coded promise.
struct SourceKind {
	std::string key;        // stable GetUp key, used in saved projects
	std::string label;
	std::string upstreamId; // verified at runtime against obs_enum_input_types
	bool available = false;
	std::string reason;     // why it is unavailable (module missing); empty when available
};
std::vector<SourceKind> sourceKinds();
const SourceKind *findKind(const std::vector<SourceKind> &kinds, const std::string &key);

enum class PropType { Bool, Int, Float, Text, Path, List, Color, Button, Font, EditableList, FrameRate, Group, Info, Unsupported };

struct Choice {
	std::string label;
	std::string value; // string form of the libobs value (string/int/float/bool lists alike)
	bool disabled = false;
	// "[Select a display]"-style entry upstream puts first in a list (value "" or "DUMMY"): not a target.
	bool placeholder = false;
};

struct PropertyDesc {
	std::string name, label, description;
	PropType type = PropType::Unsupported;
	bool visible = true, enabled = true;
	double min = 0, max = 0, step = 0; // Int/Float only
	std::vector<Choice> choices;       // List only
	std::string listFormat;            // "string" | "int" | "float" | "bool"
	std::string value;                 // current setting, string form ("true"/"false" for Bool; Color: the 0xAABBGGRR number; Font: the font object as JSON {face,size,style,flags})
	bool alpha = false;                // Color only: the property carries an alpha channel
	bool editableList = false;         // List only: free text allowed besides the choices
};

// Typed descriptors of a live source's properties. Device and window lists are queried from the
// module at call time and can be slow (DirectShow); call sparingly, never from a render callback.
Result<std::vector<PropertyDesc>> describeProperties(const Studio &studio, const Id &source);
Result<std::vector<PropertyDesc>> describeProperties(obs_source_t *source); // sources the Studio does not own (audio filters)

// Sets one property of a live source from its string form (as PropertyDesc::value / Choice::value).
// Validates against the live property (type, enabled, int/float range, list membership), runs the
// module's own "modified" callback so dependent settings follow (OBS properties-dialog behavior),
// then updates the source. Bool/Int/Float/Text/Path/List/Color/Font; other types -> property_unsupported.
Status setProperty(Studio &studio, const Id &source, const std::string &name, const std::string &value);
Status setProperty(obs_source_t *source, const std::string &name, const std::string &value);

// --- P02-03 selection identity -------------------------------------------------------------

enum class SelectionState { Unset, Present, Missing };
struct SelectionResolution {
	SelectionState state = SelectionState::Unset;
	std::string value; // always the saved value: a missing device never erases the configuration
	std::string label; // current label when Present
};
// Resolve a saved stable value (device path, window "title:class:exe", monitor id) against the
// freshly enumerated list. Labels are translated/changing and are never used for matching.
SelectionResolution resolveSelection(const std::string &savedValue, const std::vector<Choice> &current);
// The real targets of a list: placeholders removed.
std::vector<Choice> realChoices(const std::vector<Choice> &list);

// Current choices of one list property (monitor_id, window, video_device_id, ...). Queries the module,
// so it may block (DirectShow). It runs on the owner thread: libobs does not document these calls as
// thread-safe, so async delivery stays a UI-adapter concern until that is verified. Unknown property -> not_found.
Result<std::vector<Choice>> listChoices(const Studio &studio, const Id &source, const std::string &property);

enum class CaptureHealth { Inactive, NoFrames, Producing };
// Inactive: libobs is not rendering the source (not in the program tree). NoFrames: it is, but it
// has produced no frame size yet (target missing or closed, device busy). Producing: frames have
// a size. libobs cannot tell a protected-content black frame from real content (documented gap).
CaptureHealth captureHealth(const Studio &studio, const Id &source);

} // namespace getup::obs
