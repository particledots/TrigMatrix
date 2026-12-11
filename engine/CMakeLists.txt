# The TrigMatrix engine. Plain C++17, no JUCE, no plugin code.

add_library(trigmatrix_engine STATIC
    src/Tables.cpp
    src/Pattern.cpp
    src/Engine.cpp
)

target_include_directories(trigmatrix_engine PUBLIC include)
target_compile_features(trigmatrix_engine PUBLIC cxx_std_17)

if(TRIGMATRIX_BUILD_TESTS)
    add_executable(trigmatrix_engine_test tests/engine_test.cpp)
    target_link_libraries(trigmatrix_engine_test PRIVATE trigmatrix_engine)
    add_test(NAME engine COMMAND trigmatrix_engine_test)

    # The unchanged firmware files, compiled with stand-ins for the chip, run side by side with the engine.
    add_executable(trigmatrix_firmware_test
        tests/firmware_test.cpp
        tests/firmware/grids/pattern_generator.cc
        tests/firmware/grids/resources.cc)
    target_include_directories(trigmatrix_firmware_test PRIVATE tests/stubs tests/firmware)
    target_link_libraries(trigmatrix_firmware_test PRIVATE trigmatrix_engine)
    target_compile_options(trigmatrix_firmware_test PRIVATE -w)
    add_test(NAME firmware COMMAND trigmatrix_firmware_test)
endif()
