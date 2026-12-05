set(sandbox_target ${lib_target}_sandbox)
set(sandbox_test ${lib_target}.sandbox)

add_executable(${sandbox_target}
    sandbox.cpp
    network_module.cpp
    worker_module.cpp
)
lcf_test_target(${sandbox_target})
target_compile_options(${sandbox_target} PRIVATE "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/utf-8>")

add_test(NAME ${sandbox_test}
    COMMAND ${sandbox_target}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(${sandbox_test} PROPERTIES LABELS sandbox TIMEOUT 15)
