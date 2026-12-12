# Self-contained macOS .app bundle finalizer.
#
# Ensures Contents/Frameworks and Contents/Resources exist inside the bundle,
# recursively copies all non-system dynamic libraries and frameworks referenced
# by the executable (and its transitive dependencies) into Contents/Frameworks,
# rewrites Mach-O install names to @rpath/..., verifies @executable_path/../Frameworks
# is present in LC_RPATH, and ad-hoc signs the bundle (required on Apple Silicon).
#
# Expected -D variables:
#   APP_BUNDLE        Path to PenumbraOverture.app
#   EXECUTABLE        Path to PenumbraOverture.app/Contents/MacOS/PenumbraOverture
#   SEARCH_DIRS_CSV   Optional ',' delimited directories to search for dylibs/frameworks

cmake_minimum_required(VERSION 3.25)

if(NOT APP_BUNDLE OR NOT EXISTS "${APP_BUNDLE}")
    message(FATAL_ERROR "BundleMacOSApp.cmake: APP_BUNDLE does not exist: '${APP_BUNDLE}'")
endif()
if(NOT EXECUTABLE OR NOT EXISTS "${EXECUTABLE}")
    message(FATAL_ERROR "BundleMacOSApp.cmake: EXECUTABLE does not exist: '${EXECUTABLE}'")
endif()

set(CONTENTS_DIR "${APP_BUNDLE}/Contents")
set(MACOS_DIR "${CONTENTS_DIR}/MacOS")
set(FRAMEWORKS_DIR "${CONTENTS_DIR}/Frameworks")
set(RESOURCES_DIR "${CONTENTS_DIR}/Resources")

file(MAKE_DIRECTORY "${FRAMEWORKS_DIR}")
file(MAKE_DIRECTORY "${RESOURCES_DIR}")

set(SEARCH_DIRS "")
if(DEFINED SEARCH_DIRS_CSV AND NOT "${SEARCH_DIRS_CSV}" STREQUAL "")
    string(REPLACE "," ";" SEARCH_DIRS "${SEARCH_DIRS_CSV}")
endif()
list(APPEND SEARCH_DIRS "${FRAMEWORKS_DIR}" "/opt/homebrew/lib" "/usr/local/lib" "/Library/Frameworks")
list(REMOVE_DUPLICATES SEARCH_DIRS)

find_program(OTOOL_EXECUTABLE otool REQUIRED)
find_program(INSTALL_NAME_TOOL_EXECUTABLE install_name_tool REQUIRED)
find_program(CODESIGN_EXECUTABLE codesign)

function(_penumbra_is_system_lib dep out_var)
    if(dep MATCHES "^/System/Library/" OR dep MATCHES "^/usr/lib/")
        set(${out_var} TRUE PARENT_SCOPE)
    else()
        set(${out_var} FALSE PARENT_SCOPE)
    endif()
endfunction()

function(_penumbra_get_macho_deps macho_file out_deps)
    execute_process(
        COMMAND "${OTOOL_EXECUTABLE}" -L "${macho_file}"
        OUTPUT_VARIABLE _otool_out
        RESULT_VARIABLE _otool_res
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT _otool_res EQUAL 0)
        message(FATAL_ERROR "otool -L failed for '${macho_file}'")
    endif()

    string(REPLACE "\n" ";" _lines "${_otool_out}")
    set(_result "")
    set(_idx 0)
    foreach(_line IN LISTS _lines)
        math(EXPR _idx "${_idx} + 1")
        # Line 1 is "<path>:"
        if(_idx EQUAL 1)
            continue()
        endif()
        string(STRIP "${_line}" _trimmed)
        if(_trimmed MATCHES "^(.+) \\(compatibility version ")
            set(_dep "${CMAKE_MATCH_1}")
            list(APPEND _result "${_dep}")
        endif()
    endforeach()
    set(${out_deps} "${_result}" PARENT_SCOPE)
endfunction()

