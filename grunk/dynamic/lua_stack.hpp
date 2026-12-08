// SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
//
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <sol/sol.hpp>

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>

namespace grunk::details {

/**
 * @brief Makes room on the stack of @p L for @p count more values, plus LUA_MINSTACK for the call that follows.
 *
 * sol2 pushes the arguments of a call without growing the Lua stack first (sol::variadic_args::push does one lua_pushvalue per
 * argument, sol::as_args pushes a whole container), while Lua only guarantees LUA_MINSTACK free slots - to a C function called
 * from Lua, and to the host at the top level. Forwarding a few dozen arguments therefore wrote past the end of the Lua stack:
 * heap corruption that shows up later and elsewhere (https://github.com/grunk-dev/grunk/issues/311). Call this before every such
 * forwarding call.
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

/**
 * @brief reserve_lua_stack for forwarding @p va (plus @p extra values) to a function of @p target: sol::variadic_args::push copies the
 * arguments on their own stack and then moves them over (lua_xmove) when the call runs on another one (a coroutine), so both
 * stacks need the room.
 */
inline void reserve_lua_stack_for(lua_State* target, sol::variadic_args const& va, std::size_t extra = 0)
{
    reserve_lua_stack(va.lua_state(), va.size() + extra);
    if (target != va.lua_state()) {
        reserve_lua_stack(target, va.size() + extra);
    }
}

} // namespace grunk::details
