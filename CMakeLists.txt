# Almanac Studio: the app-making tool for Almanac (Qt 6, C++17). See README.md.
#
# It embeds the device's own simulator (the OS repo's sim/simlib.h) so apps run exactly
# as they do on the device, and checks Lua with the device's own Lua.
cmake_minimum_required(VERSION 3.21)
project(almanac_studio VERSION 0.8.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

# The device OS repo, as a git submodule pinned to a commit.
set(ALMANAC_OS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/os CACHE PATH "Almanac OS checkout")
get_filename_component(PDA_ROOT ${ALMANAC_OS_DIR} ABSOLUTE)
if(NOT EXISTS ${PDA_ROOT}/sim/simlib.cmake)
    message(FATAL_ERROR "No Almanac OS code (with sim/simlib.cmake) in ${PDA_ROOT}: run "
                        "'git submodule update --init os' (or set ALMANAC_OS_DIR)")
endif()
include(${PDA_ROOT}/firmware/shared.cmake)
include(${PDA_ROOT}/sim/simlib.cmake)

# Qt is LGPLv3: link it dynamically (the default for distro and official Qt builds).
find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets Network)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
find_package(Threads REQUIRED)

# ---- The simulated device (the OS, its apps, Lua, the simulator's HAL) ------------------
add_library(almanac_device STATIC ${PDA_SHARED_SOURCES} ${PDA_SIMLIB_SOURCES})
target_include_directories(almanac_device PUBLIC ${PDA_SHARED_INCLUDE_DIRS} ${PDA_SIMLIB_INCLUDE_DIRS})
target_compile_definitions(almanac_device PUBLIC ${PDA_SHARED_DEFINITIONS} ${PDA_SIMLIB_DEFINITIONS}
    PRIVATE PDA_SIM_REF_DIR="${PDA_ROOT}/tests/ui/ref" PDA_SIM_ROOT_DIR="${PDA_ROOT}")
target_compile_options(almanac_device PRIVATE -Wno-unused-parameter -Wno-missing-field-initializers)
target_link_libraries(almanac_device PUBLIC PkgConfig::PNG Threads::Threads m)

