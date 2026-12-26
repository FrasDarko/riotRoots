# The numbers of writeVersionData.cmake in a small repository made for the test.
#
#     cmake -DGIT=<git> -DSCRATCH=<folder> -P numbersTest.cmake
cmake_minimum_required(VERSION 3.25)
set(repository "${SCRATCH}/repository")
set(engine "${repository}/engine")
file(REMOVE_RECURSE "${SCRATCH}")
file(MAKE_DIRECTORY "${repository}")
file(WRITE "${SCRATCH}/components.txt"
    "engine|rock|${engine}/rock\nengine|water|${engine}/water\nworkspace|editor|${repository}/editor\n")

function(run_git)
    execute_process(COMMAND "${GIT}" -C "${repository}" -c user.name=test -c user.email=test@example.invalid
        -c commit.gpgsign=false -c core.hooksPath=/dev/null ${ARGN} OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
endfunction()

function(commit file text)
    file(WRITE "${repository}/${file}" "${text}\n")
    run_git(add -A)
    run_git(commit -q -m "${file}")
endfunction()

# expect(<case> <engine version> <rock> <water> <editor> [<git program>])
function(expect case version rock water editor)
    set(git "${GIT}")
    if(ARGC GREATER 5)
        set(git "${ARGV5}")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DGIT=${git}" "-DENGINE=${engine}"
        "-DCOMPONENTS=${SCRATCH}/components.txt" "-DOUTPUT=${SCRATCH}/versionData.inc"
        -P "${CMAKE_CURRENT_LIST_DIR}/../writeVersionData.cmake" COMMAND_ERROR_IS_FATAL ANY)
    file(READ "${SCRATCH}/versionData.inc" data)
    foreach(wanted "engineVersion = \"${version}\"" "\"rock\", \"${rock}\"" "\"water\", \"${water}\""
            "\"editor\", \"${editor}\"")
        string(FIND "${data}" "${wanted}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "${case}: expected ${wanted} in\n${data}")
        endif()
    endforeach()
endfunction()

run_git(init -q -b main)
commit(engine/rock/a.txt 1)
commit(engine/water/a.txt 1)
commit(editor/a.txt 1)
file(WRITE "${engine}/version.txt" "0.19\n")
expect("a version not committed yet" "0.19.0+" 1 1 1)
commit(engine/version.txt 0.19)
expect("a new version starts at zero" "0.19.0" 1 1 1)

commit(engine/rock/a.txt 2)
expect("a module counts itself and the engine" "0.19.1" 2 1 1)
commit(editor/a.txt 2)
expect("a program leaves the engine alone" "0.19.1" 2 1 2)

file(WRITE "${engine}/water/new.txt" "not added\n")
expect("uncommitted changes are marked" "0.19.1+" 2 "1+" 2)
file(REMOVE "${engine}/water/new.txt")

run_git(checkout -q -b side)
commit(engine/water/a.txt 2)
run_git(checkout -q main)
commit(engine/rock/a.txt 3)
run_git(merge -q --no-ff -m merge side)
expect("a merge adds both sides and not itself" "0.19.3" 3 2 2)

commit(engine/version.txt 0.20)
expect("raising the version starts again, modules go on" "0.20.0" 3 2 2)

expect("without git" "0.20" "" "" "" "")
run_git(clone -q --depth 1 "file://${repository}" "${SCRATCH}/shallow")
set(engine "${SCRATCH}/shallow/engine")
expect("a shallow clone" "0.20" "" "" "")
