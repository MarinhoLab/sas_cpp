# Unit tests. Build them with -DMARINHO_LAB_SAS_CORE_BUILD_TESTS=ON (needs
# GoogleTest) and run them with `ctest --test-dir build --output-on-failure`.
find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(marinholab_sas_core_tests
    test_clock.cpp
    test_core.cpp
    test_robot_driver.cpp
    test_serial_manipulator_simulator_friendly.cpp
    test_thread_manager.cpp
)
target_link_libraries(marinholab_sas_core_tests PRIVATE marinholab_sas_core GTest::gtest_main)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # It replaces clock_gettime(). The shared libraries only see that if the executable exports it.
    target_sources(marinholab_sas_core_tests PRIVATE test_clock_jumps.cpp)
    set_target_properties(marinholab_sas_core_tests PROPERTIES ENABLE_EXPORTS ON)
endif()

# PRE_TEST lists the tests when ctest runs. By default the executable is
# started during the build, when Windows does not find its DLLs yet.
gtest_discover_tests(marinholab_sas_core_tests DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 60)
