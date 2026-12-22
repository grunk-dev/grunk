// SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
//
// SPDX-License-Identifier: MPL-2.0

// grunk::plugin's manifest registry (grunk/plugin/registry.hpp) and load_native's ABI
// fingerprint check (grunk/plugin/loader.hpp).
//
// NATIVE_FIXTURE_SO_PATH, BAD_ABI_FIXTURE_SO_PATH and NATIVE_FIXTURE_MANIFEST_DIR are
// set by CMakeLists.txt: the plain fixture plugin, the same fixture built with a wrong
// GRUNK_PLUGIN_ABI, and the directory grunk_add_plugin_manifest() wrote the plain
// fixture's build-tree manifest to.

#include <gtest/gtest.h>
#include <grunk/dynamic.hpp>
#include <grunk/plugin.hpp>
#include <grunk/recipe.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>

namespace fs = std::filesystem;

namespace {

void set_env(char const* key, std::string const& value)
{
#if defined(_WIN32)
    _putenv_s(key, value.c_str());
#else
    setenv(key, value.c_str(), 1);
#endif
}

void unset_env(char const* key)
{
#if defined(_WIN32)
    _putenv_s(key, "");
#else
    unsetenv(key);
#endif
}

#if defined(_WIN32)
constexpr char path_separator = ';';
#else
constexpr char path_separator = ':';
#endif

void write_file(fs::path const& file, std::string const& content)
{
    fs::create_directories(file.parent_path());
    std::ofstream out(file);
    out << content;
}

// Forward slashes and single quotes: a Windows path's backslashes would be escape
// sequences inside a double-quoted YAML string.
std::string yaml_path(fs::path const& p)
{
    return "'" + p.generic_string() + "'";
}

std::string native_manifest(std::string const& name, fs::path const& library, std::string const& extra = "")
{
    return "name: " + name + "\nversion: 1.0.0\nkind: native\nlibrary: " + yaml_path(library) + "\n" + extra;
}

std::string lua_manifest(std::string const& name, std::string const& script, std::string const& extra = "")
{
    return "name: " + name + "\nversion: 0.1.0\nkind: lua\nscript: " + script + "\n" + extra;
}

bool is_loaded(grunk::state const& state, std::string const& name)
{
    for (auto const& p : state.plugins()) {
        if (p.name == name) {
            return true;
        }
    }
    return false;
}

// Every test gets its own empty "own installation" directory (set_plugin_dir) and an
// unset GRUNK_PLUGIN_PATH, so nothing installed on the machine running the tests is
// ever picked up, and both are restored afterwards.
class PluginRegistry : public ::testing::Test
{
protected:
    void SetUp() override
    {
        std::random_device rd;
        root = fs::temp_directory_path() / ("grunk_plugin_registry_" + std::to_string(rd()) + std::to_string(rd()));
        own = root / "own";
        extra = root / "extra";
        fs::create_directories(own);
        fs::create_directories(extra);

        if (char const* previous = std::getenv("GRUNK_PLUGIN_PATH")) {
            saved_plugin_path = previous;
        }
        unset_env("GRUNK_PLUGIN_PATH");
        grunk::plugin::set_plugin_dir(own);
    }

