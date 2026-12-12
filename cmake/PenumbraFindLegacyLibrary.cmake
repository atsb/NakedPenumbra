# Find a third-party library from vcpkg's active triplet or standard system paths.
function(penumbra_import_legacy_library target)
    cmake_parse_arguments(ARG "" "PREFIX;HEADER" "NAMES" ${ARGN})
    if(NOT ARG_PREFIX OR NOT ARG_HEADER OR NOT ARG_NAMES)
        message(FATAL_ERROR "penumbra_import_legacy_library requires PREFIX, HEADER, and NAMES")
    endif()

    set(_include_hints "${_penumbra_include_hints}")
    find_path(${ARG_PREFIX}_INCLUDE_DIR
        NAMES "${ARG_HEADER}"
        HINTS ${_include_hints})
    if(NOT ${ARG_PREFIX}_INCLUDE_DIR)
        message(FATAL_ERROR "Could not locate header '${ARG_HEADER}' for ${target}. Install the matching vcpkg port or set CMAKE_PREFIX_PATH.")
    endif()

    find_library(${ARG_PREFIX}_LIBRARY_RELEASE
        NAMES ${ARG_NAMES}
        HINTS ${_penumbra_release_lib_hints})
    if(NOT ${ARG_PREFIX}_LIBRARY_RELEASE)
        message(FATAL_ERROR "Could not locate ${target} (${ARG_NAMES}) under vcpkg or system paths. Install the matching vcpkg port or provide it via CMAKE_PREFIX_PATH.")
    endif()

    find_library(${ARG_PREFIX}_LIBRARY_DEBUG
        NAMES ${ARG_NAMES}
        HINTS ${_penumbra_debug_lib_hints})
    if(NOT ${ARG_PREFIX}_LIBRARY_DEBUG)
        set(${ARG_PREFIX}_LIBRARY_DEBUG "${${ARG_PREFIX}_LIBRARY_RELEASE}" CACHE FILEPATH
            "Debug library fallback for ${target}" FORCE)
    endif()

    if(NOT TARGET "${target}")
        add_library("${target}" UNKNOWN IMPORTED GLOBAL)
    endif()
    set_target_properties("${target}" PROPERTIES
        IMPORTED_CONFIGURATIONS "DEBUG;RELEASE;RELWITHDEBINFO;MINSIZEREL"
        IMPORTED_LOCATION_DEBUG "${${ARG_PREFIX}_LIBRARY_DEBUG}"
        IMPORTED_LOCATION_RELEASE "${${ARG_PREFIX}_LIBRARY_RELEASE}"
        IMPORTED_LOCATION_RELWITHDEBINFO "${${ARG_PREFIX}_LIBRARY_RELEASE}"
        IMPORTED_LOCATION_MINSIZEREL "${${ARG_PREFIX}_LIBRARY_RELEASE}"
        INTERFACE_INCLUDE_DIRECTORIES "${${ARG_PREFIX}_INCLUDE_DIR}")
endfunction()
