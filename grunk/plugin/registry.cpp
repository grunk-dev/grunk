// SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
//
// SPDX-License-Identifier: MPL-2.0

#include "grunk/plugin/registry.hpp"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <stdexcept>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// Set by CMakeLists.txt: the path from the directory the grunk_plugin library is
// installed in (CMAKE_INSTALL_LIBDIR, or CMAKE_INSTALL_BINDIR for a Windows DLL) to
// CMAKE_INSTALL_DATADIR/grunk/plugins.
#ifndef GRUNK_PLUGIN_DIR_RELATIVE
#define GRUNK_PLUGIN_DIR_RELATIVE "../share/grunk/plugins"
#endif

namespace grunk::plugin {

namespace fs = std::filesystem;

namespace {

std::mutex& plugin_dir_mutex()
{
    static std::mutex m;
    return m;
}

std::optional<fs::path>& plugin_dir_override()
{
    static std::optional<fs::path> dir;
    return dir;
}

// The file this very library was loaded from - any function defined in it will do as
// the address to look up.
fs::path own_library_file()
{
#if defined(_WIN32)
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&own_library_file), &module)) {
        return {};
    }
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        DWORD const size = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (size == 0) {
            return {};
        }
        if (size < buffer.size()) {
            buffer.resize(size);
            return fs::path(buffer);
        }
        buffer.resize(buffer.size() * 2);
    }
#else
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(&own_library_file), &info) == 0 || info.dli_fname == nullptr) {
        return {};
    }
    return fs::absolute(fs::path(info.dli_fname));
#endif
}

std::string required_string(YAML::Node const& node, char const* key, fs::path const& file)
{
    YAML::Node value = node[key];
    if (!value || !value.IsScalar() || value.Scalar().empty()) {
        throw std::runtime_error(
            "grunk::plugin: manifest \"" + file.string() + "\" has no \"" + key + "\" entry"
        );
    }
    return value.Scalar();
}

// A plugin name becomes a file name (find) and arrives from untrusted recipes
// (autoload), so it must never be able to form a path: no separators, no "..", no
// absolute or drive-qualified spelling. A letter or '_', then letters, digits, '_' or '-'.
bool is_valid_name(std::string const& name)
{
    auto const alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    auto const digit = [](char c) { return c >= '0' && c <= '9'; };
    if (name.empty() || !alpha(name.front())) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [&](char c) { return alpha(c) || digit(c) || c == '-'; });
}

// Absolute and lexically normal, without a trailing separator: "/a/b/" and "/a/b"
// must compare equal.
fs::path normalized_dir(fs::path const& dir)
{
    fs::path p = fs::absolute(dir).lexically_normal();
    if (!p.has_filename() && p.has_relative_path()) {
        p = p.parent_path();
    }
    return p;
}

// Same directory or file, also when spelled differently (symlinks, case on
// case-insensitive file systems); falls back to comparing spellings if either does
// not exist.
bool same_location(fs::path const& a, fs::path const& b)
{
    if (a == b) {
        return true;
    }
    std::error_code ec;
    bool const equivalent = fs::equivalent(a, b, ec);
    return !ec && equivalent;
}

fs::path resolve_relative_to(fs::path const& p, fs::path const& base_dir)
{
    return (p.is_absolute() ? p : base_dir / p).lexically_normal();
}

bool is_loaded(state const& state, std::string const& name, PluginInfo* info_out = nullptr)
{
    for (PluginInfo const& p : state.plugins()) {
        if (p.name == name) {
            if (info_out) {
                *info_out = p;
            }
            return true;
        }
    }
    return false;
}

PluginInfo load_by_name(state& state, std::string const& name, std::vector<std::string>& loading);