    void TearDown() override
    {
        grunk::plugin::set_plugin_dir({});
        if (saved_plugin_path) {
            set_env("GRUNK_PLUGIN_PATH", *saved_plugin_path);
        } else {
            unset_env("GRUNK_PLUGIN_PATH");
        }
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    fs::path root;
    fs::path own;
    fs::path extra;
    std::optional<std::string> saved_plugin_path;
};

} // anonymous namespace

TEST(PluginAbi, host_fingerprint_names_grunk_parametric_lua_sol2_and_stdlib)
{
    std::string const abi = grunk::plugin::abi();
    EXPECT_EQ(abi.rfind("grunk-" + std::to_string(grunk_VERSION_MAJOR) + "." + std::to_string(grunk_VERSION_MINOR) + ";", 0), 0u) << abi;
    // passed in by grunk's CMake targets - "unknown" here would mean that wiring broke
    EXPECT_NE(abi.find(";parametric-" + std::to_string(GRUNK_PARAMETRIC_VERSION_MAJOR) + "." +
                       std::to_string(GRUNK_PARAMETRIC_VERSION_MINOR) + ";"), std::string::npos) << abi;
    EXPECT_NE(abi.find(";lua-"), std::string::npos) << abi;
    EXPECT_NE(abi.find(";sol2-"), std::string::npos) << abi;
}

TEST(PluginAbi, load_native_refuses_mismatched_fingerprint_before_registering)
{
    grunk::state grunk;
    try {
        grunk::plugin::detail::load_native(grunk, BAD_ABI_FIXTURE_SO_PATH);
        FAIL() << "load_native accepted a plugin with a mismatched ABI fingerprint";
    } catch (std::runtime_error const& e) {
        std::string const message = e.what();
        EXPECT_NE(message.find("incompatible grunk ABI"), std::string::npos) << message;
        EXPECT_NE(message.find("grunk-0.0-not-this-grunk"), std::string::npos) << message;
    }
    EXPECT_TRUE(grunk.plugins().empty());

    // The matching build of the same plugin still loads into the same state - the
    // refused one never touched it.
    EXPECT_NO_THROW(grunk::plugin::detail::load_native(grunk, NATIVE_FIXTURE_SO_PATH));
    EXPECT_TRUE(is_loaded(grunk, "native_fixture"));
}

TEST_F(PluginRegistry, default_plugin_dir_is_share_grunk_plugins_next_to_the_library)
{
    fs::path const dir = grunk::plugin::default_plugin_dir();
    ASSERT_FALSE(dir.empty());
    EXPECT_EQ(dir.filename(), "plugins");
    EXPECT_EQ(dir.parent_path().filename(), "grunk");

    grunk::plugin::set_plugin_dir({});
    EXPECT_EQ(grunk::plugin::plugin_dir(), dir);
}

TEST_F(PluginRegistry, search_dirs_are_own_dir_then_grunk_plugin_path)
{
    fs::path const second = root / "second";
    set_env("GRUNK_PLUGIN_PATH", extra.string() + path_separator + path_separator + second.string());

    auto const dirs = grunk::plugin::search_dirs();
    ASSERT_EQ(dirs.size(), 3u);
    EXPECT_EQ(dirs[0], own);
    EXPECT_EQ(dirs[1], extra);
    EXPECT_EQ(dirs[2], second);
}

TEST_F(PluginRegistry, find_reports_missing_plugin_and_where_it_looked)
{
    try {
        grunk::plugin::find("nothing_here");
        FAIL() << "find returned a manifest for a plugin that is not installed";
    } catch (std::runtime_error const& e) {
        std::string const message = e.what();
        EXPECT_NE(message.find("nothing_here"), std::string::npos) << message;
        EXPECT_NE(message.find(own.string()), std::string::npos) << message;
    }
}

TEST_F(PluginRegistry, find_rejects_a_name_provided_twice)
{
    write_file(own / "native_fixture.yml", native_manifest("native_fixture", NATIVE_FIXTURE_SO_PATH));
    write_file(extra / "native_fixture.yml", native_manifest("native_fixture", NATIVE_FIXTURE_SO_PATH));
    set_env("GRUNK_PLUGIN_PATH", extra.string());

    try {
        grunk::plugin::find("native_fixture");
        FAIL() << "find silently picked one of two manifests for the same plugin";
    } catch (std::runtime_error const& e) {
        std::string const message = e.what();
        EXPECT_NE(message.find("more than one manifest"), std::string::npos) << message;
    }

    // available() still lists both, so the duplicates can be found.
    auto const all = grunk::plugin::available();
    ASSERT_EQ(all.size(), 2u);
    EXPECT_EQ(all[0].manifest_file.parent_path(), own);
    EXPECT_EQ(all[1].manifest_file.parent_path(), extra);

    // load_manifest pins one of them explicitly.
    grunk::state grunk;
    EXPECT_NO_THROW(grunk::plugin::load_manifest(grunk, extra / "native_fixture.yml"));
    EXPECT_TRUE(is_loaded(grunk, "native_fixture"));
}

// A name comes from a recipe's uses: block - it must never resolve outside the search
// directories (fs::path's operator/ discards the directory for an absolute name).
TEST_F(PluginRegistry, find_rejects_names_that_are_paths)
{
    write_file(root / "outside" / "x.yml", native_manifest("x", NATIVE_FIXTURE_SO_PATH));
    for (std::string const name : {(root / "outside" / "x").string(), std::string("../outside/x"),
                                   std::string("sub/x"), std::string("sub\\x"), std::string(".."),
                                   std::string(""), std::string("C:x"), std::string("-x")}) {
        try {
            grunk::plugin::find(name);
            FAIL() << "find accepted \"" << name << "\" as a plugin name";
        } catch (std::runtime_error const& e) {
            EXPECT_NE(std::string(e.what()).find("not a valid plugin name"), std::string::npos) << e.what();
        }
    }

    write_file(own / "ok_name-2.yml", lua_manifest("ok_name-2", "x.lua"));
    EXPECT_EQ(grunk::plugin::find("ok_name-2").name, "ok_name-2");
}

TEST_F(PluginRegistry, search_dirs_drop_respellings_of_the_same_directory)
{
    std::string const sep(1, fs::path::preferred_separator);
    set_env("GRUNK_PLUGIN_PATH", own.string() + sep + path_separator + extra.string() + sep + sep +
                                     path_separator + (extra / ".").string());
    auto const dirs = grunk::plugin::search_dirs();
    ASSERT_EQ(dirs.size(), 2u);
    EXPECT_EQ(dirs[0], own);
    EXPECT_EQ(dirs[1], extra);

    write_file(own / "native_fixture.yml", native_manifest("native_fixture", NATIVE_FIXTURE_SO_PATH));
    EXPECT_NO_THROW(grunk::plugin::find("native_fixture"));

#if !defined(_WIN32)
    // A symlink to an already searched directory is the same directory.
    fs::create_directory_symlink(own, root / "own_link");
    set_env("GRUNK_PLUGIN_PATH", (root / "own_link").string());
    EXPECT_EQ(grunk::plugin::search_dirs().size(), 1u);
    EXPECT_NO_THROW(grunk::plugin::find("native_fixture"));
#endif
}

TEST_F(PluginRegistry, available_skips_unrelated_and_malformed_yaml)
{
    write_file(own / "good.yml", lua_manifest("good", "good.lua"));
    write_file(own / "wing.grr.yml", "version: 1\nfeatures: {}\n");     // a recipe, not a manifest
    write_file(own / "broken.yml", "name: broken\nversion: 1\n");        // a manifest without kind
    write_file(extra / "also_good.yml", lua_manifest("also_good", "x.lua"));
    set_env("GRUNK_PLUGIN_PATH", extra.string());

    std::vector<grunk::plugin::ManifestError> errors;
    auto const all = grunk::plugin::available(&errors);
    ASSERT_EQ(all.size(), 2u);
    EXPECT_EQ(all[0].name, "good");
    EXPECT_EQ(all[1].name, "also_good");
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].file.filename(), "broken.yml");
    EXPECT_NE(errors[0].message.find("kind"), std::string::npos) << errors[0].message;

    EXPECT_EQ(grunk::plugin::available().size(), 2u);
}

