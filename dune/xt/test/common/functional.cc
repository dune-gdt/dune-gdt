// This file is part of the dune-gdt project:
//   https://github.com/dune-gdt/dune-gdt
// Copyright 2009-2021 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze (2026)

#include <dune/xt/test/main.hxx>

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

#include <dune/xt/common/functional.hh>

using Dune::XT::Common::do_nothing;

GTEST_TEST(do_nothing, converts_to_void_functions_of_any_signature)
{
  const std::function<void()> no_args = do_nothing;
  const std::function<void(const int&, double&)> two_args = do_nothing;
  double value = 1.;
  no_args();
  two_args(1, value);
  EXPECT_EQ(value, 1.);
}

GTEST_TEST(do_nothing, does_not_consume_rvalues)
{
  auto ptr = std::make_unique<int>(1);
  do_nothing(std::move(ptr));
  EXPECT_NE(ptr, nullptr);
}

// overload sets such as Walker::append() rely on this to tell the callbacks apart
GTEST_TEST(do_nothing, does_not_convert_to_functions_with_a_result)
{
  using DoNothing = decltype(do_nothing);
  static_assert(std::is_convertible_v<DoNothing, std::function<void(int)>>);
  static_assert(!std::is_convertible_v<DoNothing, std::function<bool(int)>>);
}
