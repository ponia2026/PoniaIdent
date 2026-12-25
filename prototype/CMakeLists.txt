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

if(PONIAIDENT_BUILD_CLI)
  add_executable(poniaident_cli src/cli/main.cpp)
  set_target_properties(poniaident_cli PROPERTIES OUTPUT_NAME poniaident)
  target_link_libraries(poniaident_cli PRIVATE poniaident)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(poniaident_cli PRIVATE -Wall -Wextra)
  endif()
endif()

# The engine is published as a static library plus headers so that the free application
# and the separate Pro program can both build against a released artifact.
install(TARGETS poniaident ARCHIVE DESTINATION lib)
install(DIRECTORY src/engine/include/ DESTINATION include)

if(PONIAIDENT_BUILD_TESTS AND PONIAIDENT_BUILD_CLI)
  enable_testing()
  add_test(NAME smoke
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke.sh $<TARGET_FILE:poniaident_cli>)
  add_executable(pack_memory_test tests/pack_memory_test.cpp)
  target_link_libraries(pack_memory_test PRIVATE poniaident)
  add_test(NAME pack_memory COMMAND pack_memory_test)
  add_executable(collection_test tests/collection_test.cpp)
  target_link_libraries(collection_test PRIVATE poniaident)
  add_test(NAME collection COMMAND collection_test)
  add_executable(platform_test tests/platform_test.cpp)
  target_link_libraries(platform_test PRIVATE poniaident)
  add_test(NAME platform COMMAND platform_test)
  add_executable(declaration_test tests/declaration_test.cpp)
  target_link_libraries(declaration_test PRIVATE poniaident)
  add_test(NAME declaration COMMAND declaration_test)
  add_executable(l3_test tests/l3_test.cpp)
  target_link_libraries(l3_test PRIVATE poniaident)
  add_test(NAME l3 COMMAND l3_test)
  # The L3 tools are Python; their tests run wherever an interpreter is found.
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME l3_tools COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_l3_tools.py)
  endif()
endif()
