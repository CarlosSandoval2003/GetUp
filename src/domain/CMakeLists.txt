add_library(getup_domain STATIC Redact.cpp Geometry.cpp Platforms.cpp)
target_include_directories(getup_domain PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(getup_domain PRIVATE getup_warnings)
