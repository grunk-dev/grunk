<!--
SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>

SPDX-License-Identifier: MPL-2.0
-->


# v0.6.1

### Bug fixes

 - `grunk::state::modify_type` read the type table from absolute Lua stack index 1 instead of the
   value it had just pushed, so it failed whenever it ran inside a Lua call. In practice, a native
   plugin calling `modify_type` while registering could not be loaded through a recipe's `uses:`
   block with autoload enabled ("stack index 1, expected table, received string"). `modify_type` is
   a header template, so affected plugins must be rebuilt against grunk 0.6.1 to get the fix
   ([#326](https://github.com/grunk-dev/grunk/issues/326), [#327](https://github.com/grunk-dev/grunk/pull/327)).


# v0.6.0

v0.6 makes grunk ready for packaging: plugins are installed and loaded by name, a plugin built for
a different grunk is refused, and grunk itself can be built as a conda package.

### Breaking changes

 - Native plugins are loaded by name, through the manifest an installed plugin ships, instead of
   by the path of their shared library: `grunk::plugin::load_native` moved to
   `grunk::plugin::detail` and is no longer bound in Python. Use `grunk::plugin::load(state, name)`,
   or `load_manifest(state, file)` for one particular manifest, e.g. in a plugin's build tree. A
   plain Lua script can still be loaded by path (`load_script`) ([#323](https://github.com/grunk-dev/grunk/pull/323)).
 - Native plugins must be rebuilt: `GRUNK_PLUGIN_INFO` now also exports the plugin's ABI fingerprint,
   which is checked on loading (see below) ([#323](https://github.com/grunk-dev/grunk/pull/323)).
 - `find_package(grunk <version>)` accepts only the same minor version (`SameMinorVersion`), the
   boundary of the plugin ABI while grunk is 0.x ([#324](https://github.com/grunk-dev/grunk/pull/324)).
 - libclang and PyYAML are no longer installed with grunk's Python package. They are only needed by
   `grunk codegen` and are now the optional extra `grunk[codegen]`; a pixi workspace that uses
   codegen through a grunk PyPI dependency needs `extras = ["codegen"]` ([#324](https://github.com/grunk-dev/grunk/pull/324)).

### New features

 - Plugin discovery: an installed plugin ships a manifest `<prefix>/share/grunk/plugins/<name>.yml`
   (its kind, library or script, and the plugins it depends on). `grunk::plugin::load` /
   `grunk.plugin.load` find a plugin by name and load its dependencies first. Plugins are looked
   up only in the installation grunk itself belongs to, plus `GRUNK_PLUGIN_PATH` for development;
   a name found twice is an error ([#323](https://github.com/grunk-dev/grunk/pull/323)).
 - The CMake function `grunk_add_plugin_manifest()` (available after `find_package(grunk)`)
   installs a plugin's manifest and writes one into its build tree ([#323](https://github.com/grunk-dev/grunk/pull/323)).
 - `grunk::plugin::enable_autoload(state)` loads the plugins a recipe's `uses:` block names when the
   recipe is read ([#323](https://github.com/grunk-dev/grunk/pull/323)).
 - ABI check: a native plugin whose fingerprint (grunk and parametric major.minor, Lua and sol2
   versions, C++ standard library and its debug mode) differs from grunk's is refused with a clear
   error instead of crashing later ([#323](https://github.com/grunk-dev/grunk/pull/323)).
 - New commands `grunk plugin list` and `grunk plugin info <name>` ([#323](https://github.com/grunk-dev/grunk/pull/323)).
 - The CMake option `GRUNK_PYTHON_USE_INSTALLED` builds only the Python bindings, against an
   installed grunk instead of bundling a copy of grunk's libraries. This is what a conda package of
   the bindings needs, so a process has exactly one grunk ([#324](https://github.com/grunk-dev/grunk/pull/324)).
 - The `grunk` command works without libclang; only `grunk codegen` needs it ([#324](https://github.com/grunk-dev/grunk/pull/324)).

### Bug fixes

 - The installed CMake package config reported its version as the literal text `grunk_VERSION`,
   so `find_package(grunk <version>)` always failed ([#324](https://github.com/grunk-dev/grunk/pull/324)).
 - The installed CMake package config contained absolute Lua paths of the machine grunk was built
   on, which broke consumers elsewhere ([#324](https://github.com/grunk-dev/grunk/pull/324)).
 - The installed CMake package config did not look for Taskflow when grunk was built with
   `GRUNK_WITH_TASKFLOW=ON` ([#324](https://github.com/grunk-dev/grunk/pull/324)).
 - On Windows, a plugin loaded by absolute path now finds the DLLs it depends on in its own
   directory first ([#323](https://github.com/grunk-dev/grunk/pull/323)).


# v0.5.0

v0.5 is a rewrite of grunk. The core idea is unchanged, but the dynamic type system is now based on
Lua (via sol2) instead of reflect. Recipe syntax changes but stays recognizable, so migrating from
v0.3 is straightforward.

### Breaking changes

 - The dynamic type system is replaced by Lua, which gives parametric models a sandboxed scripting
   environment. The dependency on reflect is dropped; Lua and sol2 are new dependencies.
 - Recipes keep their YAML structure, but the `steps` block is now a Lua script.
 - grunk is split into modules:
   - `grunk::core`: static mode, a thin wrapper around `parametric` with optional multithreading (Taskflow)
   - `grunk::dynamic`: dynamic typing and Lua scripting
   - `grunk::recipe`: reading and writing YAML/Lua recipes
   - `grunk::plugin`: runtime plugin loading
 - New Python bindings based on nanobind replace the pybind11 bindings ([#245](https://github.com/grunk-dev/grunk/pull/245)).
 - grunk must be built as shared libraries and consumed via `find_package(grunk)`. Using it as a
   CMake subproject (`add_subdirectory`/`FetchContent`) now fails with a clear error ([#296](https://github.com/grunk-dev/grunk/pull/296), [#306](https://github.com/grunk-dev/grunk/issues/306)).
 - An action always has exactly one output, also for functions returning multiple values ([#248](https://github.com/grunk-dev/grunk/issues/248)).
 - Calling a mutating `void` method (e.g. a setter) inside a parametric environment now raises an
   error instead of silently doing nothing ([#299](https://github.com/grunk-dev/grunk/pull/299)).

### New features

 - Cross-platform plugin system (Linux/macOS/Windows). Plugins can be written in C++, as compiled
   Lua modules, or in plain Lua, and can be loaded from Python. Loaded plugins are recorded in a
   recipe's `uses` block ([#261](https://github.com/grunk-dev/grunk/issues/261), [#262](https://github.com/grunk-dev/grunk/pull/262), [#263](https://github.com/grunk-dev/grunk/pull/263), [#275](https://github.com/grunk-dev/grunk/pull/275), [#277](https://github.com/grunk-dev/grunk/pull/277)).
 - The code generator (`grunk codegen`) now lives in this repository ([#297](https://github.com/grunk-dev/grunk/pull/297)). It handles nested header
   layouts, `std::string`/`std::vector` parameters and smart-pointer upcasts (e.g.
   `Handle(Derived)` to `Handle(Base)`) ([#299](https://github.com/grunk-dev/grunk/pull/299)).
 - State- and recipe-scoped modules ([#234](https://github.com/grunk-dev/grunk/issues/234)).
 - Recipes can use colon syntax (`obj:method(...)`) ([#272](https://github.com/grunk-dev/grunk/pull/272)).
 - Recipes support an optional `outputs` node ([#265](https://github.com/grunk-dev/grunk/issues/265)).
 - `DynamicFeature` stores a type hint ([#269](https://github.com/grunk-dev/grunk/issues/269)) and can be called like a function if the wrapped type
   is callable ([#299](https://github.com/grunk-dev/grunk/pull/299)). `call` and `clone` on `DynamicFeature` and `Recipe` are available in Python.
 - `with_std_vector` respects `add_bases` inheritance and supports vectors of `Handle<T>` ([#282](https://github.com/grunk-dev/grunk/pull/282)).
 - Updated documentation for the Lua rewrite ([#247](https://github.com/grunk-dev/grunk/pull/247)).

### Bug fixes

 - Passing a value of the wrong registered type to a function now raises an error instead of
   corrupting memory ([#299](https://github.com/grunk-dev/grunk/pull/299)).
 - Functions called with many (more than ~20) arguments could receive wrong arguments or crash ([#311](https://github.com/grunk-dev/grunk/issues/311)).
 - `DynamicFeature.as()` could segfault on temporary results ([#299](https://github.com/grunk-dev/grunk/pull/299)) and did not work on features
   coming from an action ([#267](https://github.com/grunk-dev/grunk/issues/267)).
 - `with_std_vector` mixed up element types when used for several types under Clang ([#317](https://github.com/grunk-dev/grunk/pull/317)).
 - Codegen did not wrap single overloads in `sol::overload`, breaking custom code generators ([#314](https://github.com/grunk-dev/grunk/issues/314)).
 - `Environment.get_feature` (Python) segfaulted on a non-`DynamicFeature` value ([#288](https://github.com/grunk-dev/grunk/issues/288)).
 - Type-hint dispatch in `DynamicFeature.__index` ignored `add_bases` inheritance ([#285](https://github.com/grunk-dev/grunk/issues/285)).
 - Registering an overloaded C++ method via `add_member_function` required an explicit `static_cast` ([#280](https://github.com/grunk-dev/grunk/issues/280)).
 - Global environment access in `grunk.create_env` was broken ([#279](https://github.com/grunk-dev/grunk/issues/279)).
 - The colon operator failed when the type hint sat behind a custom pointer type ([#270](https://github.com/grunk-dev/grunk/pull/270)).
 - Accessing a missing key in a dynamic environment segfaulted instead of raising an error ([#245](https://github.com/grunk-dev/grunk/pull/245)).
 - Fixed a Windows compile error and a Release-build segfault in `with_std_vector` ([#282](https://github.com/grunk-dev/grunk/pull/282)).
 - Suppressed MSVC warning C4190 on plugin info symbols via the new `GRUNK_PLUGIN_INFO` macro ([#284](https://github.com/grunk-dev/grunk/pull/284)).

### Build and packaging

 - The C++ standard is declared as C++17 ([#259](https://github.com/grunk-dev/grunk/pull/259)); Taskflow is pinned below v4, which requires C++20 ([#260](https://github.com/grunk-dev/grunk/pull/260)).
 - `parametric` is consumed from conda-forge ([#252](https://github.com/grunk-dev/grunk/pull/252)).

# v0.3.2

 - bump reflect to 0.2.0
 - added default constructors to double, int, bool and String in `grunk::init` ([#112](https://github.com/grunk-dev/grunk/issues/112))
 - added conversion to and from bool (`.as_bool()`) in python bindings ([#113](https://github.com/grunk-dev/grunk/issues/113))
 - enable -h and -v shorthands in CLI for --help and --version
 - fix bugs when creating environments: On Windows, the `lib` directory should be used as a source for copying dlls into the environment folder ([#114](https://github.com/grunk-dev/grunk/issues/114))
 - Stop raising an exception, if a recipe's reported grunk version does not match the actual grunk version exactly. A more elaborate version checking still 
   remains to be done ([#116](https://github.com/grunk-dev/grunk/issues/116))
 - Support storing metadata in yaml format in a recipe. The metadata of a recipe is a yaml map with a reserved keyworkd "grunk" for internal metadata 
   (currently unused). External tools can ammend their tool-specific metadata under another key to the metadata of a node ([#117](https://github.com/grunk-dev/grunk/issues/117))
 - It is now possible to pass parameter names when registering free functions, member functions and constructors ([#120](https://github.com/grunk-dev/grunk/issues/120))

# v0.3.1

 - bump reflect to 0.1.11
 - bump yaml-cpp to 0.8.0
 - New feature: grunk environments to manage dedicated directories with installed plugins in the user home ([#111](https://github.com/grunk-dev/grunk/issues/111))
 - Remove grunk virtualenv feature. Grunk environments should be used instead ([#111](https://github.com/grunk-dev/grunk/issues/111))
 - Don't automatically add `PATH`, `LD_LIBRARY_PATH` and `DYLD_LIBRARY_PATH` to the search path.
   The method `grunk::PluginRegistry::populate_path_form_env()` still exists, but is not called in `grunk::init()`
 - grunk plugin manager now installes directly into the local conan cache, instead of keeping a seperate cache ([#111](https://github.com/grunk-dev/grunk/issues/111))
 - fix installation issue of python bindins: setup.py did not copy reflect.dll into site-packages/grunk ([#108](https://github.com/grunk-dev/grunk/issues/108))
 - bugifx in code generator: No more superfluous namespace seperators at the beginning of declaration names ([#107](https://github.com/grunk-dev/grunk/issues/107))

# v0.3.0

 - bump reflect to 0.1.10
 - bump parametric to 0.3.4
 - Fix compiler error on MSVC 17.9 related to lambdas (!64)
 - several fixes to code generator, specifically to generate portable code (not resolving typedefs) and supporting generated source code 
   that is seperated into one translation unit per module. This speeds up compiplation of grocc.
 - Allow loading and unloading of individual plugins with `grunk::PluginRegistry::load(std::string const& pluginName)`. 
   When the plugin registry is initialized, the search path is updated from `PATH`, `LD_LIBRARY_PATH` and `DYLD_LIBRARY_PATH`, which are
   populated with `grunk virtualrunenv` ([#87](https://github.com/grunk-dev/grunk/issues/87))
 - Support serialization of static `Action<F>`. The function `F` must exist in the static function registry for this to work ([#38](https://github.com/grunk-dev/grunk/issues/38))
 - Removed conversion of `DynamicFeature` to `Feature<T>`. This was inconsistent and sometimes forced evaluation of the DAG or added to the DAG.
   This feature is currently unused ([#100](https://github.com/grunk-dev/grunk/issues/100), [#101](https://github.com/grunk-dev/grunk/issues/101))
 - The functions `Feature::create`, `Feature::get` and `Feature::invoke` were removed. The same functionality can be achieved with an action 
   directly because constructors, data members and member functions are all stored as `reflect::DynamicFunction` instances ([#98](https://github.com/grunk-dev/grunk/issues/98))
 - The `StdPlugin` class was removed, becuase it is not really a plugin. Initialization now takes place in `grunk::init` ([#97](https://github.com/grunk-dev/grunk/issues/97))
 - several additions to the reflection of standard types in `grunk::init`
 - Introduce constants: Parameters with id "" will be considered constants. These will be serialized directly 
   in place of the arguments in the `steps` block rather than the `parameters` block of a recipe. For now, this 
   only works for actions, not yet for vec, script, expression and recipe. ([#36](https://github.com/grunk-dev/grunk/issues/36))
 - Fix regression, void functions did not work anymore ([#94](https://github.com/grunk-dev/grunk/issues/94))
 - Fix issue, where serialization did not always respect topological order ([#91](https://github.com/grunk-dev/grunk/issues/91))
 - Fix issue, where two expressions could not be concatenated ([#90](https://github.com/grunk-dev/grunk/issues/90))
 - Fix issue, where `Recipe::clone` did not copy the type descriptors of the `DynamicFeature`s ([#89](https://github.com/grunk-dev/grunk/issues/89))
 - Fix serialization of functions without inputs, which were serialized into the parameters block previously ([#88](https://github.com/grunk-dev/grunk/issues/88))
 - Fix assertion value when using the return value of a script in another action ([#85](https://github.com/grunk-dev/grunk/issues/85))

# v0.2.2

 - bump reflect to 0.1.7
 - bump parametric to 0.3.0
 - New logo!
 - Implementation of `grunk::Recipe`. This allows calling recipes like compute nodes and modularizing a recipe via the call to subrecipes ([#40](https://github.com/grunk-dev/grunk/issues/40))
 - Implementation of `grunk::Script` that allows calling a sequence of steps within a single compute node. The steps within the compute node are 
   not performed lazily and results are not cached. In contrast to a `grunk::Recipe`, steps are allowed to use functions that are not referentially 
   transparent, such as non-const getters or setters, so long as they are not called on inputs of the script ([#70](https://github.com/grunk-dev/grunk/issues/70))
 - Implementation of `grunk::Vec` whic allows passing several `DynamicFeature` instances to a function expecting an `std::vector<T>` ([#60](https://github.com/grunk-dev/grunk/issues/60)).

# v0.2.1

 - bump reflect to 0.1.6
 - Add `grunk::expression` and `grunk::Expression` to create 
 compute nodes, that represent the evaluation of simple calculations. 
 This implementation is based on muparser and all functions and operators supported by muparser can be used ([#33](https://github.com/grunk-dev/grunk/issues/33)). 


# v0.2.0

 - `DynamicFeature` constructor accepting `DynamicFeature`s as argument has been removed. This caused ambiguities with default-constructible types. Now there is a create factory method to create a new `DynamicFeature` from others. Also, `action` can be used to evaluate a constructor ([#39](https://github.com/grunk-dev/grunk/issues/39))
 - Add a CLI subcommand to execute grunk recipes from the command line ([#64](https://github.com/grunk-dev/grunk/issues/64))
 - Fix bug related to the fully qualified name of a `reflect::DynamicFunction`, when serializing a `DynamicAction` to yaml ([#61](https://github.com/grunk-dev/grunk/issues/61))
 - Support an additional means of customizing the code generation: The 
   generation of registration code is moved to a `CodeGenerator` class, that can be subclassed. The subclassed class can be provided using a config file ([#73](https://github.com/grunk-dev/grunk/issues/73))
 - Added functionality to automatically load and install plugins using the conan api under the hood ([#66](https://github.com/grunk-dev/grunk/issues/66))
 - `DynamicFeature::get`, `Feature::get`, `DynamicFeature::invoke` and `Feature::invoke` have id as first parameter for consistency with `action` ([#55](https://github.com/grunk-dev/grunk/issues/55))
 - Create CLI and move package manager and code generator from grunkan to grunk ([#65](https://github.com/grunk-dev/grunk/issues/65))
 - Add python bindings using pybind11 ([#63](https://github.com/grunk-dev/grunk/issues/63))

# v0.1.3

 - Avoid unnecessary copy of return value from `grunk::action` [#58](https://github.com/grunk-dev/grunk/issues/58)
 - Add custom string proxy that can be converted to `std::string` and `const char*` [#59](https://github.com/grunk-dev/grunk/issues/59)
 - bump reflect from 0.1.3 to 0.1.4

# v0.1.2

 - Update reflect to 0.1.3

# v0.1.1

 - prefix functions and types with plugin name
 - implement runtime overload resolution