# ---- The app API's names, for the editor's completion: read from the OS's Lua bindings --
file(STRINGS ${PDA_ROOT}/firmware/lua/lua_pda.c PDA_API_LINES REGEX "^ +\\{\"[A-Za-z_][A-Za-z0-9_]*\", (l_|PDA_)")
set(PDA_API_NAMES "")
foreach(line ${PDA_API_LINES})
    string(REGEX REPLACE "^ +\\{\"([A-Za-z_][A-Za-z0-9_]*)\".*" "\\1" name "${line}")
    string(APPEND PDA_API_NAMES "    \"pda.${name}\",\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/api_names.h
     CONTENT "// Generated from the OS's firmware/lua/lua_pda.c by CMakeLists.txt.\nstatic const char *const kApiNames[] = {\n${PDA_API_NAMES}};\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PDA_ROOT}/firmware/lua/lua_pda.c)

# ---- The control styles' and icons' names, for the form designer's C and Rust code -----
# (lua_pda.c's k_styles: kind, name, PDA_STYLE_*; pda.h's PDA_ICON_* in order)
file(STRINGS ${PDA_ROOT}/firmware/lua/lua_pda.c PDA_STYLE_LINES REGEX "^ +\\{\"[a-z]+\", \"[a-z]+\", PDA_STYLE_[A-Z0-9_ |]+\\},")
set(PDA_STYLE_ROWS "")
foreach(line ${PDA_STYLE_LINES})
    string(REGEX REPLACE "^ +\\{(\"[a-z]+\", \"[a-z]+\"), (PDA_STYLE_[A-Z0-9_ |]+)\\},.*" "    {\\1, \"\\2\"},\n" row "${line}")
    string(APPEND PDA_STYLE_ROWS "${row}")
endforeach()
file(STRINGS ${PDA_ROOT}/sdk/include/pda.h PDA_ICON_LINES REGEX "^ +PDA_ICON_[A-Z0-9_]+ = [0-9]+,")
set(PDA_ICON_ROWS "")
foreach(line ${PDA_ICON_LINES})
    string(REGEX REPLACE "^ +(PDA_ICON_[A-Z0-9_]+).*" "    \"\\1\",\n" row "${line}")
    string(APPEND PDA_ICON_ROWS "${row}")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/form_tables.h
     CONTENT "// Generated from the OS's lua_pda.c and pda.h by CMakeLists.txt.\nstruct StyleName { const char *kind, *name, *constant; };\nstatic const StyleName kStyleNames[] = {\n${PDA_STYLE_ROWS}};\nstatic const char *const kIconConstants[] = {\n${PDA_ICON_ROWS}};\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PDA_ROOT}/sdk/include/pda.h)

# ---- Studio's own code, without windows (tested on its own) -----------------------------
add_library(studio_core STATIC
    src/places.cpp
    src/project.cpp
    src/luacheck.cpp
    src/luacode.cpp
    src/codeformat.cpp
    src/gitrepo.cpp
    src/simdevice.cpp
    src/gdbsession.cpp
    src/pbmicon.cpp
    src/manifest.cpp
    src/packagecheck.cpp
    src/langfiles.cpp
    src/form.cpp
    src/tiled.cpp
    src/starters.cpp
    src/guide.cpp
    src/nativebuild.cpp
    src/pdafile.cpp
    src/zipfile.cpp
    src/pluginpackage.cpp
    src/pluginstore.cpp
    src/storeclient.cpp
    src/newversion.cpp
    src/examples.cpp
    src/formcode.cpp
    src/lsp.cpp
    src/pluginhelper.cpp
    src/pluginextra.cpp
    src/pluginai.cpp
    src/secretstore.cpp
    src/aiignore.cpp
    src/aichat.cpp src/aikeep.cpp
    src/apptests.cpp
    src/testspeed.cpp
    src/fillcard.cpp
    src/search.cpp
    src/buildtools.cpp
    src/mcpserver.cpp
    src/mcplink.cpp
    src/textdiff.cpp
    src/screencheck.cpp
    src/plugins.cpp
    src/plugintest.cpp
    src/mml.cpp
)
target_include_directories(studio_core PUBLIC src PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_compile_definitions(studio_core PRIVATE ALMANAC_OS_DIR="${PDA_ROOT}" ALMANAC_STUDIO_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(studio_core PUBLIC almanac_device Qt6::Core Qt6::Gui Qt6::Network)
if(WIN32) # the password store (src/secretstore.cpp)
    target_link_libraries(studio_core PUBLIC advapi32)
elseif(APPLE)
    target_link_libraries(studio_core PUBLIC "-framework Security" "-framework CoreFoundation")
endif()
target_compile_options(studio_core PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

# ---- The windows (a library, so the tests can drive them) --------------------------------
add_library(studio_ui STATIC
    src/mainwindow.cpp
    src/simview.cpp
    src/codeeditor.cpp
    src/luahighlighter.cpp
    src/codehighlighter.cpp
    src/consoleview.cpp
    src/applogpanel.cpp
    src/iconeditor.cpp
    src/manifestdialog.cpp
    src/formdesigner.cpp
    src/gamedoc.h
    src/mapeditor.cpp
    src/sheeteditor.cpp
    src/tuneeditor.cpp
    src/guideview.cpp
    src/publishdialog.cpp
    src/theme.cpp
    src/projectsettings.cpp
    src/projectmanager.cpp
    src/terminalview.cpp
    src/ptyshell.cpp
    src/testspanel.cpp
    src/lesson.cpp
    src/history.cpp
    src/findwidgets.cpp
    src/buildtoolsdialog.cpp
    src/mcptools.cpp
    src/mcpedit.cpp
    src/changereview.cpp
    src/aipanel.cpp
    src/diffview.cpp
    src/gitpanel.cpp
    src/perfpanel.cpp
    src/battery.cpp src/pretendweb.cpp src/storepreview.cpp src/runjournal.cpp src/cardpanel.cpp src/projectmap.cpp src/studiolang.cpp
    src/screensdialog.cpp
    src/languagesdialog.cpp
    src/renamedialog.cpp
    src/pluginsdialog.cpp
    src/pluginbrowse.cpp
    src/pluginwindow.cpp
)
target_link_libraries(studio_ui PUBLIC studio_core Qt6::Widgets)
# Sound for the tune editor (src/tuneeditor.cpp), when Qt Multimedia is there; without it, WAV export
find_package(Qt6 QUIET COMPONENTS Multimedia)
if(Qt6Multimedia_FOUND)
    target_link_libraries(studio_ui PUBLIC Qt6::Multimedia)
    target_compile_definitions(studio_ui PRIVATE STUDIO_AUDIO=1)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(studio_ui PUBLIC util) # forkpty (the Terminal dock)
endif()
target_compile_options(studio_ui PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

# ---- The app ---------------------------------------------------------------------------
add_executable(almanac-studio src/main.cpp assets/icons.qrc i18n/i18n.qrc) # i18n: tools/translate.py
set_target_properties(almanac-studio PROPERTIES AUTORCC ON)
if(WIN32) # its icon and version in Explorer
    enable_language(RC)
    configure_file(packaging/app.rc.in ${CMAKE_CURRENT_BINARY_DIR}/app.rc @ONLY)
    target_sources(almanac-studio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/app.rc)
endif()
target_link_libraries(almanac-studio PRIVATE studio_ui)
target_compile_options(almanac-studio PRIVATE -Wall -Wextra)
target_include_directories(almanac-studio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gen)

# The simulated device on its own, for C and Rust apps (src/devicelink.h). Without debug
# symbols: gdb starts faster, and steps over the system's code instead of into it.
add_executable(almanac-device src/devicehost.cpp)
target_link_libraries(almanac-device PRIVATE almanac_device Qt6::Core Qt6::Network)
target_compile_options(almanac-device PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
if(NOT MSVC AND NOT APPLE)
    target_link_options(almanac-device PRIVATE -s)
endif()
target_compile_definitions(almanac-studio PRIVATE STUDIO_VERSION="${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}")
add_dependencies(almanac-studio almanac-device)
if(WIN32) # no console window beside either of them
    set_target_properties(almanac-studio almanac-device PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

# ---- Tests -------------------------------------------------------------------------------
enable_testing()
find_package(Qt6 COMPONENTS Test)
if(Qt6Test_FOUND)
    foreach(t test_places test_project test_starters test_newversion test_package test_form test_designer test_device test_guide test_native test_publish test_settings test_examples test_terminal test_formcode test_lsp test_apptests test_search test_buildtools test_window test_lesson test_history test_mcp test_ai test_screens test_luacode test_rename test_git test_perf test_gdb test_plugins test_languages test_pretend test_game test_tune)
        add_executable(${t} tests/${t}.cpp tests/testenv.cpp)
        target_link_libraries(${t} PRIVATE studio_ui Qt6::Test)
        target_compile_definitions(${t} PRIVATE ALMANAC_OS_DIR="${PDA_ROOT}" ALMANAC_STUDIO_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME ${t} COMMAND ${t})
    endforeach()
    # the runs are Studio's own --run-test processes
    target_compile_definitions(test_apptests PRIVATE STUDIO_BIN="$<TARGET_FILE:almanac-studio>")
    add_dependencies(test_apptests almanac-studio)
    target_compile_definitions(test_mcp PRIVATE STUDIO_BIN="$<TARGET_FILE:almanac-studio>")
    add_dependencies(test_mcp almanac-studio)
    target_compile_definitions(test_plugins PRIVATE STUDIO_BIN="$<TARGET_FILE:almanac-studio>")
    add_dependencies(test_plugins almanac-studio)
    target_compile_definitions(test_screens PRIVATE STUDIO_BIN="$<TARGET_FILE:almanac-studio>")
    add_dependencies(test_screens almanac-studio)
    target_compile_definitions(test_languages PRIVATE STUDIO_BIN="$<TARGET_FILE:almanac-studio>")
    add_dependencies(test_languages almanac-studio)
    foreach(t test_native test_starters test_perf test_gdb test_window)
        add_dependencies(${t} almanac-device) # it runs the C and Rust apps
    endforeach()
endif()
