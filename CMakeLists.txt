cmake_minimum_required(VERSION 3.20)
project(spacesim CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(SPACESIM_EXT "Собрать расширение для Godot" ON)
if(MSVC)
  add_compile_options(/utf-8)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded") # без отдельной установки VC++ Redistributable
endif()

file(GLOB CORE_SRC CONFIGURE_DEPENDS core/*.cpp core/*.h)
add_library(simcore STATIC ${CORE_SRC})
set_target_properties(simcore PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Рельеф считается векторными инструкциями AVX2 (есть у процессоров с 2013 года): вчетверо быстрее.
if(MSVC)
  set_source_files_properties(core/terrain.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2;/fp:fast")
else()
  set_source_files_properties(core/terrain.cpp PROPERTIES COMPILE_OPTIONS "-O3;-mavx2;-mfma;-ffast-math")
endif()

enable_testing()
add_executable(simtests tests/test_main.cpp)
target_link_libraries(simtests PRIVATE simcore)
add_test(NAME core COMMAND simtests)
add_executable(duels tests/duels.cpp)
target_link_libraries(duels PRIVATE simcore)
add_executable(tactics tests/tactics.cpp)
target_link_libraries(tactics PRIVATE simcore)

if(SPACESIM_EXT)
  include(FetchContent)
  set(GODOTCPP_API_VERSION "4.8" CACHE STRING "" FORCE)
  set(GODOTCPP_TARGET "template_release" CACHE STRING "" FORCE)
  FetchContent_Declare(godot-cpp
    URL https://codeload.github.com/godotengine/godot-cpp/tar.gz/7d69bf214ce5f4bd2a75ce9047f606bdd536e679)
  FetchContent_MakeAvailable(godot-cpp)
  add_library(spacesim_ext SHARED ext/space_sim.cpp ext/space_sim.h ext/register.cpp)
  target_link_libraries(spacesim_ext PRIVATE simcore godot-cpp)
  set(OUT "${CMAKE_SOURCE_DIR}/game/bin")
  set_target_properties(spacesim_ext PROPERTIES PREFIX "" OUTPUT_NAME "spacesim"
    LIBRARY_OUTPUT_DIRECTORY "$<1:${OUT}>" RUNTIME_OUTPUT_DIRECTORY "$<1:${OUT}>")
  if(MINGW)
    target_link_options(spacesim_ext PRIVATE -static -s)
  endif()
endif()

# Запуск и упаковка игры прямо из Visual Studio.
if(SPACESIM_EXT AND CMAKE_HOST_WIN32)
  set(GODOT_DIR "${CMAKE_SOURCE_DIR}/build/godot")
  set(GODOT_EXE "${GODOT_DIR}/Godot_v4.8-stable_win64_console.exe")
  set(GODOT_SCRIPT "${CMAKE_SOURCE_DIR}/tools/win/godot.cmake")
  add_custom_command(OUTPUT "${GODOT_EXE}"
    COMMAND ${CMAKE_COMMAND} "-DDIR=${GODOT_DIR}" -P "${GODOT_SCRIPT}" VERBATIM)
  file(GLOB GAME_FILES CONFIGURE_DEPENDS game/*.gd game/*.tscn game/*.gdshader game/*.godot game/*.gdextension game/textures/*.png game/textures/*.import game/cockpit/*)
  set(IMPORTED "${CMAKE_BINARY_DIR}/game_import.stamp")
  add_custom_command(OUTPUT "${IMPORTED}"
    COMMAND "${GODOT_EXE}" --headless --path "${CMAKE_SOURCE_DIR}/game" --import
    COMMAND ${CMAKE_COMMAND} -E touch "${IMPORTED}"
    DEPENDS "${GODOT_EXE}" ${GAME_FILES} spacesim_ext VERBATIM)
  add_custom_target(game_import DEPENDS "${IMPORTED}")

  # SpaceSim: выбрать в списке запуска и нажать F5.
  configure_file(tools/win/launcher_paths.h.in "${CMAKE_BINARY_DIR}/launcher/launcher_paths.h" @ONLY)
  add_executable(SpaceSim tools/win/launcher.cpp)
  target_include_directories(SpaceSim PRIVATE "${CMAKE_BINARY_DIR}/launcher")
  add_dependencies(SpaceSim game_import)

  # package_game: отдельная папка с exe в dist/SpaceSim. В первый раз скачивает шаблоны Godot, 1,35 ГБ.
  set(DIST "${CMAKE_SOURCE_DIR}/dist/SpaceSim")
  add_custom_target(package_game
    COMMAND ${CMAKE_COMMAND} "-DDIR=${GODOT_DIR}" -DTEMPLATES=1 -P "${GODOT_SCRIPT}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DIST}"
    COMMAND "${GODOT_EXE}" --headless --path "${CMAKE_SOURCE_DIR}/game" --export-release Windows "${DIST}/SpaceSim.exe"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/game/config.json" "${DIST}"
    COMMAND ${CMAKE_COMMAND} -E echo "Готово: ${DIST}/SpaceSim.exe"
    VERBATIM USES_TERMINAL)
  add_dependencies(package_game game_import)
endif()
