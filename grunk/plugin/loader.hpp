// SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
//
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "grunk/dynamic/state.hpp"
#include "grunk/version.hpp"

#include <exception>
#include <filesystem>
#include <string>

/**
 * @brief Marks a native plugin's two entry-point definitions (grunk_plugin_info,
 * grunk_plugin_register - see below) for cross-platform symbol export.
 *
 * On Linux/macOS, `extern "C"` alone is enough - GCC/Clang export a shared library's
 * symbols by default. On Windows, a DLL exports nothing by default; a symbol needs
 * either `__declspec(dllexport)` on its definition (what this macro adds) or the
 * whole plugin project needs `CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON` (what grunk's own
 * top-level CMakeLists.txt sets for itself, but which a separate, third-party
 * plugin project - e.g. examples/cpp/cad_autodiff's geoml_plugin - would need to set
 * too, not inherit). Prefixing both entry points with this macro instead means a
 * plugin's source is portable across all three platforms without either project
 * needing to know which.
 *
 * @ingroup plugin
 */
#if defined(_WIN32)
#define GRUNK_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define GRUNK_PLUGIN_EXPORT extern "C"
#endif

#define GRUNK_PLUGIN_DETAIL_STR2(x) #x
#define GRUNK_PLUGIN_DETAIL_STR(x) GRUNK_PLUGIN_DETAIL_STR2(x)

/**
 * @brief GRUNK_PLUGIN_ABI_STDLIB names the C++ standard library (and its ABI-relevant
 * mode) the including translation unit is compiled against - one component of
 * GRUNK_PLUGIN_ABI below.
 *
 * Besides which library it is, this records the modes that change the layout of
 * standard containers: libstdc++'s debug mode (_GLIBCXX_DEBUG) and, for the MSVC STL,
 * the iterator debug level (_ITERATOR_DEBUG_LEVEL) together with the debug or release
 * runtime (/MDd vs /MD, i.e. _DEBUG), which also differ in their heaps.
 *
 * @ingroup plugin
 */
#if defined(_LIBCPP_VERSION)
#if defined(_LIBCPP_ABI_VERSION)
#define GRUNK_PLUGIN_ABI_STDLIB "libc++-abi" GRUNK_PLUGIN_DETAIL_STR(_LIBCPP_ABI_VERSION)
#else
#define GRUNK_PLUGIN_ABI_STDLIB "libc++"
#endif
#elif defined(__GLIBCXX__)
#if defined(_GLIBCXX_USE_CXX11_ABI)
#define GRUNK_PLUGIN_ABI_LIBSTDCXX "libstdc++-cxx11abi" GRUNK_PLUGIN_DETAIL_STR(_GLIBCXX_USE_CXX11_ABI)
#else
#define GRUNK_PLUGIN_ABI_LIBSTDCXX "libstdc++"
#endif
#if defined(_GLIBCXX_DEBUG)
#define GRUNK_PLUGIN_ABI_STDLIB GRUNK_PLUGIN_ABI_LIBSTDCXX "-debug"
#else
#define GRUNK_PLUGIN_ABI_STDLIB GRUNK_PLUGIN_ABI_LIBSTDCXX
#endif
#elif defined(_MSC_VER)
#if defined(_DEBUG)
#define GRUNK_PLUGIN_ABI_MSVC_RUNTIME "msvc-debug"
#else
#define GRUNK_PLUGIN_ABI_MSVC_RUNTIME "msvc-release"
#endif
#if defined(_ITERATOR_DEBUG_LEVEL)
#define GRUNK_PLUGIN_ABI_STDLIB GRUNK_PLUGIN_ABI_MSVC_RUNTIME "-idl" GRUNK_PLUGIN_DETAIL_STR(_ITERATOR_DEBUG_LEVEL)
#else
#define GRUNK_PLUGIN_ABI_STDLIB GRUNK_PLUGIN_ABI_MSVC_RUNTIME
#endif
#else
#define GRUNK_PLUGIN_ABI_STDLIB "unknown-stdlib"
#endif

/**
 * @brief GRUNK_PLUGIN_ABI_PARAMETRIC is the major.minor version of the parametric
 * library the including translation unit is compiled against - one component of
 * GRUNK_PLUGIN_ABI below. parametric is header-only and defines no version macros of
 * its own, so grunk's CMake targets pass its version in: grunk's own build from its
 * find_package(parametric), and a consumer of an installed grunk from the parametric
 * that grunkConfig.cmake finds for it (not the one grunk was built with).
 *
 * @ingroup plugin
 */