PluginInfo load_resolved(state& state, Manifest const& manifest, std::vector<std::string>& loading)
{
    PluginInfo existing;
    if (is_loaded(state, manifest.name, &existing)) {
        return existing;
    }

    if (std::find(loading.begin(), loading.end(), manifest.name) != loading.end()) {
        std::string chain;
        for (std::string const& n : loading) {
            chain += n + " -> ";
        }
        throw std::runtime_error(
            "grunk::plugin::load: plugin dependencies form a cycle: " + chain + manifest.name
        );
    }
    loading.push_back(manifest.name);

    for (std::string const& dep : manifest.depends) {
        try {
            load_by_name(state, dep, loading);
        } catch (std::exception const& e) {
            throw std::runtime_error(
                "grunk::plugin::load: cannot load \"" + dep + "\", which plugin \"" + manifest.name +
                "\" depends on: " + e.what()
            );
        }
    }

    PluginInfo info;
    if (manifest.kind == "native") {
        info = detail::load_native(state, manifest.path);
        if (info.name != manifest.name) {
            // load_native refuses an occupied name, so this plugin was not loaded
            // before - it is safe to forget it again.
            state.forget_plugin(info.name);
            throw std::runtime_error(
                "grunk::plugin::load: \"" + manifest.path.string() + "\" registers itself as plugin \"" +
                info.name + "\", but its manifest \"" + manifest.manifest_file.string() + "\" names it \"" +
                manifest.name + "\""
            );
        }
    } else {
        info = PluginInfo{manifest.name, manifest.version};
        load_script(state, info, manifest.path);
    }

    loading.pop_back();
    return info;
}

PluginInfo load_by_name(state& state, std::string const& name, std::vector<std::string>& loading)
{
    PluginInfo existing;
    if (is_loaded(state, name, &existing)) {
        return existing;
    }
    return load_resolved(state, find(name), loading);
}

} // anonymous namespace

Manifest read_manifest(fs::path const& file)
{
    YAML::Node node;
    try {
        node = YAML::LoadFile(file.string());
    } catch (std::exception const& e) {
        throw std::runtime_error("grunk::plugin: cannot read manifest \"" + file.string() + "\": " + e.what());
    }
    if (!node.IsMap()) {
        throw std::runtime_error("grunk::plugin: manifest \"" + file.string() + "\" is not a YAML mapping");
    }

    Manifest m;
    m.manifest_file = fs::absolute(file).lexically_normal();
    fs::path const base_dir = m.manifest_file.parent_path();

    m.name = required_string(node, "name", file);
    if (!is_valid_name(m.name)) {
        throw std::runtime_error(
            "grunk::plugin: manifest \"" + file.string() + "\" has invalid plugin name \"" + m.name +
            "\" (expected a letter or '_', then letters, digits, '_' or '-')"
        );
    }
    if (m.name != file.stem().string()) {
        throw std::runtime_error(
            "grunk::plugin: manifest \"" + file.string() + "\" names plugin \"" + m.name +
            "\" - a manifest's file name must be the plugin's name (\"" + m.name + ".yml\")"
        );
    }
    m.version = required_string(node, "version", file);
    m.kind = required_string(node, "kind", file);
    if (m.kind == "native") {
        m.path = resolve_relative_to(required_string(node, "library", file), base_dir);
    } else if (m.kind == "lua") {
        m.path = resolve_relative_to(required_string(node, "script", file), base_dir);
    } else {
        throw std::runtime_error(
            "grunk::plugin: manifest \"" + file.string() + "\" has unknown kind \"" + m.kind +
            "\" (expected \"native\" or \"lua\")"
        );
    }

    if (YAML::Node depends = node["depends"]) {
        if (!depends.IsSequence()) {
            throw std::runtime_error(
                "grunk::plugin: manifest \"" + file.string() + "\": \"depends\" must be a list of plugin names"
            );
        }
        for (YAML::Node const& dep : depends) {
            m.depends.push_back(dep.as<std::string>());
        }
    }
    return m;
}

fs::path default_plugin_dir()
{
    fs::path const lib = own_library_file();
    if (lib.empty()) {
        return {};
    }
    return normalized_dir(lib.parent_path() / GRUNK_PLUGIN_DIR_RELATIVE);
}

void set_plugin_dir(fs::path const& dir)
{
    std::lock_guard<std::mutex> lock(plugin_dir_mutex());
    if (dir.empty()) {
        plugin_dir_override().reset();
    } else {
        plugin_dir_override() = normalized_dir(dir);
    }
}

fs::path plugin_dir()
{
    {
        std::lock_guard<std::mutex> lock(plugin_dir_mutex());
        if (plugin_dir_override()) {
            return *plugin_dir_override();
        }
    }
    return default_plugin_dir();
}