TEST_F(PluginRegistry, read_manifest_resolves_paths_relative_to_itself)
{
    write_file(own / "rel.yml", lua_manifest("rel", "scripts/rel.lua", "depends: [a, b]\n"));
    auto const m = grunk::plugin::read_manifest(own / "rel.yml");
    EXPECT_EQ(m.name, "rel");
    EXPECT_EQ(m.version, "0.1.0");
    EXPECT_EQ(m.kind, "lua");
    EXPECT_EQ(m.path, (own / "scripts" / "rel.lua").lexically_normal());
    EXPECT_EQ(m.depends, (std::vector<std::string>{"a", "b"}));
}

TEST_F(PluginRegistry, read_manifest_rejects_malformed_manifests)
{
    write_file(own / "wrong_stem.yml", lua_manifest("other", "x.lua"));
    EXPECT_THROW(grunk::plugin::read_manifest(own / "wrong_stem.yml"), std::runtime_error);

    write_file(own / "bad_kind.yml", "name: bad_kind\nversion: 1\nkind: python\nscript: x.py\n");
    EXPECT_THROW(grunk::plugin::read_manifest(own / "bad_kind.yml"), std::runtime_error);

    write_file(own / "no_library.yml", "name: no_library\nversion: 1\nkind: native\n");
    EXPECT_THROW(grunk::plugin::read_manifest(own / "no_library.yml"), std::runtime_error);

    write_file(own / "bad_depends.yml", lua_manifest("bad_depends", "x.lua", "depends: just_one\n"));
    EXPECT_THROW(grunk::plugin::read_manifest(own / "bad_depends.yml"), std::runtime_error);
}

