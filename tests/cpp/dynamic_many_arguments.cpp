// SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
//
// SPDX-License-Identifier: MPL-2.0

// Calls with many arguments (https://github.com/grunk-dev/grunk/issues/311): every place that forwards a whole argument list to
// another Lua function - function_meta's call operator, DynamicFeature::as's methods, new_feature, DynamicFeature::call, the
// evaluation of a parametric action (ActionDynamic) or a recipe's module function (ModuleAction) - pushes the arguments again. All
// of them now go through grunk::details::forwarding_call, which grows the Lua stack first. Before the fix, a few dozen arguments
// forwarded as sol::variadic_args wrote past the end of the Lua stack: wrong arguments ("stack index 38, expected number, received
// nil") or heap corruption, depending on how much room the stack happened to have.
//
// Every test leaves no slack before the forwarding call: a collection shrinks the stack, and a chunk that calls with literal
// arguments gets a frame sized for exactly them; the callee is then guaranteed only LUA_MINSTACK more slots. The lazily evaluated
// calls (parametric actions, recipe module functions, DynamicFeature::call) run from C++, where Lua also guarantees only
// LUA_MINSTACK free slots, but the stack is still large from the eval that built the graph - so those tests collect from C++
// (collect()) right before computing the value. Only the sol::variadic_args forwarding paths ever overflowed: the others push
// sol::objects and userdata, which sol2 grows the stack for itself under SOL_SAFE_STACK_CHECK (on in grunk::dynamic). Without the
// fix, registered_variadic_function aborts the test program ("realloc(): invalid next size"), and valgrind reports the invalid
// writes in registered_variadic_function and new_feature_and_as_methods; the other tests check that the remaining paths give the
// right results under the same conditions.

#include <gtest/gtest.h>
#include <grunk/dynamic.hpp>
#include <grunk/recipe.hpp>

#include <string>
#include <vector>

namespace {

/// "1, 2, ..., n"
std::string literal_list(int n)
{
    std::string s;
    for (int i = 1; i <= n; ++i) {
        s += (i > 1 ? ", " : "") + std::to_string(i);
    }
    return s;
}

/// a full collection from C++, which shrinks the Lua stacks back to what they use - so the next call from C++ has only the
/// LUA_MINSTACK slots Lua guarantees, not whatever room an earlier call left behind
void collect(lua_State* L)
{
    lua_gc(L, LUA_GCCOLLECT, 0);
}

/// 1 + 2 + ... + n
double triangle(int n)
{
    return n * (n + 1) / 2.;
}

double sum_of(sol::variadic_args va)
{
    double s = 0;
    for (auto const& a : va) {
        s += a.get<double>();
    }
    return s;
}

class Accumulator
{
public:
    explicit Accumulator(double v) : m_value(v) {}
    double value() const { return m_value; }

private:
    double m_value;
};

// (one literal call can take at most ~250 arguments: Lua's register limit)
const std::vector<int> counts {10, 40, 55, 100, 200, 239};

} // namespace

TEST(many_arguments, registered_variadic_function)
{
    grunk::state grunk;
    grunk.register_function("vsum", &sum_of);
    for (int n : counts) {
        auto env = grunk.create_env();
        env.eval("collectgarbage()\ns = vsum(" + literal_list(n) + ")");
        EXPECT_DOUBLE_EQ(env.get<double>("s"), triangle(n)) << n << " arguments";
    }
}

TEST(many_arguments, forwarded_through_lua_varargs)
{
    // as a recipe's module does: a Lua function passing its `...` on - beyond any literal limit
    grunk::state grunk;
    grunk.register_function("vsum", &sum_of);
    auto env = grunk.create_env();
    env.eval(R"(
        local function forward(...) return vsum(...) end
        local function seq(i, n) if i > n then return end return i, seq(i + 1, n) end
        collectgarbage()
        s = forward(seq(1, 5000))
    )");
    EXPECT_DOUBLE_EQ(env.get<double>("s"), triangle(5000));
}

TEST(many_arguments, parametric_environment)
{
    grunk::state grunk;
    grunk.register_function("vsum", &sum_of);
    for (int n : counts) {
        auto env = grunk.create_parametric_env();
        env.eval("s = vsum(" + literal_list(n) + ")");
        auto s = env.get_feature("s");
        collect(s.lua_state());
        EXPECT_DOUBLE_EQ(s.value().as<double>(), triangle(n)) << n << " arguments";
    }
}

TEST(many_arguments, new_feature_and_as_methods)
{
    grunk::state grunk;
    grunk.register_type<Accumulator>("Accumulator")
        .add_constructors([](sol::variadic_args va) { return Accumulator(sum_of(va)); })
        .add_member_function("plus", [](Accumulator const& a, sol::variadic_args va) { return Accumulator(a.value() + sum_of(va)); })
        .add_member_function("value", &Accumulator::value);
    for (int n : counts) {
        auto env = grunk.create_parametric_env();
        env.eval("collectgarbage()\nmade = Accumulator.new_feature(" + literal_list(n) + ")\n"
                 "collectgarbage()\nplus = made:as(Accumulator).plus(" + literal_list(n) + ")\n");
        auto made = env.get_feature("made");
        auto plus = env.get_feature("plus");
        collect(made.lua_state());
        EXPECT_DOUBLE_EQ(made.value().as<Accumulator>().value(), triangle(n)) << n << " arguments";
        collect(plus.lua_state());
        EXPECT_DOUBLE_EQ(plus.value().as<Accumulator>().value(), 2 * triangle(n)) << n << " arguments";
    }
}

TEST(many_arguments, dynamic_feature_call)
{
    // DynamicFeature::call with a std::vector<object> passes its elements as separate arguments (sol::as_args) - the way the
    // Python bindings' Feature.call(name, *args) reaches it
    grunk::state grunk;
    grunk.register_type<Accumulator>("Accumulator")
        .add_constructors([](double v) { return Accumulator(v); })
        .add_member_function("plus", [](Accumulator const& a, sol::variadic_args va) { return Accumulator(a.value() + sum_of(va)); });
    auto acc = grunk.feature(Accumulator(0.));
    sol::state_view lua(acc.lua_state());
    for (int n : counts) {
        std::vector<grunk::object> args;
        for (int i = 1; i <= n; ++i) {
            args.push_back(sol::make_object(lua, i));
        }
        for (std::string name : {"plus", "Accumulator.plus"}) {
            collect(acc.lua_state());
            grunk::object result = acc.call(name, args);
            ASSERT_TRUE(result.is<grunk::DynamicFeature>()) << name;
            auto feature = result.as<grunk::DynamicFeature>();
            collect(feature.lua_state());
            EXPECT_DOUBLE_EQ(feature.value().as<Accumulator>().value(), triangle(n)) << name << ", " << n << " arguments";
        }
    }
}

TEST(many_arguments, recipe_module_function)
{
    // a module function with many inputs: ModuleAction passes them all at once (sol::as_args)
    grunk::state grunk;
    for (int n : counts) {
        auto recipe = grunk.create_recipe();
        recipe.insert_module_script("m", "function total(a, ...) if a == nil then return 0 end return a + total(...) end");
        recipe.eval("y = m.total(" + literal_list(n) + ")");
        auto y = recipe.get_feature("y");
        collect(grunk.feature().lua_state());   // (a module action's output carries no lua_State of its own)
        EXPECT_DOUBLE_EQ(y.value().as<double>(), triangle(n)) << n << " arguments";
    }
}
