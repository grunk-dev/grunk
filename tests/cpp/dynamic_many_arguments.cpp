// SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
//
// SPDX-License-Identifier: MPL-2.0

// Calls with many arguments (https://github.com/grunk-dev/grunk/issues/311): every place that forwards a whole argument list to
// another Lua function - function_meta's call operator, DynamicFeature::as's methods, new_feature, a recipe's module functions -
// pushes the arguments again, and sol2 does not grow the Lua stack for that. Before the fix, a few dozen arguments wrote past the
// end of the Lua stack: wrong arguments ("stack index 38, expected number, received nil") or heap corruption, depending on how
// much room the stack happened to have.
//
// The direct calls below leave no slack: a collection shrinks the stack, and a chunk that calls with literal arguments gets a frame
// sized for exactly them; the callee is then guaranteed only LUA_MINSTACK more slots. Without the fix,
// registered_variadic_function aborts the test program ("realloc(): invalid next size"), and valgrind reports the invalid writes
// in registered_variadic_function and new_feature_and_as_methods. The other tests cover the remaining forwarding paths (Lua
// varargs, the lazily evaluated parametric and recipe calls, which run from C++ on a stack with room to spare) and could not be
// made to overflow, but check that they still give the right results.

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
        env.eval("collectgarbage()\ns = vsum(" + literal_list(n) + ")");
        EXPECT_DOUBLE_EQ(env.get_feature("s").value().as<double>(), triangle(n)) << n << " arguments";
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
        EXPECT_DOUBLE_EQ(env.get_feature("made").value().as<Accumulator>().value(), triangle(n)) << n << " arguments";
        EXPECT_DOUBLE_EQ(env.get_feature("plus").value().as<Accumulator>().value(), 2 * triangle(n)) << n << " arguments";
    }
}

TEST(many_arguments, recipe_module_function)
{
    // a module function with many inputs: ModuleAction passes them all at once (sol::as_args)
    grunk::state grunk;
    for (int n : counts) {
        auto recipe = grunk.create_recipe();
        recipe.insert_module_script("m", "function total(a, ...) if a == nil then return 0 end return a + total(...) end");
        recipe.eval("collectgarbage()\ny = m.total(" + literal_list(n) + ")");
        EXPECT_DOUBLE_EQ(recipe.get_feature("y").value().as<double>(), triangle(n)) << n << " arguments";
    }
}
