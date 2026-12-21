# SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
#
# SPDX-License-Identifier: MPL-2.0

# SHARED - see ../../CMakeLists.txt's RPATH comment: one dynamically-linked copy of
# grunk's dispatch state per process, not a statically-embedded copy per consumer.
add_library(grunk_plugin SHARED loader.cpp registry.cpp)
add_library(grunk::plugin ALIAS grunk_plugin)

# see ../core/CMakeLists.txt's own comment on why this is needed for find_package(grunk)
set_target_properties(grunk_plugin PROPERTIES EXPORT_NAME plugin)

target_compile_features(grunk_plugin PUBLIC cxx_std_17)
target_link_libraries(grunk_plugin PRIVATE ${CMAKE_DL_LIBS})

# registry.cpp reads plugin manifests (YAML) - see registry.hpp.
target_link_libraries(grunk_plugin PRIVATE yaml-cpp::yaml-cpp)

# registry.cpp's default_plugin_dir() finds this installation's plugin manifests
# relative to the installed grunk_plugin library itself, so an installed prefix stays
# relocatable (conda relocates prefixes on install). A DLL is installed to the RUNTIME
# destination (bindir), everything else to the LIBRARY destination (libdir) - see
# install(TARGETS grunk_plugin) below. Must match the destination
# grunk_add_plugin_manifest (cmake/grunkPluginManifest.cmake) installs manifests to.
if (WIN32)
  set(_grunk_plugin_libdir "${CMAKE_INSTALL_BINDIR}")
else()
  set(_grunk_plugin_libdir "${CMAKE_INSTALL_LIBDIR}")
endif()
set(_grunk_plugin_manifestdir "${CMAKE_INSTALL_DATADIR}/grunk/plugins")
foreach(_dir_var _grunk_plugin_libdir _grunk_plugin_manifestdir)
  if (NOT IS_ABSOLUTE "${${_dir_var}}")
    set(${_dir_var} "${CMAKE_INSTALL_PREFIX}/${${_dir_var}}")
  endif()
endforeach()
file(RELATIVE_PATH _grunk_plugin_dir_relative "${_grunk_plugin_libdir}" "${_grunk_plugin_manifestdir}")
target_compile_definitions(grunk_plugin PRIVATE GRUNK_PLUGIN_DIR_RELATIVE="${_grunk_plugin_dir_relative}")

# grunk::state's constructor unconditionally registers RecipeCaller/Recipe::SubRecipe
# whenever GRUNK_WITH_RECIPE is on (grunk/dynamic/state.hpp's init(), gated by the same
# macro grunk_dynamic itself compile-defines) - so any consumer that actually
# instantiates a grunk::state needs grunk::recipe's compiled definitions linked in too,
# not just grunk::dynamic's headers. grunk::dynamic can't link grunk::recipe itself
# (grunk::recipe already links grunk::dynamic - that would be circular), so grunk::plugin,
# sitting above both, is what closes the gap for anyone who links only grunk::plugin
# (as plugin authors are told to - see docs/usage.rst's "Writing Plugins" section).
if (GRUNK_WITH_RECIPE)
  target_link_libraries(grunk_plugin PUBLIC grunk::recipe)
else()
  target_link_libraries(grunk_plugin PUBLIC grunk::dynamic)
endif()

# Lets grunk/grunk.hpp's own `#ifdef GRUNK_WITH_PLUGIN` (mirroring GRUNK_WITH_DYNAMIC/
# GRUNK_WITH_RECIPE) know to pull in plugin.hpp, for anything linking grunk::plugin
# (directly or transitively via the grunk umbrella target).
target_compile_definitions(grunk_plugin PUBLIC GRUNK_WITH_PLUGIN)

target_include_directories(grunk_plugin PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/..>
  # loader.hpp includes "grunk/version.hpp", generated into this build's own
  # binary directory (see ../CMakeLists.txt's configure_file).
  $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}>
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>
  $<INSTALL_INTERFACE:include>
  # see ../core/CMakeLists.txt's own comment on why this second entry is needed
  $<INSTALL_INTERFACE:include/grunk/plugin>
)

install(TARGETS grunk_plugin
        EXPORT grunkTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

# install headers
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}
        DESTINATION include/grunk
        FILES_MATCHING
        REGEX ".*\\.(h|hpp|hxx|inl)$"
        PATTERN "CMakeFiles" EXCLUDE
        PATTERN ".git" EXCLUDE
)