std::vector<fs::path> search_dirs()
{
    std::vector<fs::path> dirs;
    if (fs::path own = plugin_dir(); !own.empty()) {
        dirs.push_back(own);
    }

    char const* env = std::getenv("GRUNK_PLUGIN_PATH");
    if (env == nullptr) {
        return dirs;
    }
#if defined(_WIN32)
    char const separator = ';';
#else
    char const separator = ':';
#endif
    std::string const value(env);
    std::size_t start = 0;
    while (start <= value.size()) {
        std::size_t end = value.find(separator, start);
        if (end == std::string::npos) {
            end = value.size();
        }
        if (end > start) {
            fs::path dir = normalized_dir(fs::path(value.substr(start, end - start)));
            bool const seen = std::any_of(dirs.begin(), dirs.end(), [&](fs::path const& d) {
                return same_location(d, dir);
            });
            if (!seen) {
                dirs.push_back(std::move(dir));
            }
        }
        start = end + 1;
    }
    return dirs;
}

std::vector<Manifest> available(std::vector<ManifestError>* errors)
{
    std::vector<Manifest> manifests;
    for (fs::path const& dir : search_dirs()) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) {
            continue;
        }
        std::vector<fs::path> files;
        for (fs::directory_entry const& entry : fs::directory_iterator(dir, ec)) {
            // A stem that cannot be a plugin name (wing.grr.yml, a CI config) is not a
            // manifest - other YAML files may share a plugin's build tree.
            if (entry.is_regular_file(ec) && entry.path().extension() == ".yml" &&
                is_valid_name(entry.path().stem().string())) {
                files.push_back(entry.path());
            }
        }
        std::sort(files.begin(), files.end());
        for (fs::path const& file : files) {
            try {
                manifests.push_back(read_manifest(file));
            } catch (std::exception const& e) {
                if (errors) {
                    errors->push_back(ManifestError{file, e.what()});
                }
            }
        }
    }
    return manifests;
}

Manifest find(std::string const& name)
{
    if (!is_valid_name(name)) {
        throw std::runtime_error(
            "grunk::plugin::find: \"" + name + "\" is not a valid plugin name (expected a letter or '_', "
            "then letters, digits, '_' or '-')"
        );
    }
    std::vector<fs::path> const dirs = search_dirs();
    std::vector<fs::path> found;
    for (fs::path const& dir : dirs) {
        std::error_code ec;
        fs::path const file = dir / (name + ".yml");
        bool const seen = std::any_of(found.begin(), found.end(), [&](fs::path const& f) {
            return same_location(f, file);
        });
        if (!seen && fs::is_regular_file(file, ec)) {
            found.push_back(file);
        }
    }

    if (found.empty()) {
        std::string searched;
        for (fs::path const& dir : dirs) {
            searched += "\n  " + dir.string();
        }
        throw std::runtime_error(
            "grunk::plugin::find: no plugin \"" + name + "\" is installed (no " + name +
            ".yml in any of:" + (searched.empty() ? std::string(" <none>") : searched) +
            ")"
        );
    }
    if (found.size() > 1) {
        std::string files;
        for (fs::path const& file : found) {
            files += "\n  " + file.string();
        }
        throw std::runtime_error(
            "grunk::plugin::find: plugin \"" + name + "\" is provided by more than one manifest:" + files +
            "\nRemove the directory you do not mean from GRUNK_PLUGIN_PATH, or pin one with load_manifest."
        );
    }
    return read_manifest(found.front());
}

PluginInfo load(state& state, std::string const& name)
{
    std::vector<std::string> loading;
    return load_by_name(state, name, loading);
}

PluginInfo load_manifest(state& state, fs::path const& file)
{
    std::vector<std::string> loading;
    return load_resolved(state, read_manifest(file), loading);
}

void enable_autoload(state& state)
{
    // The resolver lives in state's own Lua VM, so capturing state by reference
    // cannot outlive it (see state::set_plugin_resolver).
    state.set_plugin_resolver([&state](std::string const& name) { load(state, name); });
}

void disable_autoload(state& state)
{
    state.set_plugin_resolver(nullptr);
}

} // namespace grunk::plugin
