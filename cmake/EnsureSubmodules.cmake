# Project-owned configuration only. Do not fetch a floating branch, stage,
# commit, reset, clean or force-checkout any user's work.
include_guard(GLOBAL)

function(_meshcore_git directory output)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" --no-optional-locks -C "${directory}" ${ARGN}
        RESULT_VARIABLE result OUTPUT_VARIABLE value ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(NOT "${result}" STREQUAL "0")
        message(FATAL_ERROR "Git dependency check failed in ${directory}: git ${ARGN}\n${error}\nSee docs/Submodules.md.")
    endif()
    set(${output} "${value}" PARENT_SCOPE)
endfunction()

function(_meshcore_check_checkout directory)
    # A missing .git must not make git resolve the enclosing project instead.
    if(NOT EXISTS "${directory}/.git")
        message(FATAL_ERROR "Not a Git submodule checkout: ${directory}. See docs/Submodules.md.")
    endif()
    _meshcore_git("${directory}" actual_root rev-parse --show-toplevel)
    file(REAL_PATH "${actual_root}" actual_root)
    file(REAL_PATH "${directory}" expected_root)
    if(WIN32)
        string(TOLOWER "${actual_root}" actual_root)
        string(TOLOWER "${expected_root}" expected_root)
    endif()
    if(NOT "${actual_root}" STREQUAL "${expected_root}")
        message(FATAL_ERROR "Git checkout resolves to an unexpected worktree: ${directory} -> ${actual_root}")
    endif()
endfunction()

function(_meshcore_require_clean directory protect_ignored)
    set(extra)
    # A checkout can overwrite ignored files. Refuse even those when moving
    # revisions, rather than silently destroying generated or local content.
    if(protect_ignored)
        list(APPEND extra --ignored=matching)
    endif()
    _meshcore_git("${directory}" changes status --porcelain=v1 --untracked-files=all --ignore-submodules=none ${extra})
    if(NOT "${changes}" STREQUAL "")
        message(FATAL_ERROR "Git dependency is not clean: ${directory}\n${changes}\nPreserve your work and resolve these files manually; no forced update is performed. See docs/Submodules.md.")
    endif()
endfunction()

function(meshcore_ensure_submodules root)
    find_package(Git REQUIRED)
    _meshcore_check_checkout("${root}")
    set(dependencies
        third_party/MeshCore
        third_party/Monocypher
        third_party/BHI2xy_SensorAPI
    )
    if(NOT EXISTS "${root}/.gitmodules")
        message(FATAL_ERROR "Missing .gitmodules; use a Git checkout of meshcoreWatchUltraV2. See docs/Submodules.md.")
    endif()

    # Use the exact gitlink recorded in the index, including deliberate staged
    # pin changes. Do not invent or register missing gitlinks during a build.
    # Preflight every dependency before updating any checkout.
    set(updates)
    foreach(path IN LISTS dependencies)
        _meshcore_git("${root}" entry ls-files --stage -- "${path}")
        if(NOT "${entry}" MATCHES "^160000 ([0-9a-f]+) 0\t${path}$")
            message(FATAL_ERROR "Missing, conflicted or invalid Git submodule entry: ${path}.\nExpected a registered stage-0 gitlink (mode 160000). See docs/Submodules.md.")
        endif()
        set(pin "${CMAKE_MATCH_1}")
        string(LENGTH "${pin}" pin_length)
        if(NOT pin_length EQUAL 40)
            message(FATAL_ERROR "Unexpected Git revision for ${path}: ${pin}")
        endif()
        set("pin_${path}" "${pin}")
        set(directory "${root}/${path}")
        if(IS_SYMLINK "${directory}")
            message(FATAL_ERROR "Refusing to update a symlinked dependency: ${directory}")
        endif()
        if(EXISTS "${directory}/.git")
            _meshcore_check_checkout("${directory}")
            _meshcore_git("${directory}" revision rev-parse HEAD)
            if("${revision}" STREQUAL "${pin}")
                _meshcore_require_clean("${directory}" FALSE)
            else()
                _meshcore_require_clean("${directory}" TRUE)
                list(APPEND updates "${path}")
            endif()
        else()
            if(EXISTS "${directory}" AND NOT IS_DIRECTORY "${directory}")
                message(FATAL_ERROR "Dependency path is not a directory: ${directory}")
            endif()
            file(GLOB existing LIST_DIRECTORIES TRUE "${directory}/*")
            if(existing)
                message(FATAL_ERROR "Uninitialized dependency contains files: ${directory}. Preserve them manually before initializing the submodule. See docs/Submodules.md.")
            endif()
            list(APPEND updates "${path}")
        endif()
    endforeach()

    foreach(path IN LISTS updates)
        message(STATUS "Git dependencies: initializing/updating ${path} to ${pin_${path}}")
        # Explicit checkout overrides merge/rebase/none update preferences.
        # The three current pinned dependencies contain no nested submodules.
        # Git may fetch a missing object; never use --remote or --force.
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${root}" submodule update --init --checkout -- "${path}"
            RESULT_VARIABLE result
        )
        if(NOT "${result}" STREQUAL "0")
            message(FATAL_ERROR "Could not initialize/update ${path} to ${pin_${path}} (Git result: ${result}). Check connectivity, Git configuration and the dependency checkout, then rerun configuration. See docs/Submodules.md.")
        endif()
    endforeach()

    # Track index/HEAD changes for normal CMake regeneration on pin changes.
    # A manual reconfigure also runs all guards, even without an index change.
    _meshcore_git("${root}" root_index rev-parse --path-format=absolute --git-path index)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${root}/.gitmodules" "${root_index}")
    foreach(path IN LISTS dependencies)
        set(directory "${root}/${path}")
        _meshcore_check_checkout("${directory}")
        _meshcore_git("${directory}" revision rev-parse HEAD)
        if(NOT "${revision}" STREQUAL "${pin_${path}}")
            message(FATAL_ERROR "Incorrect dependency revision: ${path}, expected ${pin_${path}}, found ${revision}")
        endif()
        _meshcore_require_clean("${directory}" FALSE)
        _meshcore_git("${directory}" head_file rev-parse --path-format=absolute --git-path HEAD)
        _meshcore_git("${directory}" index_file rev-parse --path-format=absolute --git-path index)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${head_file}" "${index_file}")
        message(STATUS "Git dependencies: ${path} ready at ${revision}")
    endforeach()
endfunction()
