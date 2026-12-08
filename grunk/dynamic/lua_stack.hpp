// SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
//
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <sol/sol.hpp>

#include <cstddef>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>

namespace grunk::details {

/**
 * @brief Makes room on the stack of @p L for @p count more values, plus LUA_MINSTACK for the call that follows.
 *
 * Lua only guarantees LUA_MINSTACK free slots - to a C function called from Lua, and to the host at the top level. sol::variadic_args
 * pushes its arguments with a bare lua_pushvalue each, without growing the stack, so forwarding a few dozen of them wrote past the
 * end of the Lua stack: heap corruption that shows up later and elsewhere (https://github.com/grunk-dev/grunk/issues/311). Most other
 * sol2 pushers (sol::object, numbers, strings, userdata - and so sol::as_args of a container of them) grow the stack one slot at a
 * time themselves, but only under SOL_SAFE_STACK_CHECK, which grunk::dynamic turns on through SOL_ALL_SAFETIES_ON. Rather than
 * calling this by hand, make every call that forwards an argument list through forwarding_call(), which sizes the reservation from
 * the arguments it is given and so does not depend on either detail.
 *
 * Uses lua_checkstack and throws a C++ exception (sol2 turns it into a Lua error where Lua called in) rather than
 * luaL_checkstack, whose Lua error would longjmp across C++ frames.
 *
 * @throws std::runtime_error if the stack cannot grow that far (LUAI_MAXSTACK)
 */
inline void reserve_lua_stack(lua_State* L, std::size_t count)
{
    constexpr std::size_t limit = static_cast<std::size_t>(std::numeric_limits<int>::max() - LUA_MINSTACK);
    if (count > limit || !lua_checkstack(L, static_cast<int>(count) + LUA_MINSTACK)) {
        throw std::runtime_error("grunk: too many arguments for the Lua stack (" + std::to_string(count) + ")");
    }
}

namespace lua_stack_impl {

/// stack slots a call argument takes: one for a plain value ...
template <typename T>
std::size_t pushed_count(T const&)
{
    return 1;
}

/// ... one per element for sol::as_args ...
template <typename T>
std::size_t pushed_count(sol::as_args_t<T> const& a)
{
    return static_cast<std::size_t>(std::distance(std::begin(a.src), std::end(a.src)));
}

/// ... and one per argument for sol::variadic_args
inline std::size_t pushed_count(sol::variadic_args const& va)
{
    return va.size();
}

/// sol::variadic_args::push copies the arguments on their own stack and then moves them over (lua_xmove) when the call runs on
/// another one (a coroutine), so that stack needs the room as well
template <typename T>
void reserve_source_stack(lua_State*, T const&, std::size_t)
{
}

inline void reserve_source_stack(lua_State* target, sol::variadic_args const& va, std::size_t count)
{
    if (va.lua_state() != target) {
        reserve_lua_stack(va.lua_state(), count);
    }
}

} // namespace lua_stack_impl

/**
 * @brief Calls @p f with @p args after making room on the Lua stack for everything the call pushes (#311).
 *
 * Use this, not f(args...), for every call that forwards an argument list of unknown length - sol::variadic_args, sol::as_args of
 * a container - so the reservation cannot be forgotten or sized wrongly. Plain arguments count as one slot each.
 *
 * @throws std::runtime_error if the stack cannot grow that far (see reserve_lua_stack)
 */
template <typename Function, typename... Args>
sol::protected_function_result forwarding_call(Function const& f, Args&&... args)
{
    std::size_t const count = (std::size_t {1} + ... + lua_stack_impl::pushed_count(args));   // + the function itself
    lua_State* const L = f.lua_state();
    reserve_lua_stack(L, count);
    (lua_stack_impl::reserve_source_stack(L, args, count), ...);
    return f(std::forward<Args>(args)...);
}

} // namespace grunk::details
