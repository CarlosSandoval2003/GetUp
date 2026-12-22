#pragma once
#include "ObsRefs.h"
#include "ObsRuntime.h"
#include "Studio.h" // Status

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace getup::obs {

inline constexpr float kSilenceDb = -100.0f; // what libobs' -inf reads as; the meter floor
inline constexpr float kFaderMinDb = -60.0f; // at or below this the fader means "-inf" (gain 0)
inline constexpr float kFaderMaxDb = 12.0f;
inline constexpr int kSyncMinMs = -950, kSyncMaxMs = 20000; // OBS's range

enum class Monitor { Off, Only, Both }; // Only: heard here, left out of recordings and streams

struct StripSpec {
	std::string key, label; // key is stable ("desktop", "mic"); label is shown
	std::string typeId;     // libobs input type that has an audio output, e.g. wasapi_output_capture
	int channel = 0;        // libobs output channel (1-63; 0 is the program video channel)
	// The list property that picks what to capture: "window" for per-application capture.
	std::string property = "device_id";
};

struct AudioDevice {
	std::string label;
	std::string value; // "default" or the endpoint id the module understands
};

enum class DeviceState {
	Off,     // no source exists: nothing is captured
	Present, // the chosen device (or any device, for "default") is in the module's current list
	Missing, // saved choice not in the current list; the module keeps retrying every 3 s by itself
};

struct StripInfo {
	std::string key, label, deviceId; // deviceId empty when Off
	DeviceState state = DeviceState::Off;
	bool muted = false;
	float volumeDb = 0; // kFaderMinDb or lower means -inf
	int tracks = 1;     // bit i = this strip is mixed into audio track i+1 (1-63); what a multitrack recording splits on
	float balance = 0;  // -1 left, 0 center, 1 right
	int syncMs = 0;     // delay added to this input (negative: advance)
	Monitor monitor = Monitor::Off;
};

// What the UI reads at ~30 Hz. Filled from atomics written by libobs' audio thread.
struct Levels {
	float magnitudeDb[2] = {kSilenceDb, kSilenceDb}; // RMS-like level after the fader
	float peakDb[2] = {kSilenceDb, kSilenceDb};
	int channels = 0;        // source channel count (a mono source is mirrored into both entries)
	bool receiving = false;  // the volume meter got audio within the last second
};

// Global audio inputs (OBS "Desktop Audio" / "Mic/Aux"): each is a private libobs source set on an output
// channel, so libobs mixes it into track 1 and every recording/stream picks it up. A strip with no device
// owns no source, so nothing is captured. Owner-thread only. libobs' volume-meter callbacks only write
// atomics; the owner thread reads them. Create after ObsRuntime, destroy before it.
class AudioMixer {
public:
	explicit AudioMixer(ObsRuntime &runtime);
	~AudioMixer();
	AudioMixer(const AudioMixer &) = delete;
	AudioMixer &operator=(const AudioMixer &) = delete;

	Status addStrip(const StripSpec &spec); // strip starts Off (no capture)
	// "" = off (the source is destroyed); "default" or an endpoint id = capture it. Any non-empty value is kept
	// even when the device is gone (Missing); the saved choice is never erased. A type without a device list ignores it.
	Status setDevice(const std::string &key, const std::string &deviceId);
	Status setMuted(const std::string &key, bool muted);
	Status setVolumeDb(const std::string &key, float db); // clamped to [kFaderMinDb, kFaderMaxDb]
	Status restart(const std::string &key);               // recreates the source on the same device: manual retry
	Result<std::vector<AudioDevice>> devices(const std::string &key) const; // queries the module (COM enumeration)
	void checkDevices(); // refresh Present/Missing of every strip that captures; call every few seconds
	Status setTracks(const std::string &key, int mask);
	Status setBalance(const std::string &key, float balance);
	Status setSyncMs(const std::string &key, int ms);
	Status setMonitor(const std::string &key, Monitor mode); // plays on the default output device
	std::vector<StripInfo> strips() const;
	Levels levels(const std::string &key) const;

	// Filters of a strip, in application order. They belong to the strip, not to its libobs source, so they
	// survive switching the device off and on. Only audio filters.
	std::vector<FilterType> filterTypes() const;
	Result<Id> addFilter(const std::string &key, const std::string &typeId, const std::string &name);
	Status removeFilter(const Id &filter);
	Status moveFilter(const Id &filter, Move move); // Up = applied earlier
	Status setFilterEnabled(const Id &filter, bool enabled);
	Status renameFilter(const Id &filter, const std::string &name);
	Status resetFilter(const Id &filter);
	std::vector<FilterInfo> filters(const std::string &key) const;
	obs_source_t *filterPtr(const Id &filter) const; // null if this mixer has no such filter (for the property editor)
	std::string exportFilters(const std::string &key) const; // JSON {"filters":[{type,name,enabled,settings}]}
	// Replaces the strip's filters. Entries this runtime cannot create are left out and reported.
	Status importFilters(const std::string &key, const std::string &json);

	// Output device that monitoring plays on. "default" follows Windows.
	std::vector<AudioDevice> monitorDevices() const;
	Status setMonitorDevice(const std::string &id, const std::string &name);

private:
	struct Meter { // written by libobs' audio thread, read by the owner thread
		std::atomic<float> magnitude[2], peak[2];
		std::atomic<int64_t> lastMs{0};
		Meter()
		{
			for (int i = 0; i < 2; ++i)
				magnitude[i] = peak[i] = kSilenceDb;
		}
	};
	struct VolmeterDeleter { void operator()(obs_volmeter_t *p) const noexcept { obs_volmeter_destroy(p); } };
	struct Filter { Id id; std::string typeId; SourceRef source; };
	struct Strip {
		std::vector<Filter> filters; // declared first: released after the source that uses them
		StripSpec spec;
		StripInfo info;
		SourceRef source;
		std::unique_ptr<Meter> meter;
		std::unique_ptr<obs_volmeter_t, VolmeterDeleter> volmeter; // destroyed before `meter`: its callback points there
		~Strip();
	};
	static void onLevels(void *meter, const float *magnitude, const float *peak, const float *inputPeak); // libobs audio thread
	Strip *find(const std::string &key) const;
	Status err(const char *code, std::string msg) const;
	Status build(Strip &s);
	static void applyMix(Strip &s); // every per-strip setting onto a live source
	void teardown(Strip &s);
	std::pair<Strip *, size_t> findFilter(const Id &filter) const;

	ObsRuntime &rt_;
	std::vector<std::unique_ptr<Strip>> strips_;
};

} // namespace getup::obs
