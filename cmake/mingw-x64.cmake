set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
find_program(CMAKE_CXX_COMPILER NAMES x86_64-w64-mingw32-g++ x86_64-w64-mingw32-g++-posix REQUIRED)

# Native build tools run on Linux. Libraries, headers and packages must match the target.
get_filename_component(tool_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
set(CMAKE_FIND_ROOT_PATH "${tool_bin}/../x86_64-w64-mingw32")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
