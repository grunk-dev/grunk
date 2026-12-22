# SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
#
# SPDX-License-Identifier: MPL-2.0

cmake_minimum_required(VERSION 3.15)

project(grunk VERSION 0.6.0)
set(CMAKE_CXX_STANDARD 17)

# grunk must be consumed as a pre-built dependency via find_package(grunk) - never vendored into
# another project's build via add_subdirectory()/FetchContent_MakeAvailable(). See README.md's
# "Consuming grunk" section for why (a real, previously-confirmed ODR/dispatch bug from having two
# independently-compiled copies of grunk in one process). Fail fast here with an explanation instead
# of the confusing "grunk/version.hpp: No such file or directory" this used to produce deep inside
# recipe.hpp, caused by version.hpp only ever being generated into this project's own binary dir.
if (NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    message(FATAL_ERROR
        "grunk cannot be configured as a CMake subproject (add_subdirectory()/FetchContent). Build "
        "and install grunk on its own, then consume it from your project via find_package(grunk). "
        "See this repository's README.md, \"Consuming grunk\", for why vendoring/static linking are "
        "unsupported by design."
    )
endif()

include(GNUInstallDirs)

# grunk_recipe/grunk_plugin (and the umbrella `grunk` target) are built as SHARED
# libraries (see grunk/CMakeLists.txt, grunk/recipe/CMakeLists.txt,
# grunk/plugin/CMakeLists.txt) so that every consumer loaded into one process - this
# repo's own Python bindings (python/), and any downstream native plugin that links
# grunk::plugin (grunk-occt, grunk-adolc, ...) - dynamically links against the same
# physical .so/.dylib/.dll instead of each statically embedding its own private copy.
# Static embedding is what caused a real, confirmed bug: grunk::dynamic's dispatch
# state (DynamicFeature's type/base-class registry, grunk/dynamic/state.hpp) lives as
# ordinary member data on grunk::state, but the *code* that reads/writes it still gets
# compiled separately into each consumer when statically linked - two independently
# compiled copies of "the same" logic loaded into one process is a well-known ELF/
# Mach-O symbol-interposition hazard (see grunk-occt's own DESIGN.md, "A related
# hazard, found outside the AD case"), and was observed to produce exactly the wrong-
# dispatch symptom a plugin-registration/recipe-dispatch split like this would predict.
#
# CMAKE_INSTALL_RPATH_USE_LINK_PATH is *supposed* to bake the absolute path of every
# directly-linked library into each target's installed RPATH automatically - but
# empirically (confirmed via the generated cmake_install.cmake's own RPATH_CHANGE
# calls) it does not pick up Lua/yaml-cpp here, because grunk_recipe/grunk_plugin only
# reach them *transitively*, through grunk::dynamic's own INTERFACE link requirements
# (grunk/dynamic/CMakeLists.txt's `target_link_libraries(grunk_dynamic INTERFACE ...
# ${LUA_LIBRARIES})`) rather than a direct target_link_libraries call of their own -
# kept on regardless, as defense in depth for anything that *does* link directly, but
# not relied on alone. The pixi/conda environment's own lib directory is added
# explicitly instead, the same "fixed, known, non-relocated absolute path" treatment
# every other part of this project's own build already gives that environment (e.g.
# CMAKE_PREFIX_PATH=$CONDA_PREFIX, set by pixi's own activation).
#
# The $ORIGIN/@loader_path entries let an installed grunk find its own sibling
# libraries (grunk_plugin needing grunk_recipe) even if the install tree as a whole is
# copied elsewhere - additive with the absolute-path entries above, not exclusive of
# them. No effect on Windows - RPATH does not exist there; a Windows DLL is instead
# found by being installed into the same directory as whatever loads it (see each
# target's own RUNTIME DESTINATION, already correctly separated from LIBRARY/ARCHIVE
# DESTINATION throughout this project, in anticipation of exactly this).
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
if (DEFINED ENV{CONDA_PREFIX})
    list(APPEND CMAKE_INSTALL_RPATH "$ENV{CONDA_PREFIX}/${CMAKE_INSTALL_LIBDIR}")
endif()
if (APPLE)
    list(APPEND CMAKE_INSTALL_RPATH "@loader_path" "@loader_path/../${CMAKE_INSTALL_LIBDIR}")
elseif (NOT WIN32)
    list(APPEND CMAKE_INSTALL_RPATH "$ORIGIN" "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
endif()

set(CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake" ${CMAKE_MODULE_PATH})

option(GRUNK_WITH_TASKFLOW "Builds grunk with multi-threading support using Taskflow" ON)
option(GRUNK_WITH_DYNAMIC  "Builds the grunk::dynamic library, for dynamic parametric models" ON)
option(GRUNK_WITH_RECIPE   "Builds the grunk::recipe library, for exporting and importing recipes from/to yaml format" ON)
option(GRUNK_WITH_PLUGIN   "Builds the grunk::plugin library, for loading runtime plugins. Requires GRUNK_WITH_DYNAMIC" ON)
option(GRUNK_PYTHON        "Build python bindings using pybind11" OFF)
option(GRUNK_TESTS         "Build unit tests using GTest" OFF)
option(GRUNK_BUILD_DOCS    "Build documentation (requires doxygen and sphinx)" OFF)
option(GRUNK_PYTHON_USE_INSTALLED
    "Build only the Python bindings, linked against an already installed grunk (find_package(grunk)) instead of building grunk's libraries and bundling a copy of them into the Python package"
    OFF)

# grunk::plugin (grunk/plugin/CMakeLists.txt) links grunk::dynamic (directly, or via
# grunk::recipe) unconditionally, so building it without GRUNK_WITH_DYNAMIC would
# otherwise fail deep inside that subdirectory with an opaque "target not found" error.
# Catch the actual missing dependency here instead, with a message that says what to do.
if (GRUNK_WITH_PLUGIN AND NOT GRUNK_WITH_DYNAMIC)
    message(FATAL_ERROR
        "GRUNK_WITH_PLUGIN=ON requires GRUNK_WITH_DYNAMIC=ON (grunk::plugin is built on top "
        "of grunk::dynamic). Either enable GRUNK_WITH_DYNAMIC or disable GRUNK_WITH_PLUGIN."
    )
endif()

# If scikit-build (SKBUILD) is driving the build (i.e. when building wheels),
# enable Python bindings by default so the `python/` subdirectory is
# processed and the nanobind extension is built and packaged.
if(DEFINED SKBUILD)
    message(STATUS "SKBUILD detected: enabling Python bindings (GRUNK_PYTHON=ON)")
    set(GRUNK_PYTHON ON CACHE BOOL "Build python bindings using nanobind" FORCE)
endif()

# When building Python bindings (or when SKBUILD drives the build), grunk's static
# libraries are linked into the nanobind extension module (a shared object) and must be
# position-independent - enable PIC globally for the whole build in that case.
if(DEFINED SKBUILD OR GRUNK_PYTHON)
    message(STATUS "Enabling position independent code for building shared extension modules")
    # This causes targets (including STATIC libraries) to be built with -fPIC
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

# The conda package builds grunk's libraries once (libgrunk) and its Python bindings
# separately (grunk) against them, so a process loading both the bindings and native
# plugins has exactly one copy of each grunk library, the environment's own (see the
# grunk recipe on conda-forge). Nothing else of this file applies to that build.
if (GRUNK_PYTHON_USE_INSTALLED)
    if (NOT GRUNK_PYTHON)
        message(FATAL_ERROR "GRUNK_PYTHON_USE_INSTALLED=ON requires GRUNK_PYTHON=ON (or a scikit-build build)")
    endif()
    find_package(grunk ${PROJECT_VERSION} EXACT CONFIG REQUIRED)
    add_subdirectory(python)
    return()
endif()


# conan creates FindPackage.cmake files in the CMAKE_BINARY_DIR
set(CMAKE_MODULE_PATH ${CMAKE_BINARY_DIR} ${CMAKE_MODULE_PATH})
set(CMAKE_PREFIX_PATH ${CMAKE_BINARY_DIR} ${CMAKE_PREFIX_PATH})

# find dependencies
find_package(parametric REQUIRED)

if (GRUNK_WITH_TASKFLOW)
    find_package(Taskflow REQUIRED)
endif()

if (GRUNK_WITH_DYNAMIC)
    find_package(sol2 REQUIRED)
    find_package(Lua REQUIRED)
endif()

# grunk::recipe (YAML recipes) and grunk::plugin (YAML plugin manifests) both need it.
if (GRUNK_WITH_RECIPE OR GRUNK_WITH_PLUGIN)
    find_package(yaml-cpp REQUIRED)
endif()

# Windows specific: export all symbols
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)

# A native grunk plugin (a shared library) may link grunk's own static libraries into
# itself - e.g. GRUNK_TESTS' plugin_native_fixture, or any downstream plugin project
# that doesn't set this itself (as examples/cpp/cad_autodiff's own CMakeLists.txt
# does) - which requires those libraries to be compiled position-independent. Scope
# this to grunk's own targets (built by the add_subdirectory(grunk) call just below)
# rather than setting CMAKE_POSITION_INDEPENDENT_CODE for the rest of this build too -
# GRUNK_WITH_PLUGIN defaults ON, and it should not silently change the PIC default for
# unrelated targets like tests/runUnitTests. If the block above already enabled PIC
# globally (SKBUILD/GRUNK_PYTHON), leave it as-is rather than narrowing it here.
if (GRUNK_WITH_PLUGIN AND NOT CMAKE_POSITION_INDEPENDENT_CODE)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set(_grunk_plugin_pic_scoped TRUE)
endif()

add_subdirectory(grunk)

if (_grunk_plugin_pic_scoped)
    unset(CMAKE_POSITION_INDEPENDENT_CODE)
    unset(_grunk_plugin_pic_scoped)
endif()

if (GRUNK_TESTS)
    add_subdirectory(tests/cpp)
endif()

if (GRUNK_PYTHON)
    add_subdirectory(python)
endif()

if (GRUNK_BUILD_DOCS)
    add_subdirectory(docs)
endif()

# Create a package configuration file
include(CMakePackageConfigHelpers)
# SameMinorVersion: while grunk is 0.x, a minor version is the boundary of the plugin
# ABI (see GRUNK_PLUGIN_ABI in grunk/plugin/loader.hpp) - find_package(grunk 0.5) must
# not accept a grunk 0.6.
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/grunkConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion
)

install(
    EXPORT grunkTargets
    FILE grunkTargets.cmake
    NAMESPACE grunk::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/grunk
)

configure_package_config_file(
    "${PROJECT_SOURCE_DIR}/cmake/grunkConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/grunkConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/grunk
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/grunkConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/grunkConfigVersion.cmake"
    # grunk_add_plugin_manifest() for plugin projects - included by grunkConfig.cmake.
    "${PROJECT_SOURCE_DIR}/cmake/grunkPluginManifest.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/grunk
)