#if defined(GRUNK_PARAMETRIC_VERSION_MAJOR) && defined(GRUNK_PARAMETRIC_VERSION_MINOR)
#define GRUNK_PLUGIN_ABI_PARAMETRIC \
    GRUNK_PLUGIN_DETAIL_STR(GRUNK_PARAMETRIC_VERSION_MAJOR) "." GRUNK_PLUGIN_DETAIL_STR(GRUNK_PARAMETRIC_VERSION_MINOR)
#else
#define GRUNK_PLUGIN_ABI_PARAMETRIC "unknown"
#endif

#if defined(SOL_VERSION_STRING)
#define GRUNK_PLUGIN_ABI_SOL SOL_VERSION_STRING
#else
#define GRUNK_PLUGIN_ABI_SOL "unknown"
#endif

/**
 * @brief GRUNK_PLUGIN_ABI is the ABI fingerprint a native plugin and the host it is
 * loaded into must share: grunk's major.minor version, parametric's major.minor version
 * (see GRUNK_PLUGIN_ABI_PARAMETRIC), the Lua version (LUA_VERSION_NUM), the sol2 version
 * and the C++ standard library with its ABI-relevant modes (see GRUNK_PLUGIN_ABI_STDLIB),
 * e.g. "grunk-0.5;parametric-0.3;lua-504;sol2-3.5.0;libstdc++-cxx11abi1".
 *
 * GRUNK_PLUGIN_INFO exports the value the plugin itself was compiled with as
 * `grunk_plugin_abi()`, and detail::load_native compares it with abi() - the value
 * grunk's own grunk_plugin library was compiled with - before calling any other entry
 * point of the plugin. A mismatch would otherwise be silent undefined behavior (see
 * register_fn_t).
 *
 * The compiler is deliberately not part of it: GCC and Clang share the Itanium C++ ABI,
 * and MSVC and clang-cl the MSVC ABI, which has been stable since Visual Studio 2015 -
 * the standard library decides the layout of the types crossing the plugin boundary.
 * A plugin needing a newer libstdc++ than the host's fails to load with a clear error
 * of its own.
 *
 * This is a safety net on top of a package manager's own version pins, not a
 * replacement for them. Known gaps:
 * - grunk's headers (grunk::state is header-only) can change between commits sharing
 *   one major.minor version; only releases are kept apart, by the package pins.
 * - Lua's own build configuration (luaconf.h, e.g. its number type, or Lua built as
 *   C++) and sol2's configuration macros are not recorded - grunk's CMake targets pass
 *   SOL_ALL_SAFETIES_ON on to every consumer, but a plugin built without them may differ.
 * - libc++'s debug and hardening modes are not recorded, only its ABI version.
 * - A plugin built without grunk's CMake targets gets "unknown" for parametric, and is
 *   refused, unless it defines GRUNK_PARAMETRIC_VERSION_MAJOR/_MINOR itself.
 * - The versions of a plugin's own dependencies (e.g. two OCCT builds) are not seen.
 *
 * Defined only if not already defined, so tests can build a deliberately mismatching
 * fixture.
 *
 * @ingroup plugin
 */
#ifndef GRUNK_PLUGIN_ABI
#define GRUNK_PLUGIN_ABI \
    "grunk-" GRUNK_PLUGIN_DETAIL_STR(grunk_VERSION_MAJOR) "." GRUNK_PLUGIN_DETAIL_STR(grunk_VERSION_MINOR) \
    ";parametric-" GRUNK_PLUGIN_ABI_PARAMETRIC \
    ";lua-" GRUNK_PLUGIN_DETAIL_STR(LUA_VERSION_NUM) \
    ";sol2-" GRUNK_PLUGIN_ABI_SOL \
    ";" GRUNK_PLUGIN_ABI_STDLIB
#endif

/**
 * @brief Defines a plugin's `grunk_plugin_abi` entry point, returning the
 * GRUNK_PLUGIN_ABI fingerprint the plugin was compiled with. Part of GRUNK_PLUGIN_INFO -
 * a plugin never needs to use this directly. Returns a plain `char const*`, so unlike
 * grunk_plugin_info it is safe to call even if the plugin's C++ ABI does not match the
 * host's, which is exactly when it matters.
 */
#define GRUNK_PLUGIN_ABI_ENTRY_POINT \
    GRUNK_PLUGIN_EXPORT char const* grunk_plugin_abi() { return GRUNK_PLUGIN_ABI; }

