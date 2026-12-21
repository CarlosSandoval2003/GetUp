add_library(getup_obs STATIC ObsRuntime.cpp TestSources.cpp Recording.cpp Recorder.cpp Preview.cpp Studio.cpp SourceCatalog.cpp Audio.cpp Streamer.cpp)
target_include_directories(getup_obs PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(getup_obs PUBLIC getup::libobs PRIVATE getup_domain getup_warnings)
