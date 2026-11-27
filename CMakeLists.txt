cmake_minimum_required(VERSION 3.22)
project(riot_roots VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_EXTENSIONS OFF)

add_library(riot_core STATIC src/build_info.cpp)
target_compile_features(riot_core PUBLIC cxx_std_20)
target_include_directories(riot_core PUBLIC include)
target_compile_definitions(riot_core PRIVATE RIOT_VERSION="${PROJECT_VERSION}")

add_executable(foundry apps/foundry.cpp)
add_executable(riot-roots apps/riot_roots.cpp)
target_link_libraries(foundry PRIVATE riot_core)
target_link_libraries(riot-roots PRIVATE riot_core)

include(CTest)
if(BUILD_TESTING AND (NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR))
  foreach(app IN ITEMS foundry riot-roots)
    add_test(NAME ${app}.startup COMMAND ${app})
    set_tests_properties(${app}.startup PROPERTIES
      PASS_REGULAR_EXPRESSION "^${app} ${PROJECT_VERSION} [(]N0[)]")
  endforeach()
endif()
