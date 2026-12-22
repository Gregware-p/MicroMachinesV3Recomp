# Title-local adapters for callbacks that are internal to the pinned runtime.
# Keep the submodule checkout pristine, even when several titles share it.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(_hfr_tools "${CMAKE_CURRENT_LIST_DIR}")
set(_hfr_runtime "${PSXRECOMP_ROOT}/runtime/src")
set(_hfr_dir "${CMAKE_CURRENT_BINARY_DIR}/mmv3-hfr")
file(GLOB_RECURSE _hfr_inputs CONFIGURE_DEPENDS
    "${_hfr_tools}/runtime/*.diff"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/hfr/shaders/*"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${_hfr_inputs} "${_hfr_tools}/prepare.py" "${_hfr_tools}/package.toml"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/hfr/modes.inc")
execute_process(
    COMMAND "${Python3_EXECUTABLE}" -B "${_hfr_tools}/prepare.py"
            "${_hfr_runtime}" "${_hfr_dir}"
    OUTPUT_VARIABLE PSX_PRELOADED_MODS OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
foreach(_source main.cpp mod_runtime.cpp gte.cpp gpu_gl_renderer.c)
    set(_input "${_hfr_runtime}/${_source}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_input}")
    list(FIND PSXRECOMP_RUNTIME_SOURCES "${_input}" _index)
    if(_index LESS 0)
        message(FATAL_ERROR "High Frame Rate requires the MMV3 framework pin (${_source})")
    endif()
    list(REMOVE_AT PSXRECOMP_RUNTIME_SOURCES ${_index})
    list(INSERT PSXRECOMP_RUNTIME_SOURCES ${_index} "${_hfr_dir}/src/${_source}")
endforeach()
list(APPEND PSXRECOMP_RUNTIME_INCLUDE_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/hfr"
    "${_hfr_dir}/src" "${_hfr_runtime}")
