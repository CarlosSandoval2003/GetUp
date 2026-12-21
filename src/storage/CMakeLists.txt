find_package(Qt6 REQUIRED COMPONENTS Core)
add_library(getup_storage STATIC Storage.cpp Vault.cpp)
target_include_directories(getup_storage PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(getup_storage PUBLIC Qt6::Core PRIVATE getup_domain getup_warnings Crypt32)
