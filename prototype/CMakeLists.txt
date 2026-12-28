cmake_minimum_required(VERSION 3.16)
# CMake versions are numeric only; the release candidate suffix lives in kVersion (src/cli/main.cpp).
project(PoniaIdent VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_library(poniaident STATIC
  src/engine/zip_reader.cpp
  src/engine/dat_reader.cpp
  src/engine/dat_index.cpp
  src/engine/core_choice.cpp
  src/engine/core_rules.cpp
  src/engine/identify.cpp
  src/engine/pack.cpp
  src/engine/messages.cpp
  src/engine/layout.cpp
  src/engine/collection.cpp
  src/engine/platform.cpp
  src/engine/declaration.cpp
  src/engine/l3.cpp
  src/engine/resolve.cpp
  src/engine/metadata.cpp
  src/engine/dependencies.cpp
)
target_include_directories(poniaident
  PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/include
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/engine
)

# Built on its own, this project makes the command line tool and the tests. Pulled into
# another project (FetchContent, add_subdirectory) it only makes the library, so a front end
# does not compile what it does not use.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(PONIAIDENT_IS_TOP_LEVEL ON)
else()
  set(PONIAIDENT_IS_TOP_LEVEL OFF)
endif()
option(PONIAIDENT_BUILD_CLI "Build the poniaident command line tool" ${PONIAIDENT_IS_TOP_LEVEL})
option(PONIAIDENT_BUILD_TESTS "Build and register the tests" ${PONIAIDENT_IS_TOP_LEVEL})

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(poniaident PRIVATE -Wall -Wextra)
endif()
if(MSVC)
  # Sources are UTF-8; the standard C file functions are used on purpose (portable, checked).
  target_compile_options(poniaident PRIVATE /utf-8 /W3)
  target_compile_definitions(poniaident PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Every path the engine handles is a UTF-8 std::string. On Windows each executable carries a
# manifest that makes UTF-8 its process code page, so the narrow file functions, std::filesystem
# and argv all speak UTF-8 (Windows 10 1903 or later). An application that links the library
# into its own executable needs the same manifest; see INTEGRATION.md.
set(PONIAIDENT_MANIFEST ${CMAKE_CURRENT_SOURCE_DIR}/src/cli/poniaident.manifest)
function(poniaident_executable target)
  if(WIN32)
    target_sources(${target} PRIVATE ${PONIAIDENT_MANIFEST})
  endif()
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8 /W3)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endfunction()

if(PONIAIDENT_BUILD_CLI)
  add_executable(poniaident_cli src/cli/main.cpp)
  set_target_properties(poniaident_cli PROPERTIES OUTPUT_NAME poniaident)
  target_link_libraries(poniaident_cli PRIVATE poniaident)
  poniaident_executable(poniaident_cli)
endif()

# The engine is published as a static library plus headers so that the free application
# and the separate Pro program can both build against a released artifact.
install(TARGETS poniaident ARCHIVE DESTINATION lib)
install(DIRECTORY src/engine/include/ DESTINATION include)

if(PONIAIDENT_BUILD_TESTS AND PONIAIDENT_BUILD_CLI)
  enable_testing()
  # The end to end script needs a POSIX shell; Windows is covered by unicode_path and cli_unicode.
  if(NOT WIN32)
    add_test(NAME smoke
             COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke.sh $<TARGET_FILE:poniaident_cli>)
  endif()
  foreach(name pack_memory collection platform declaration l3 resolve metadata dependencies unicode_path)
    add_executable(${name}_test tests/${name}_test.cpp)
    target_link_libraries(${name}_test PRIVATE poniaident)
    poniaident_executable(${name}_test)
    add_test(NAME ${name} COMMAND ${name}_test)
  endforeach()
  # The data tools are Python; their tests run wherever an interpreter is found.
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME l3_runs COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_l3_runs.py)
    add_test(NAME bios_owner COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_bios_owner.py
                                 $<TARGET_FILE:poniaident_cli>)
    add_test(NAME index_tools COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_index_tools.py)
    add_test(NAME cli_unicode
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_unicode_check.py
                     $<TARGET_FILE:poniaident_cli>)
  endif()
endif()
