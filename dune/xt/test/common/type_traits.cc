// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2012, 2014, 2016 - 2017)
//   René Fritze     (2012 - 2013, 2015 - 2019)
//   Tobias Leibner  (2014, 2016, 2020)

#include <dune/xt/test/main.hxx>

#include <iostream>
#include <type_traits>
#include <utility>

#include <dune/xt/common/type_traits.hh>

using namespace Dune::XT::Common;
using namespace std;

template <class T>
struct Foo
{};

GTEST_TEST(TplName, Match)
{
  Foo<Foo<int>> foo;
  EXPECT_EQ(get_template_basename(foo), "Foo");
}

struct Forwarding
{
  template <class... Args>
    requires not_self<Forwarding, Args...>
  explicit Forwarding(Args&&... args)
    : num_args(sizeof...(args))
  {
  }

  size_t num_args;
};

GTEST_TEST(NotSelf, RejectsOnlyASingleArgumentOfTypeSelf)
{
  static_assert(!not_self<Forwarding, Forwarding>);
  static_assert(!not_self<Forwarding, Forwarding&>);
  static_assert(!not_self<Forwarding, const Forwarding&>);
  static_assert(!not_self<Forwarding, Forwarding&&>);
  static_assert(not_self<Forwarding>);
  static_assert(not_self<Forwarding, int>);
  static_assert(not_self<Forwarding, Forwarding*>);
  static_assert(not_self<Forwarding, Forwarding&, int>);
  static_assert(not_self<Forwarding, Forwarding&, Forwarding&>);
}

GTEST_TEST(NotSelf, ForwardingCtorDoesNotHijackCopyAndMove)
{
  Forwarding original(1, 2, 3);
  EXPECT_EQ(original.num_args, 3u);
  EXPECT_EQ(Forwarding().num_args, 0u);
  // the forwarding ctor would yield 1 in the following cases
  Forwarding copy(original);
  EXPECT_EQ(copy.num_args, 3u);
  Forwarding moved(std::move(copy));
  EXPECT_EQ(moved.num_args, 3u);
}
