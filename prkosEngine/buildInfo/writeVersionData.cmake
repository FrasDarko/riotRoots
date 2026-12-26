# Write the C++ table of versions that buildInfo.cpp includes.
#
#     cmake -DGIT=<git> -DENGINE=<engine folder> -DCOMPONENTS=<list> -DOUTPUT=<file> -P writeVersionData.cmake
#
#   engine version   <version.txt>.<commits that changed the engine since version.txt was last changed>
#   component        <commits that ever changed its folder>
#
# Merge commits are not counted. A "+" follows a number whose folder has uncommitted changes. Without git, or
# in a shallow clone, where counts would be wrong, the numbers are left out; the build never fails for them.
cmake_minimum_required(VERSION 3.25)
set(ENV{GIT_OPTIONAL_LOCKS} 0) # only read: never hold the index of a checkout somebody is working in

# git(<variable> <arguments>...): its output, or an empty text when it fails.
function(git variable)
    set(text "")
    if(GIT)
        execute_process(COMMAND "${GIT}" -C "${ENGINE}" ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE text
            ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT result EQUAL 0)
            set(text "")
        endif()
    endif()
    set(${variable} "${text}" PARENT_SCOPE)
endfunction()

# mark(<variable> <path>): "+" when the path has uncommitted changes.
function(mark variable path)
    set(${variable} "" PARENT_SCOPE)
    if(changes)
        git(own status --porcelain -- "${path}")
        if(own)
            set(${variable} "+" PARENT_SCOPE)
        endif()
    endif()
endfunction()

function(count variable range path)
    git(number rev-list --count --no-merges --full-history ${range} -- "${path}")
    set(${variable} "${number}" PARENT_SCOPE)
endfunction()

get_filename_component(ENGINE "${ENGINE}" ABSOLUTE)
file(STRINGS "${ENGINE}/version.txt" version LIMIT_COUNT 1)
git(commit rev-parse --short HEAD)
git(shallow rev-parse --is-shallow-repository)
git(changes status --porcelain)

set(numbered FALSE)
if(commit AND shallow STREQUAL "false")
    set(numbered TRUE)
endif()
if(numbered)
    mark(edited "${ENGINE}")
    mark(raised "${ENGINE}/version.txt")
    git(base log -1 --no-merges --full-history --format=%H -- "${ENGINE}/version.txt")
    set(patch 0)
    if(base AND NOT raised)
        count(patch "${base}..HEAD" "${ENGINE}")
    endif()
    string(APPEND version ".${patch}${edited}")
endif()
if(NOT commit)
    set(commit "no git history")
elseif(changes)
    string(APPEND commit "+")
endif()

file(STRINGS "${COMPONENTS}" lines)
list(LENGTH lines size)
set(table "")
foreach(line IN LISTS lines)
    string(REGEX MATCH "^([^|]*)\\|([^|]*)\\|(.*)$" matched "${line}")
    set(group "${CMAKE_MATCH_1}")
    set(name "${CMAKE_MATCH_2}")
    set(folder "${CMAKE_MATCH_3}")
    set(number "")
    if(numbered)
        count(number HEAD "${folder}")
        mark(edited "${folder}")
        string(APPEND number "${edited}")
    endif()
    string(APPEND table "    {\"${group}\", \"${name}\", \"${number}\"},\n")
endforeach()

file(CONFIGURE OUTPUT "${OUTPUT}" @ONLY CONTENT [[
constexpr std::string_view engineVersion = "@version@";
constexpr std::string_view commit = "@commit@";
constexpr Component components[@size@] = {
@table@};
]])