function(_penumbra_resolve_dep dep loader_dir out_resolved)
    set(_found "")
    if(dep MATCHES "^@rpath/(.+)$")
        set(_rel "${CMAKE_MATCH_1}")
        foreach(_dir IN LISTS SEARCH_DIRS)
            if(EXISTS "${_dir}/${_rel}")
                set(_found "${_dir}/${_rel}")
                break()
            endif()
        endforeach()
        if(NOT _found AND EXISTS "${loader_dir}/${_rel}")
            set(_found "${loader_dir}/${_rel}")
        endif()
    elseif(dep MATCHES "^@loader_path/(.+)$")
        set(_rel "${CMAKE_MATCH_1}")
        if(EXISTS "${loader_dir}/${_rel}")
            set(_found "${loader_dir}/${_rel}")
        else()
            get_filename_component(_base "${_rel}" NAME)
            foreach(_dir IN LISTS SEARCH_DIRS)
                if(EXISTS "${_dir}/${_base}")
                    set(_found "${_dir}/${_base}")
                    break()
                endif()
            endforeach()
        endif()
    elseif(dep MATCHES "^@executable_path/(.+)$")
        set(_rel "${CMAKE_MATCH_1}")
        if(EXISTS "${MACOS_DIR}/${_rel}")
            set(_found "${MACOS_DIR}/${_rel}")
        endif()
    else()
        if(EXISTS "${dep}")
            set(_found "${dep}")
        else()
            get_filename_component(_base "${dep}" NAME)
            foreach(_dir IN LISTS SEARCH_DIRS)
                if(EXISTS "${_dir}/${_base}")
                    set(_found "${_dir}/${_base}")
                    break()
                endif()
            endforeach()
        endif()
    endif()
    set(${out_resolved} "${_found}" PARENT_SCOPE)
endfunction()

# Ensure executable has @executable_path/../Frameworks in LC_RPATH.
execute_process(
    COMMAND "${OTOOL_EXECUTABLE}" -l "${EXECUTABLE}"
    OUTPUT_VARIABLE _rpath_out
    RESULT_VARIABLE _rpath_res)
if(_rpath_res EQUAL 0 AND NOT _rpath_out MATCHES "@executable_path/\\.\\./Frameworks")
    execute_process(
        COMMAND "${INSTALL_NAME_TOOL_EXECUTABLE}" -add_rpath "@executable_path/../Frameworks" "${EXECUTABLE}"
        RESULT_VARIABLE _add_rpath_res)
    if(NOT _add_rpath_res EQUAL 0)
        message(WARNING "Could not add @executable_path/../Frameworks rpath to '${EXECUTABLE}'")
    endif()
endif()

# Breadth-first copy & rewrite of all non-system dylibs and frameworks.
set(_queue "${EXECUTABLE}")
set(_visited "")
set(_bundled_items "")

