add_executable(mixxx-to-engine-tests
    test_export.cpp
    fixture.cpp
)
target_link_libraries(mixxx-to-engine-tests PRIVATE mixxx_to_engine_lib)
target_include_directories(mixxx-to-engine-tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(mixxx-to-engine-tests PRIVATE
    "MIXXX_TO_ENGINE_BIN=\"$<TARGET_FILE:mixxx-to-engine>\"")
add_dependencies(mixxx-to-engine-tests mixxx-to-engine)

add_executable(mixxx-to-engine-beat-tests test_beats.cpp)
target_link_libraries(mixxx-to-engine-beat-tests PRIVATE mixxx_to_engine_lib)
target_include_directories(mixxx-to-engine-beat-tests PRIVATE ${CMAKE_SOURCE_DIR}/src)

add_test(NAME mixxx-to-engine-tests COMMAND mixxx-to-engine-tests)
add_test(NAME mixxx-to-engine-beat-tests COMMAND mixxx-to-engine-beat-tests)
add_test(NAME mixxx-to-engine-help COMMAND mixxx-to-engine --help)
