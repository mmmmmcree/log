set(queued_app_target ${lib_example_target_prefix}_queued_app)
add_executable(${queued_app_target} ${lib_example_exclude_from_all}
    queued_app_main.cpp
    modules/network_module.cpp
    modules/worker_module.cpp
)
target_include_directories(${queued_app_target} PRIVATE "${CMAKE_CURRENT_LIST_DIR}")

set(_queued_app_libs)
if(UNIX OR APPLE)
    find_package(Threads REQUIRED)
    list(APPEND _queued_app_libs Threads::Threads)
endif()
lcf_executable_target(${queued_app_target} ${_queued_app_libs})
