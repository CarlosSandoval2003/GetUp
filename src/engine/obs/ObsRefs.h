#pragma once
// Move-only owners for libobs handles. Every handle below is an owned strong
// reference: adopt the pointer returned by *_create / *_add, never a borrowed one.
#include <obs.h>

#include <memory>

namespace getup::obs {

struct DataDeleter { void operator()(obs_data_t *p) const noexcept { obs_data_release(p); } };
struct SourceDeleter { void operator()(obs_source_t *p) const noexcept { obs_source_release(p); } };
struct SceneDeleter { void operator()(obs_scene_t *p) const noexcept { obs_scene_release(p); } };
struct EncoderDeleter { void operator()(obs_encoder_t *p) const noexcept { obs_encoder_release(p); } };
struct OutputDeleter { void operator()(obs_output_t *p) const noexcept { obs_output_release(p); } };

using DataRef = std::unique_ptr<obs_data_t, DataDeleter>;
using SourceRef = std::unique_ptr<obs_source_t, SourceDeleter>;
using SceneRef = std::unique_ptr<obs_scene_t, SceneDeleter>;
using EncoderRef = std::unique_ptr<obs_encoder_t, EncoderDeleter>;
using OutputRef = std::unique_ptr<obs_output_t, OutputDeleter>;

} // namespace getup::obs