// The manifest grunk_add_plugin_manifest() generated at build time, found through
// GRUNK_PLUGIN_PATH - the workflow for using a plugin straight from its build tree.
TEST_F(PluginRegistry, load_by_name_through_cmake_generated_build_manifest)
{
    set_env("GRUNK_PLUGIN_PATH", NATIVE_FIXTURE_MANIFEST_DIR);

    grunk::state grunk;
    grunk::PluginInfo info = grunk::plugin::load(grunk, "native_fixture");
    EXPECT_EQ(info.name, "native_fixture");
    EXPECT_EQ(info.version, "1.0.0");

    auto penv = grunk.create_parametric_env();
    ASSERT_TRUE(penv.eval(R"(
        u = grunk.feature(3.)
        x = native_fixture.twice(native_fixture.FixtureType.new(u))
    )").valid());
    EXPECT_NEAR(penv.get_feature("x").value().as<double>(), 6.0, 1e-15);

    // Already loaded: returned as is, not loaded a second time.
    EXPECT_NO_THROW(grunk::plugin::load(grunk, "native_fixture"));
    EXPECT_EQ(grunk.plugins().size(), 1u);
}

TEST_F(PluginRegistry, load_loads_dependencies_first)
{
    write_file(own / "helpers.lua", "function scale(x) return 10 * x end\n");
    write_file(own / "helpers.yml", lua_manifest("helpers", "helpers.lua"));
    write_file(own / "native_fixture.yml", native_manifest("native_fixture", NATIVE_FIXTURE_SO_PATH, "depends: [helpers]\n"));

    grunk::state grunk;
    grunk::plugin::load(grunk, "native_fixture");

    ASSERT_EQ(grunk.plugins().size(), 2u);
    EXPECT_EQ(grunk.plugins()[0].name, "helpers");
    EXPECT_EQ(grunk.plugins()[0].version, "0.1.0");
    EXPECT_EQ(grunk.plugins()[1].name, "native_fixture");

    auto penv = grunk.create_parametric_env();
    ASSERT_TRUE(penv.eval(R"(
        u = grunk.feature(3.)
        x = helpers.scale(native_fixture.twice(native_fixture.FixtureType.new(u)))
    )").valid());
    EXPECT_NEAR(penv.get_feature("x").value().as<double>(), 60.0, 1e-12);
}

TEST_F(PluginRegistry, load_fails_on_missing_dependency_without_loading_anything)
{
    write_file(own / "native_fixture.yml", native_manifest("native_fixture", NATIVE_FIXTURE_SO_PATH, "depends: [absent]\n"));

    grunk::state grunk;
    try {
        grunk::plugin::load(grunk, "native_fixture");
        FAIL() << "load succeeded despite a missing dependency";
    } catch (std::runtime_error const& e) {
        std::string const message = e.what();
        EXPECT_NE(message.find("\"absent\""), std::string::npos) << message;
    }
    EXPECT_TRUE(grunk.plugins().empty());
}

TEST_F(PluginRegistry, load_detects_dependency_cycles)
{
    write_file(own / "a.lua", "x = 1\n");
    write_file(own / "b.lua", "y = 2\n");
    write_file(own / "a.yml", lua_manifest("a", "a.lua", "depends: [b]\n"));
    write_file(own / "b.yml", lua_manifest("b", "b.lua", "depends: [a]\n"));

    grunk::state grunk;
    try {
        grunk::plugin::load(grunk, "a");
        FAIL() << "load succeeded despite a dependency cycle";
    } catch (std::runtime_error const& e) {
        std::string const message = e.what();
        EXPECT_NE(message.find("cycle"), std::string::npos) << message;
    }
    EXPECT_TRUE(grunk.plugins().empty());
}

TEST_F(PluginRegistry, load_rejects_library_registering_under_another_name)
{
    write_file(own / "not_the_fixture.yml", native_manifest("not_the_fixture", NATIVE_FIXTURE_SO_PATH));

    grunk::state grunk;
    EXPECT_THROW(grunk::plugin::load(grunk, "not_the_fixture"), std::runtime_error);
    EXPECT_TRUE(grunk.plugins().empty());
    EXPECT_FALSE(grunk.name_occupied("native_fixture"));
}

namespace {

// A recipe using the fixture plugin, written by a state that loaded it explicitly.
std::string recipe_using_native_fixture()
{
    grunk::state writer;
    grunk::plugin::detail::load_native(writer, NATIVE_FIXTURE_SO_PATH);
    auto u = writer.feature(3.).with_id("u");
    auto recipe = writer.create_recipe();
    recipe["u"] = u;
    recipe.eval("x = native_fixture.twice(native_fixture.FixtureType.new(u))");
    recipe.tag();
    return recipe.to_string();
}

} // anonymous namespace

TEST_F(PluginRegistry, autoload_loads_plugins_a_recipe_uses)
{
    std::string const yaml = recipe_using_native_fixture();
    ASSERT_NE(yaml.find("native_fixture: 1.0.0"), std::string::npos) << yaml;
    write_file(own / "native_fixture.yml", native_manifest("native_fixture", NATIVE_FIXTURE_SO_PATH));

    // Without autoload, reading the recipe still requires the plugin to be loaded.
    {
        grunk::state reader;
        auto recipe = reader.create_recipe();
        EXPECT_THROW(recipe.populate_from_string(yaml), grunk::io_error);
    }

    grunk::state reader;
    grunk::plugin::enable_autoload(reader);
    auto recipe = reader.create_recipe();
    ASSERT_NO_THROW(recipe.populate_from_string(yaml));
    EXPECT_TRUE(is_loaded(reader, "native_fixture"));

    auto x = recipe.get_feature("x");
    EXPECT_NEAR(x.value().as<double>(), 6.0, 1e-15);
    recipe.get_feature("u").set_value(5.0);
    EXPECT_NEAR(x.value().as<double>(), 10.0, 1e-15);
}

TEST_F(PluginRegistry, autoload_reports_why_a_plugin_could_not_be_loaded)
{
    std::string const yaml = recipe_using_native_fixture();
    // Not installed anywhere this time.

    grunk::state reader;
    grunk::plugin::enable_autoload(reader);
    auto recipe = reader.create_recipe();
    try {
        recipe.populate_from_string(yaml);
        FAIL() << "populate_from_string succeeded without the plugin being installed";
    } catch (grunk::io_error const& e) {
        std::string const message = e.what();
        EXPECT_NE(message.find("could not be loaded automatically"), std::string::npos) << message;
        EXPECT_NE(message.find("no plugin \"native_fixture\" is installed"), std::string::npos) << message;
    }

    // disable_autoload restores the plain "not loaded" refusal.
    grunk::plugin::disable_autoload(reader);
    auto recipe2 = reader.create_recipe();
    try {
        recipe2.populate_from_string(yaml);
        FAIL() << "populate_from_string succeeded without the plugin being loaded";
    } catch (grunk::io_error const& e) {
        std::string const message = e.what();
        EXPECT_EQ(message.find("automatically"), std::string::npos) << message;
    }
}
