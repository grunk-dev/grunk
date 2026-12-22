// SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
//
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "grunk/plugin/loader.hpp"

#include <filesystem>
#include <string>
#include <vector>

/**
 * @file
 * @brief Finding installed plugins by name, through their manifests.
 *
 * An installed plugin ships a small YAML manifest, `<name>.yml`, next to the other
 * installed plugins' manifests in `<prefix>/share/grunk/plugins/`:
 *
 * @code{.yaml}
 * name: occt            # must equal the file name's stem and, for a native plugin,
 *                       # the name its grunk_plugin_info() reports
 * version: 0.1.0
 * kind: native          # native | lua
 * library: ../../../lib/libocct_plugin.so   # kind: native - relative to this file
 * # script: occt_helpers.lua                 # kind: lua    - relative to this file
 * depends: [other]      # optional - grunk plugins to load first
 * @endcode
 *
 * Paths are relative to the manifest's own directory (absolute paths are allowed too),
 * so an installed prefix stays relocatable. The CMake function
 * grunk_add_plugin_manifest (cmake/grunkPluginManifest.cmake, available after
 * `find_package(grunk)`) writes and installs this file for a plugin target.
 *
 * Plugins are looked up in exactly one installation - plugin_dir(), the
 * `share/grunk/plugins` directory of the prefix grunk itself is installed in - plus the
 * directories in the GRUNK_PLUGIN_PATH environment variable, meant for plugin
 * development (e.g. a plugin's own build tree). There is deliberately no ordered,
 * first-match-wins search over several prefixes: a plugin from another environment
 * would be linked against that environment's libraries (e.g. a different OCCT build),
 * which fails in ways that are hard to trace. A name found in more than one directory
 * is therefore an error (see find), not a silent preference.
 *
 * @ingroup plugin
 */

namespace grunk::plugin {

/**
 * @brief The contents of one plugin manifest (see this file's own documentation for
 * the format).
 *
 * @ingroup plugin
 */
struct Manifest
{
    std::string name;
    std::string version;
    /// "native" or "lua"
    std::string kind;
    /// the native library (kind "native") or Lua script (kind "lua"), resolved to an
    /// absolute path
    std::filesystem::path path;
    /// names of the grunk plugins to load before this one
    std::vector<std::string> depends;
    /// the manifest file itself
    std::filesystem::path manifest_file;
};

/**
 * @brief read_manifest reads and validates one manifest file.
 *
 * @throws std::runtime_error if the file cannot be read or is malformed
 */
Manifest read_manifest(std::filesystem::path const& file);

/**
 * @brief default_plugin_dir returns the manifest directory of the prefix the
 * grunk_plugin library itself is installed in (`<prefix>/share/grunk/plugins`,
 * derived from the library's own location at run time).
 *
 * This is only correct for a regular `cmake --install` layout. Grunk's Python package
 * bundles its own copy of the library inside the package directory, so it calls
 * set_plugin_dir with its environment's prefix when imported instead.
 */
std::filesystem::path default_plugin_dir();

/**
 * @brief set_plugin_dir replaces the directory plugin_dir() returns, for this process.
 * An empty path restores default_plugin_dir().
 */
void set_plugin_dir(std::filesystem::path const& dir);

/**
 * @brief plugin_dir returns the manifest directory of this grunk's own installation:
 * the value of the last set_plugin_dir call, or default_plugin_dir().
 */
std::filesystem::path plugin_dir();

/**
 * @brief search_dirs returns every directory manifests are looked up in: plugin_dir()
 * first, then each entry of the GRUNK_PLUGIN_PATH environment variable (separated by
 * `:`, or `;` on Windows), read anew on every call. Directories that do not exist are
 * included; they simply contain no manifests.
 */
std::vector<std::filesystem::path> search_dirs();

/// A `*.yml` file in a search directory that looks like a manifest but could not be read.
struct ManifestError
{
    std::filesystem::path file;
    std::string message;
};

/**
 * @brief available reads every manifest (`*.yml`) in search_dirs(), in that order.
 *
 * A name provided by more than one directory is listed once per directory - find
 * rejects such a name, but a listing should show where the duplicates are.
 *
 * Search directories may hold other YAML files too (a plugin's build tree, recipes):
 * a file whose stem is not a valid plugin name (e.g. `wing.grr.yml`) is skipped
 * silently, and one that is a valid name but fails read_manifest is skipped and, if
 * @p errors is given, reported there - one bad file never hides the others.
 */
std::vector<Manifest> available(std::vector<ManifestError>* errors = nullptr);

/**
 * @brief find returns the manifest of the plugin called @p name.
 *
 * A plugin name is a letter or `_`, followed by letters, digits, `_` or `-`; anything
 * else (a path, `..`) is refused, so a recipe's `uses:` block can never point outside
 * the search directories.
 *
 * @throws std::runtime_error if @p name is not a valid plugin name, if no directory
 *         in search_dirs() has a manifest for @p name, or if more than one does
 */
Manifest find(std::string const& name);

/**
 * @brief load loads the plugin called @p name into @p state, found via find, after
 * first loading the plugins it depends on (recursively, in dependency order).
 *
 * A plugin already loaded into @p state under that name - by this function or any
 * other means - is not loaded again; its existing PluginInfo is returned.
 *
 * @throws std::runtime_error if a plugin or one of its dependencies cannot be found,
 *         the dependencies form a cycle, or loading fails (see detail::load_native/load_script)
 */
PluginInfo load(state& state, std::string const& name);

/**
 * @brief load_manifest loads the plugin described by the manifest file @p file into
 * @p state, after loading its dependencies via load. Use this to pin a plugin to one
 * particular manifest, bypassing find's lookup by name (and its duplicate check) for
 * that plugin only.
 *
 * @throws std::runtime_error under the same conditions as load
 */
PluginInfo load_manifest(state& state, std::filesystem::path const& file);

/**
 * @brief enable_autoload makes @p state load plugins that a recipe's `uses:` block
 * names but that are not loaded yet, via load (see state::set_plugin_resolver).
 * Recipes then need no explicit load calls before they are read.
 */
void enable_autoload(state& state);

/**
 * @brief disable_autoload undoes enable_autoload: a recipe naming a plugin that is
 * not loaded is rejected again.
 */
void disable_autoload(state& state);

} // namespace grunk::plugin
