add_executable(mixxx-to-engine-tests
    test_export.cpp
    fixture.cpp
)
target_link_libraries(mixxx-to-engine-tests PRIVATE mixxx_to_engine_lib)
target_include_directories(mixxx-to-engine-tests PRIVATE ${CMAKE_SOURCE_DIR}/src)

add_test(NAME mixxx-to-engine-tests COMMAND mixxx-to-engine-tests)
add_test(NAME mixxx-to-engine-help COMMAND mixxx-to-engine --help)
