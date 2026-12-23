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
)
target_include_directories(poniaident
  PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/include
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/engine
)

add_executable(poniaident_cli src/cli/main.cpp)
set_target_properties(poniaident_cli PROPERTIES OUTPUT_NAME poniaident)
target_link_libraries(poniaident_cli PRIVATE poniaident)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(poniaident PRIVATE -Wall -Wextra)
  target_compile_options(poniaident_cli PRIVATE -Wall -Wextra)
endif()

# The engine is published as a static library plus headers so that the free application
# and the separate Pro program can both build against a released artifact.
install(TARGETS poniaident ARCHIVE DESTINATION lib)
install(DIRECTORY src/engine/include/ DESTINATION include)

enable_testing()
add_test(NAME smoke
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke.sh $<TARGET_FILE:poniaident_cli>)
