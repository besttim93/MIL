cmake_minimum_required(VERSION 3.16)
project(MIL_SDL C)

find_package(SDL2 CONFIG REQUIRED)
set(MIL_DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../DATA" CACHE PATH
    "Directory containing the original MIL game data")

add_executable(mil-sdl mil_sdl.c MIL_RECONSTRUCTED.c)
target_compile_features(mil-sdl PRIVATE c_std_11)
target_link_libraries(mil-sdl PRIVATE SDL2::SDL2)
if(MSVC)
    target_compile_options(mil-sdl PRIVATE /W4)
    target_compile_definitions(mil-sdl PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(mil-sdl PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_custom_command(TARGET mil-sdl POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:mil-sdl>/DATA"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${MIL_DATA_DIR}/RPIC-01"
        "${MIL_DATA_DIR}/RATR-01"
        "${MIL_DATA_DIR}/RSM01.SSS"
        "${MIL_DATA_DIR}/RSP01.SSS"
        "${MIL_DATA_DIR}/RST01.SSS"
        "${MIL_DATA_DIR}/RST02.SSS"
        "${MIL_DATA_DIR}/RST12.SSS"
        "${MIL_DATA_DIR}/TALK_DAT"
        "${MIL_DATA_DIR}/TAL01A"
        "${MIL_DATA_DIR}/TAL01B"
        "${MIL_DATA_DIR}/TAL02A"
        "${MIL_DATA_DIR}/TAL02B"
        "${MIL_DATA_DIR}/TAL03A"
        "${MIL_DATA_DIR}/TAL03B"
        "${MIL_DATA_DIR}/TAL18A"
        "${MIL_DATA_DIR}/TAL18B"
        "${MIL_DATA_DIR}/RPIC-02"
        "${MIL_DATA_DIR}/RATR-02"
        "${MIL_DATA_DIR}/RSM51.SSS"
        "${MIL_DATA_DIR}/RSP20.SSS"
        "${MIL_DATA_DIR}/RPIC-04"
        "${MIL_DATA_DIR}/RATR-04"
        "${MIL_DATA_DIR}/RSM03.SSS"
        "${MIL_DATA_DIR}/RSP02.SSS"
        "${MIL_DATA_DIR}/RPIC-05"
        "${MIL_DATA_DIR}/RATR-05"
        "${MIL_DATA_DIR}/RSM04.SSS"
        "${MIL_DATA_DIR}/RPIC-06"
        "${MIL_DATA_DIR}/RATR-06"
        "${MIL_DATA_DIR}/RSM05.SSS"
        "${MIL_DATA_DIR}/RSP05.SSS"
        "${MIL_DATA_DIR}/RPIC-36"
        "${MIL_DATA_DIR}/RATR-36"
        "${MIL_DATA_DIR}/RSM35.SSS"
        "$<TARGET_FILE_DIR:mil-sdl>/DATA"
    VERBATIM)

if(WIN32)
    add_custom_command(TARGET mil-sdl POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:SDL2::SDL2>" "$<TARGET_FILE_DIR:mil-sdl>"
        VERBATIM)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(test-reconstruction tests/test_reconstruction.c MIL_RECONSTRUCTED.c)
    target_compile_features(test-reconstruction PRIVATE c_std_11)
    target_include_directories(test-reconstruction PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    if(MSVC)
        target_compile_options(test-reconstruction PRIVATE /UNDEBUG)
    else()
        target_compile_options(test-reconstruction PRIVATE -UNDEBUG)
    endif()
    add_test(NAME map-logic COMMAND test-reconstruction
        "${MIL_DATA_DIR}/RATR-01"
        "${MIL_DATA_DIR}/RATR-02")
    add_test(NAME sdl-smoke COMMAND mil-sdl --smoke-test)
    set_tests_properties(sdl-smoke PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy")
endif()
