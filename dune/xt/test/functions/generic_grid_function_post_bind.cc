// This file is part of the dune-gdt project:
//   https://github.com/dune-gdt/dune-gdt
// Copyright 2010-2026 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze    (2026)

#include <dune/xt/test/main.hxx> // <- this one has to come first (includes the config.h)!

#include <dune/common/exceptions.hh>

#include <dune/xt/functions/generic/grid-function.hh>
#include <dune/xt/grid/grids.hh>
#include <dune/xt/grid/gridprovider/cube.hh>
#include <dune/xt/grid/type_traits.hh>

using namespace Dune::XT;

using G = YASP_1D_EQUIDISTANT_OFFSET;
using E = Grid::extract_entity_t<typename G::LeafGridView>;


/// The value and the jacobian (on the grid element) are the center of the element, the order is the center rounded
/// down.
struct GenericGridFunctionPostBindTest : public ::testing::Test
{
  using FunctionType = Functions::GenericGridFunction<E, 1>;

  Grid::GridProvider<G> grid_ = Grid::make_cube_grid<G>(0., 4., 4u);
  double center_{-1.};
  double diameter_{-1.};
  size_t num_calls_{0};
  FunctionType function_{[this](const auto& /*param*/) { return static_cast<int>(center_); },
                         [this](const auto& element) {
                           ++num_calls_;
                           center_ = element.geometry().center()[0];
                           diameter_ = element.geometry().volume();
                         },
                         [this](const auto& /*x*/, const auto& /*param*/) { return center_; },
                         {},
                         "center",
                         [this](const auto& /*x*/, const auto& /*param*/) {
                           return typename FunctionType::DerivativeRangeReturnType(center_ * diameter_);
                         }};
}; // struct GenericGridFunctionPostBindTest


TEST_F(GenericGridFunctionPostBindTest, two_local_functions_do_not_interfere)
{
  const auto grid_view = grid_.leaf_view();
  auto inside = function_.local_function();
  // copies share the data as well
  auto outside = function_.copy_as_grid_function()->local_function();
  for (auto&& element : elements(grid_view))
    for (auto&& intersection : intersections(grid_view, element)) {
      if (!intersection.neighbor())
        continue;
      inside->bind(intersection.inside());
      outside->bind(intersection.outside());
      const auto inside_center = intersection.inside().geometry().center()[0];
      const auto outside_center = intersection.outside().geometry().center()[0];
      for (size_t ii = 0; ii < 2; ++ii) {
        EXPECT_DOUBLE_EQ(inside_center, inside->evaluate({0.5})[0]);
        EXPECT_DOUBLE_EQ(outside_center, outside->evaluate({0.5})[0]);
        EXPECT_EQ(static_cast<int>(inside_center), inside->order());
        EXPECT_EQ(static_cast<int>(outside_center), outside->order());
        EXPECT_DOUBLE_EQ(inside_center, inside->jacobian({0.5})[0][0]);
        EXPECT_DOUBLE_EQ(outside_center, outside->jacobian({0.5})[0][0]);
      }
    }
}

TEST_F(GenericGridFunctionPostBindTest, is_called_once_per_element_for_a_single_local_function)
{
  auto local_function = function_.local_function();
  for (auto&& element : elements(grid_.leaf_view())) {
    local_function->bind(element);
    for (size_t ii = 0; ii < 3; ++ii)
      EXPECT_DOUBLE_EQ(element.geometry().center()[0], local_function->evaluate({0.5})[0]);
  }
  EXPECT_EQ(4, num_calls_);
}

struct PostBindFailed : public Dune::Exception
{};

TEST_F(GenericGridFunctionPostBindTest, is_called_again_if_it_failed_for_another_local_function)
{
  bool fail = false;
  double center = -1.;
  const FunctionType function(
      0,
      [&center, &fail](const auto& element) {
        center = element.geometry().center()[0];
        if (fail)
          throw PostBindFailed();
      },
      [&center](const auto& /*x*/, const auto& /*param*/) { return center; });
  const auto grid_view = grid_.leaf_view();
  auto element = grid_view.template begin<0>();
  const auto first_center = element->geometry().center()[0];
  auto first = function.local_function();
  auto second = function.local_function();
  first->bind(*element);
  second->bind(*(++element));
  EXPECT_DOUBLE_EQ(first_center, first->evaluate({0.5})[0]);
  fail = true;
  EXPECT_THROW(second->evaluate({0.5}), PostBindFailed);
  fail = false;
  EXPECT_DOUBLE_EQ(first_center, first->evaluate({0.5})[0]);
}
