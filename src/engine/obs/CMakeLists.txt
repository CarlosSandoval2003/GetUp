add_library(getup_obs STATIC ObsRuntime.cpp TestSources.cpp Recording.cpp Recorder.cpp ReplayBuffer.cpp VirtualCam.cpp Preview.cpp Studio.cpp SourceCatalog.cpp Audio.cpp Streamer.cpp Remux.cpp)
target_include_directories(getup_obs PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(getup_obs PUBLIC getup::libobs PUBLIC getup_domain PRIVATE getup_warnings getup_ffmpeg dxgi)
