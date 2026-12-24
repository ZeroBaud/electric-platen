cmake_minimum_required(VERSION 3.20)
# The one place the version is set (the maintainer chooses it).
project(electric_platen VERSION 0.0.10 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_compile_options(-Wall -Wextra -Wpedantic)

# The editing core: no terminal code, so it can be tested on its own.
add_library(ep_core STATIC
  src/core/settings.cpp
  src/core/character.cpp
  src/core/printer.cpp
  src/core/utf8.cpp
  src/core/document.cpp
  src/core/layout.cpp
  src/core/editing.cpp
  src/core/editor.cpp
  src/core/textio.cpp
  src/core/codepage.cpp
  src/core/worddoc.cpp
)
target_include_directories(ep_core PUBLIC src)

# The full-screen program (ncurses, wide-character build for UTF-8).
set(CURSES_NEED_WIDE TRUE)
find_package(Curses REQUIRED)
add_executable(ep src/ui/tui.cpp src/ui/screen.cpp src/ui/main.cpp)
target_include_directories(ep PRIVATE ${CURSES_INCLUDE_DIRS})
target_compile_definitions(ep PRIVATE NCURSES_WIDECHAR=1 EP_VERSION="${PROJECT_VERSION}")
target_link_libraries(ep PRIVATE ep_core ${CURSES_LIBRARIES})

enable_testing()
add_executable(ep_tests tests/tests.cpp)
target_link_libraries(ep_tests PRIVATE ep_core)
target_compile_definitions(ep_tests PRIVATE EP_SAMPLES="${CMAKE_SOURCE_DIR}/var/samples/word55")
add_test(NAME core COMMAND ep_tests)

file(COPY printers DESTINATION "${CMAKE_BINARY_DIR}")