while(_queue)
    list(POP_FRONT _queue _current)
    list(FIND _visited "${_current}" _seen_idx)
    if(NOT _seen_idx EQUAL -1)
        continue()
    endif()
    list(APPEND _visited "${_current}")

    get_filename_component(_current_dir "${_current}" DIRECTORY)
    get_filename_component(_current_name "${_current}" NAME)

    _penumbra_get_macho_deps("${_current}" _deps)
    foreach(_dep IN LISTS _deps)
        _penumbra_is_system_lib("${_dep}" _is_sys)
        if(_is_sys)
            continue()
        endif()

        # Skip a dylib's own install ID entry (otool -L prints a dylib's own ID as line 2).
        get_filename_component(_dep_name "${_dep}" NAME)
        if(NOT "${_current}" STREQUAL "${EXECUTABLE}" AND "${_dep_name}" STREQUAL "${_current_name}")
            continue()
        endif()

        _penumbra_resolve_dep("${_dep}" "${_current_dir}" _resolved)
        if(NOT _resolved)
            message(WARNING "BundleMacOSApp.cmake: Could not locate non-system dependency '${_dep}' referenced by '${_current}'")
            continue()
        endif()

        # Check whether this dependency is inside a non-system .framework bundle.
        if(_resolved MATCHES "^(.+)/([^/]+\\.framework)/(.+)$")
            set(_fw_parent "${CMAKE_MATCH_1}")
            set(_fw_name "${CMAKE_MATCH_2}")
            set(_fw_inner "${CMAKE_MATCH_3}")
            set(_fw_src "${_fw_parent}/${_fw_name}")
            set(_fw_dst "${FRAMEWORKS_DIR}/${_fw_name}")
            set(_fw_bin "${_fw_dst}/${_fw_inner}")
            set(_new_ref "@rpath/${_fw_name}/${_fw_inner}")

            if(NOT EXISTS "${_fw_dst}")
                message(STATUS "Bundling macOS framework: ${_fw_name}")
                file(COPY "${_fw_src}" DESTINATION "${FRAMEWORKS_DIR}")
                execute_process(COMMAND chmod -R u+w "${_fw_dst}")
                execute_process(
                    COMMAND "${INSTALL_NAME_TOOL_EXECUTABLE}" -id "${_new_ref}" "${_fw_bin}"
                    RESULT_VARIABLE _id_res)
                list(APPEND _bundled_items "${_fw_dst}")
                list(APPEND _queue "${_fw_bin}")
            endif()
        else()
            set(_dest_dylib "${FRAMEWORKS_DIR}/${_dep_name}")
            set(_new_ref "@rpath/${_dep_name}")

            if(NOT EXISTS "${_dest_dylib}")
                file(REAL_PATH "${_resolved}" _real_src)
                message(STATUS "Bundling macOS dylib: ${_dep_name} (from ${_real_src})")
                file(COPY_FILE "${_real_src}" "${_dest_dylib}")
            endif()
            list(FIND _bundled_items "${_dest_dylib}" _already_processed)
            if(_already_processed EQUAL -1)
                execute_process(COMMAND chmod u+w "${_dest_dylib}")
                execute_process(
                    COMMAND "${INSTALL_NAME_TOOL_EXECUTABLE}" -id "${_new_ref}" "${_dest_dylib}"
                    RESULT_VARIABLE _id_res)
                if(NOT _id_res EQUAL 0)
                    message(FATAL_ERROR "install_name_tool -id failed for '${_dest_dylib}'")
                endif()
                list(APPEND _bundled_items "${_dest_dylib}")
                list(APPEND _queue "${_dest_dylib}")
            endif()
        endif()

        if(NOT "${_dep}" STREQUAL "${_new_ref}")
            execute_process(
                COMMAND "${INSTALL_NAME_TOOL_EXECUTABLE}" -change "${_dep}" "${_new_ref}" "${_current}"
                RESULT_VARIABLE _chg_res)
            if(NOT _chg_res EQUAL 0)
                message(FATAL_ERROR "install_name_tool -change failed for '${_dep}' -> '${_new_ref}' in '${_current}'")
            endif()
        endif()
    endforeach()
endwhile()

# Ad-hoc sign bundled libraries/frameworks inside-out, then the .app bundle itself.
# Apple Silicon (arm64) requires valid code signatures after install_name_tool edits.
if(CODESIGN_EXECUTABLE)
    file(GLOB _fw_entries "${FRAMEWORKS_DIR}/*.dylib" "${FRAMEWORKS_DIR}/*.framework")
    foreach(_entry IN LISTS _fw_entries)
        execute_process(
            COMMAND "${CODESIGN_EXECUTABLE}" --force --sign - --timestamp=none "${_entry}"
            RESULT_VARIABLE _cs_res)
        if(NOT _cs_res EQUAL 0)
            message(WARNING "codesign failed for '${_entry}'")
        endif()
    endforeach()
    execute_process(
        COMMAND "${CODESIGN_EXECUTABLE}" --force --sign - --timestamp=none "${APP_BUNDLE}"
        RESULT_VARIABLE _cs_app_res)
    if(NOT _cs_app_res EQUAL 0)
        message(WARNING "codesign failed for '${APP_BUNDLE}'")
    endif()
endif()
