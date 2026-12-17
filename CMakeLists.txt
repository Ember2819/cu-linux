cmake_minimum_required(VERSION 3.21)
project(skyhand VERSION 0.4.0 LANGUAGES C CXX)

# Where the in-app updater looks for releases, as owner/repository on GitHub.
set(SKYHAND_UPDATE_REPO "Ember2819/cu-linux" CACHE STRING "GitHub repository Skyhand updates from")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Concurrent Gui Network Qml Quick QuickControls2 Test)
# Draws the pill on Wayland's overlay layer, above every window.
find_package(LayerShellQt REQUIRED)

# The agent's clicks go through the wlroots virtual pointer protocol, which
# Hyprland and the nested sway of an agent desktop both offer. The protocol's
# XML is vendored in protocols/ and turned into C here.
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
set(virtual_pointer_xml ${CMAKE_SOURCE_DIR}/protocols/wlr-virtual-pointer-unstable-v1.xml)
set(protocol_dir ${CMAKE_BINARY_DIR}/protocols)
file(MAKE_DIRECTORY ${protocol_dir})
add_custom_command(
  OUTPUT ${protocol_dir}/wlr-virtual-pointer-unstable-v1-client.h ${protocol_dir}/wlr-virtual-pointer-unstable-v1.c
  COMMAND ${WAYLAND_SCANNER} client-header ${virtual_pointer_xml} ${protocol_dir}/wlr-virtual-pointer-unstable-v1-client.h
  COMMAND ${WAYLAND_SCANNER} private-code ${virtual_pointer_xml} ${protocol_dir}/wlr-virtual-pointer-unstable-v1.c
  DEPENDS ${virtual_pointer_xml})
add_library(skyhand_protocols STATIC ${protocol_dir}/wlr-virtual-pointer-unstable-v1.c
                                     ${protocol_dir}/wlr-virtual-pointer-unstable-v1-client.h)
target_include_directories(skyhand_protocols PUBLIC ${protocol_dir})
target_link_libraries(skyhand_protocols PUBLIC PkgConfig::WAYLAND_CLIENT)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB skyhand_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM skyhand_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(skyhand_core STATIC ${skyhand_sources})
target_include_directories(skyhand_core PUBLIC src)
target_link_libraries(skyhand_core PUBLIC
  Qt6::Core Qt6::Concurrent Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 skyhand_protocols)
target_compile_options(skyhand_core PUBLIC -Wall -Wextra)
target_compile_definitions(skyhand_core PUBLIC SKYHAND_VERSION="${PROJECT_VERSION}"
                                               SKYHAND_UPDATE_REPO="${SKYHAND_UPDATE_REPO}")

add_executable(skyhand src/main.cpp src/resources.qrc)
target_link_libraries(skyhand PRIVATE skyhand_core LayerShellQt::Interface)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(skyhand_tests tests/skyhand_tests.cpp src/resources.qrc)
target_link_libraries(skyhand_tests PRIVATE skyhand_core Qt6::Test)
add_test(NAME skyhand_tests COMMAND skyhand_tests)
set_tests_properties(skyhand_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS skyhand RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/skyhand.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/skyhand.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE NOTICE.md share/fonts/OFL.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/skyhand)
# The agent-workspace bar widget, which Skyhand copies into the user's Omarchy
# plugins on its first run.
install(DIRECTORY shell/skyhand.agents DESTINATION ${CMAKE_INSTALL_DATADIR}/skyhand/shell)