namespace grunk::plugin {

/**
 * @brief The fixed, name-independent ABI a native grunk plugin (a plain C++ plugin,
 * or a compiled-Lua/SWIG shim - see load_native) exports, so a generic loader can
 * look up both symbols without already knowing the plugin's name:
 *
 * @code
 * GRUNK_PLUGIN_EXPORT grunk::PluginInfo grunk_plugin_info();
 * GRUNK_PLUGIN_EXPORT char const* grunk_plugin_register(grunk::state& state, grunk::PluginInfo const& info);
 * @endcode
 *
 * `grunk_plugin_info` reports the plugin's identity. `grunk_plugin_register` is
 * handed that same PluginInfo back (rather than needing its own hardcoded copy), does
 * whatever registration its kind requires, and reports failure by *returning* a
 * pointer to a null-terminated error message (owned by the plugin, valid until the
 * next call into it - see GRUNK_PLUGIN_REGISTER below) rather than by throwing - a
 * plain C++ exception is not safe to unwind across the dlopen/dlsym boundary between
 * this library and the plugin's own shared object unless both were built with the
 * exact same compiler, C++ standard library, and grunk/sol2/Lua versions; when that
 * assumption doesn't hold (a real risk once plugins are built as separate projects,
 * as every example plugin already is), an uncaught exception crossing the boundary is
 * undefined behavior - typically std::terminate(), which kills the whole host process
 * before load_native's own rollback (state::forget_plugin) ever gets to run.
 *
 * Do not implement `grunk_plugin_register` by hand - use the GRUNK_PLUGIN_REGISTER
 * macro, which generates the correct, exception-safe entry point around an ordinary
 * function/lambda that itself still just returns void and is free to throw: the
 * macro's own try/catch runs entirely on the plugin's side of the boundary (an
 * ordinary, in-process call, not a dlopen/dlsym one), so no exception ever needs to
 * unwind across it - only the resulting `char const*` does, which is always ABI-safe.
 *
 * `grunk_plugin_info` itself is small enough to still write by hand
 * (`GRUNK_PLUGIN_EXPORT grunk::PluginInfo grunk_plugin_info() { return
 * grunk::PluginInfo{name, version}; }`), but prefer the GRUNK_PLUGIN_INFO macro
 * below instead - same generated code, plus an MSVC warning suppression a
 * hand-written version won't have.
 *
 * @code
 * // pure C++ plugin
 * namespace {
 * void register_my_plugin(grunk::state& state, grunk::PluginInfo const& info) {
 *     auto ns = state.begin_plugin(info);
 *     ns.register_type<gp_Pnt>("gp_Pnt") ... ;
 * }
 * }
 * GRUNK_PLUGIN_INFO("my_plugin", "1.0.0")
 * GRUNK_PLUGIN_REGISTER(register_my_plugin)
 *
 * // compiled-Lua (SWIG) shim
 * namespace {
 * void register_adtl(grunk::state& state, grunk::PluginInfo const& info) {
 *     auto ns = state.load_compiled_plugin(info, luaopen_adtl);
 *     ns.register_external_type("adouble", ns["adouble"]);
 * }
 * }
 * GRUNK_PLUGIN_INFO("adtl", "1.0.0")
 * GRUNK_PLUGIN_REGISTER(register_adtl)
 * @endcode
 *
 * A pre-built namespace table is deliberately not part of this ABI: load_compiled_plugin
 * must mint its own table (the module's own table from state::load_module), so a table
 * the loader pre-created via state::begin_plugin would be redundant/wrong for that
 * path. Passing `(state&, info)` lets each kind call whichever of
 * state::begin_plugin/state::load_compiled_plugin actually fits its own shape.
 *
 * Even with GRUNK_PLUGIN_REGISTER, `state&`/`PluginInfo const&` themselves still cross
 * the boundary as real C++ objects (not an opaque/stable C ABI), so this only removes
 * the *exception-unwinding* half of the cross-toolchain hazard - a plugin still needs
 * to be built against the same grunk/sol2/Lua versions as the host, and with a
 * compiler/standard library ABI-compatible with it, or its calls into `state` are
 * themselves undefined behavior regardless of this macro.
 *
 * @ingroup plugin
 */
using info_fn_t = PluginInfo (*)();
using register_fn_t = char const* (*)(state&, PluginInfo const&);

/**
 * @brief Defines a plugin's `grunk_plugin_info` entry point, reporting its identity
 * as @p name/@p version.
 *
 * Equivalent to writing `GRUNK_PLUGIN_EXPORT grunk::PluginInfo grunk_plugin_info()
 * { return grunk::PluginInfo{name, version}; }` by hand (this header's own doc
 * comment still shows that form, since it's what the ABI actually requires
 * conceptually) - this macro additionally suppresses MSVC's C4190 ("'
 * grunk_plugin_info' has C-linkage specified, but returns 'grunk::PluginInfo'
 * which is incompatible with C") and Clang's equivalent `-Wreturn-type-c-linkage`
 * around just this one declaration (GCC has no equivalent diagnostic for this
 * case, nothing to suppress there).
 *
 * The warning is a real, general MSVC/Clang diagnostic - `extern "C"` functions
 * aren't supposed to return non-POD C++ types (`PluginInfo` holds two `std::string`
 * members) - but not a bug here: `GRUNK_PLUGIN_EXPORT`'s `extern "C"` is used
 * purely to keep this symbol's name unmangled for `load_native`'s dlsym/
 * GetProcAddress lookup (see `GRUNK_PLUGIN_EXPORT`'s own doc comment), not to claim
 * genuine C ABI compatibility for the return value - a plugin already has to be
 * built against the same grunk/compiler/standard-library ABI as the host
 * regardless (see `register_fn_t`'s own doc comment on this same, already-accepted
 * cross-toolchain assumption), so a real C++ object crossing this boundary is
 * expected, not accidental.
 *
 * @param name the plugin's own PluginInfo::name
 * @param version the plugin's own PluginInfo::version
 */
#if defined(_MSC_VER)
#define GRUNK_PLUGIN_INFO(name, version) \
    __pragma(warning(push)) \
    __pragma(warning(disable : 4190)) \
    GRUNK_PLUGIN_EXPORT grunk::PluginInfo grunk_plugin_info() { return grunk::PluginInfo{name, version}; } \
    __pragma(warning(pop)) \
    GRUNK_PLUGIN_ABI_ENTRY_POINT
#elif defined(__clang__)
// Clang's equivalent of MSVC's C4190 above - same "real in general, not a bug
// here" reasoning (see this macro's own doc comment). GCC has no equivalent
// diagnostic for this case, so it gets the plain, unsuppressed definition below.
#define GRUNK_PLUGIN_INFO(name, version) \
    _Pragma("clang diagnostic push") \
    _Pragma("clang diagnostic ignored \"-Wreturn-type-c-linkage\"") \
    GRUNK_PLUGIN_EXPORT grunk::PluginInfo grunk_plugin_info() { return grunk::PluginInfo{name, version}; } \
    _Pragma("clang diagnostic pop") \
    GRUNK_PLUGIN_ABI_ENTRY_POINT
#else
#define GRUNK_PLUGIN_INFO(name, version) \
    GRUNK_PLUGIN_EXPORT grunk::PluginInfo grunk_plugin_info() { return grunk::PluginInfo{name, version}; } \
    GRUNK_PLUGIN_ABI_ENTRY_POINT
#endif

/**
 * @brief Defines a plugin's `grunk_plugin_register` entry point around @p fn (a
 * `void(grunk::state&, grunk::PluginInfo const&)` function or lambda-convertible-to-
 * function-pointer that does the plugin's actual registration and is free to throw
 * any std::exception on failure, exactly like the pre-GRUNK_PLUGIN_REGISTER examples
 * in this header's own doc comment used to).
 *
 * The generated entry point catches on the plugin's own side of the dlopen/dlsym
 * boundary (never across it - see register_fn_t's doc comment for why that matters)
 * and reports failure as a `char const*` instead: nullptr on success, or a
 * null-terminated message on failure, valid until the next call into
 * `grunk_plugin_register` in this same shared library (it is stored in a
 * function-local static, not returned by value, to keep the ABI a single, trivially
 * copyable pointer).
 *
 * @param fn the plugin's actual registration function/lambda
 */
#define GRUNK_PLUGIN_REGISTER(fn) \
    GRUNK_PLUGIN_EXPORT char const* grunk_plugin_register(grunk::state& grunk_plugin_register_state, grunk::PluginInfo const& grunk_plugin_register_info) \
    { \
        static thread_local std::string grunk_plugin_register_error_message; \
        try { \
            (fn)(grunk_plugin_register_state, grunk_plugin_register_info); \
            return nullptr; \
        } catch (std::exception const& grunk_plugin_register_exc) { \
            grunk_plugin_register_error_message = grunk_plugin_register_exc.what(); \
            return grunk_plugin_register_error_message.c_str(); \
        } catch (...) { \
            grunk_plugin_register_error_message = "unknown exception (not derived from std::exception)"; \
            return grunk_plugin_register_error_message.c_str(); \
        } \
    }

namespace detail {

/**
 * @brief load_native loads a shared library at @p path (a `.so`/`.dylib` on
 * Linux/macOS, a `.dll` on Windows) and invokes its `grunk_plugin_info`/
 * `grunk_plugin_register` entry points against @p state, per the fixed native ABI
 * documented above.
 *
 * This generalizes the dlopen/dlsym-style dance examples/cpp/cad_autodiff's
 * src/main.cpp used to hand-roll once per plugin, with a bespoke symbol name and no
 * shared identity/bookkeeping: load the library, look up both fixed symbols, call
 * `grunk_plugin_info()` then `grunk_plugin_register(state, info)`. What the plugin's
 * own `grunk_plugin_register` does with that call is entirely up to the plugin - this
 * loader never needs to know whether it is a plain C++ plugin or a compiled-Lua/SWIG
 * shim, or which platform it's running on (see loader.cpp for the
 * dlopen/dlsym vs. LoadLibrary/GetProcAddress split).
 *
 * The loaded library handle is intentionally never released (dlclose/FreeLibrary) -
 * on success *or* on a failed/partial registration: @p state - and the Lua/sol2
 * references it holds into whatever the plugin's own code managed to register before
 * failing (e.g. a usertype metatable's finalizer) - may outlive this call, and Lua's
 * own garbage collector may not sweep such objects until well after this call
 * returns, so unloading the library underneath either case would be unsafe (this
 * leaks the library's mapping on a failed load, in exchange for that safety).
 *
 * Before calling either entry point, load_native compares the plugin's own
 * `grunk_plugin_abi()` fingerprint (exported by GRUNK_PLUGIN_INFO) with abi() and
 * refuses a mismatch - closing the library again, since nothing has touched @p state
 * yet. A plugin that does not export `grunk_plugin_abi` (one built before the
 * fingerprint existed, or one defining `grunk_plugin_info` by hand) is loaded without
 * this check.
 *
 * On Windows, a library given by an absolute path is loaded with
 * LOAD_WITH_ALTERED_SEARCH_PATH, so the DLLs it depends on are looked up in its own
 * directory first (e.g. a conda environment's Library/bin, next to OCCT's DLLs) rather
 * than in the host executable's directory.
 *
 * Not part of the public API: native plugins are loaded by name, through their
 * manifest - see grunk::plugin::load and grunk::plugin::load_manifest (registry.hpp),
 * which also check the plugin's name and load its dependencies first. Loading a library
 * by path skips both, and makes it easy to pick up a build from another environment
 * (linked against different native libraries) by accident.
 *
 * @param state the state to register the plugin's types/functions into
 * @param path path to the plugin's shared library
 * @return the PluginInfo the plugin reported via `grunk_plugin_info()`
 */
PluginInfo load_native(state& state, std::filesystem::path const& path);

} // namespace detail

/**
 * @brief abi returns the GRUNK_PLUGIN_ABI fingerprint grunk's own grunk_plugin library
 * was compiled with - the value detail::load_native requires a plugin's own
 * `grunk_plugin_abi()` to match.
 */
char const* abi();

/**
 * @brief load_script starts a "pure Lua" plugin from a file on disk - a thin
 * convenience wrapper over state::load_lua_plugin_file.
 *
 * Unlike native plugins, a Lua script may still be loaded by path: it links no native
 * libraries, so it cannot pick up a mismatched build, and loading a quick local helper
 * script should not require writing a manifest. An installed Lua plugin (one with a
 * manifest) is loaded by name via grunk::plugin::load like any other.
 *
 * @param state the state to register the plugin's namespace into
 * @param info the plugin's name and version - a bare .lua file carries no identity
 *             of its own, unlike a native plugin's `grunk_plugin_info` (see
 *             state::load_lua_plugin_file)
 * @param path path to the plugin's Lua source file
 * @return the plugin's namespace table
 */
sol::table load_script(state& state, PluginInfo const& info, std::filesystem::path const& path);

} // namespace grunk::plugin
