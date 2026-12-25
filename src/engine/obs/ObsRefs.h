#pragma once
// Move-only owners for libobs handles. Every handle below is an owned strong
// reference: adopt the pointer returned by *_create / *_add, never a borrowed one.
#include <obs.h>

#include <memory>

namespace getup::obs {

struct DataDeleter { void operator()(obs_data_t *p) const noexcept { obs_data_release(p); } };
struct DataArrayDeleter { void operator()(obs_data_array_t *p) const noexcept { obs_data_array_release(p); } };
struct SourceDeleter { void operator()(obs_source_t *p) const noexcept { obs_source_release(p); } };
struct SceneDeleter { void operator()(obs_scene_t *p) const noexcept { obs_scene_release(p); } };
struct EncoderDeleter { void operator()(obs_encoder_t *p) const noexcept { obs_encoder_release(p); } };
struct OutputDeleter { void operator()(obs_output_t *p) const noexcept { obs_output_release(p); } };
struct ServiceDeleter { void operator()(obs_service_t *p) const noexcept { obs_service_release(p); } };
struct CanvasDeleter { void operator()(obs_canvas_t *p) const noexcept { obs_canvas_release(p); } };
struct PropertiesDeleter { void operator()(obs_properties_t *p) const noexcept { obs_properties_destroy(p); } };

using DataRef = std::unique_ptr<obs_data_t, DataDeleter>;
using DataArrayRef = std::unique_ptr<obs_data_array_t, DataArrayDeleter>;
using SourceRef = std::unique_ptr<obs_source_t, SourceDeleter>;
using SceneRef = std::unique_ptr<obs_scene_t, SceneDeleter>;
using EncoderRef = std::unique_ptr<obs_encoder_t, EncoderDeleter>;
using OutputRef = std::unique_ptr<obs_output_t, OutputDeleter>;
using ServiceRef = std::unique_ptr<obs_service_t, ServiceDeleter>;
using CanvasRef = std::unique_ptr<obs_canvas_t, CanvasDeleter>;
using PropertiesRef = std::unique_ptr<obs_properties_t, PropertiesDeleter>;

} // namespace getup::obs
