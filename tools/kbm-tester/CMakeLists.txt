# Standalone build of the keyboard and mouse tester: the mock console and practice range
# that "chiaki --kbm-test" opens, without the rest of chiaki-ng.
#
# It compiles the very same source files the app uses, so it behaves the same, but it needs
# only Qt 6 (Core, Gui, Widgets) and a C++17 compiler: no FFmpeg, SDL, libplacebo and so on.
#
#     cmake -S tools/kbm-tester -B build-kbm-tester -DCMAKE_BUILD_TYPE=Release
#     cmake --build build-kbm-tester
#
# The program is build-kbm-tester/chiaki-kbm-tester (.exe on Windows, .app on a Mac).

cmake_minimum_required(VERSION 3.16)
project(chiaki-kbm-tester LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

set(CHIAKI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

set(TESTER_SOURCES
	main.cpp
	"${CHIAKI_ROOT}/gui/include/kbmcore.h"
	"${CHIAKI_ROOT}/gui/src/kbmcore.cpp"
	"${CHIAKI_ROOT}/gui/include/kbminput.h"
	"${CHIAKI_ROOT}/gui/src/kbminput.cpp"
	"${CHIAKI_ROOT}/gui/include/kbmmouse.h"
	"${CHIAKI_ROOT}/gui/include/kbmmockconsole.h"
	"${CHIAKI_ROOT}/gui/src/kbmmockconsole.cpp"
	"${CHIAKI_ROOT}/gui/src/kbmwire.cpp"
	"${CHIAKI_ROOT}/gui/include/kbmmockgame.h"
	"${CHIAKI_ROOT}/gui/src/kbmmockgame.cpp"
	"${CHIAKI_ROOT}/gui/include/kbmsettingsdialog.h"
	"${CHIAKI_ROOT}/gui/src/kbmsettingsdialog.cpp"
	"${CHIAKI_ROOT}/gui/src/kbmtest.cpp"
	# the parts of the chiaki library the tester needs: the controller state and the code
	# that turns it into the packets sent to the console
	"${CHIAKI_ROOT}/lib/src/controller.c"
	"${CHIAKI_ROOT}/lib/src/feedback.c"
	"${CHIAKI_ROOT}/lib/src/log.c")

if(APPLE)
	enable_language(OBJCXX)
	list(APPEND TESTER_SOURCES "${CHIAKI_ROOT}/gui/src/kbmmouse_mac.mm")
elseif(WIN32)
	list(APPEND TESTER_SOURCES "${CHIAKI_ROOT}/gui/src/kbmmouse_win.cpp")
endif()

add_executable(chiaki-kbm-tester WIN32 MACOSX_BUNDLE ${TESTER_SOURCES})
target_include_directories(chiaki-kbm-tester PRIVATE "${CHIAKI_ROOT}/gui/include" "${CHIAKI_ROOT}/lib/include")
target_link_libraries(chiaki-kbm-tester PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
if(APPLE)
	target_link_libraries(chiaki-kbm-tester PRIVATE "-framework AppKit" "-framework ApplicationServices" "-framework GameController")
	set_target_properties(chiaki-kbm-tester PROPERTIES
		MACOSX_BUNDLE_BUNDLE_NAME "chiaki-ng keyboard and mouse tester"
		MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.chiaki-ng.kbm-tester")
elseif(WIN32)
	# advapi32: the registry, where the touchpad level to put back is kept while it is changed
	target_link_libraries(chiaki-kbm-tester PRIVATE ws2_32 advapi32 user32)
endif()
