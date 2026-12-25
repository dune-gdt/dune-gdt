// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   dune-gdt developers

#ifndef DUNE_XT_COMMON_TEST_MAIN_CATCH_EXCEPTIONS
#  define DUNE_XT_COMMON_TEST_MAIN_CATCH_EXCEPTIONS 1
#endif

#include <dune/xt/test/main.hxx> // <- this one has to come first (includes the config.h)!

#include <dune/xt/grid/grids.hh>
#include <dune/xt/grid/gridprovider/cube.hh>
#include <dune/xt/la/container/istl.hh>

#include <dune/gdt/discretefunction/default.hh>
#include <dune/gdt/exceptions.hh>
#include <dune/gdt/norms.hh>
#include <dune/gdt/spaces/h1/continuous-lagrange.hh>

using namespace Dune;
using namespace Dune::GDT;

using G = YASP_2D_EQUIDISTANT_OFFSET;
using GV = typename G::LeafGridView;
using E = XT::Grid::extract_entity_t<GV>;
using V = XT::LA::IstlDenseVector<double>;


GTEST_TEST(discrete_function, default_constructed_is_zero)
{
  auto grid = XT::Grid::make_cube_grid<G>();
  auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);
  const auto n = space.mapper().size();

  auto u = make_discrete_function<V>(space);
  EXPECT_EQ(n, u.dofs().vector().size());
  for (size_t ii = 0; ii < n; ++ii)
    EXPECT_DOUBLE_EQ(0., u.dofs().vector().get_entry(ii));
  EXPECT_EQ("dune.gdt.discretefunction", u.name());
}


GTEST_TEST(discrete_function, partition_of_unity_is_constant_one)
{
  auto grid = XT::Grid::make_cube_grid<G>();
  auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);
  const auto n = space.mapper().size();

  auto u = make_discrete_function<V>(space);
  // setting all Lagrange coefficients to one yields the constant function 1
  for (size_t ii = 0; ii < n; ++ii)
    u.dofs().vector().set_entry(ii, 1.);
  EXPECT_DOUBLE_EQ(1., l2_norm(grid_view, u));
}


GTEST_TEST(discrete_function, addition_of_dofs)
{
  auto grid = XT::Grid::make_cube_grid<G>();
  auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);
  const auto n = space.mapper().size();

  auto u = make_discrete_function<V>(space);
  for (size_t ii = 0; ii < n; ++ii)
    u.dofs().vector().set_entry(ii, 1.);

  u += u;
  for (size_t ii = 0; ii < n; ++ii)
    EXPECT_DOUBLE_EQ(2., u.dofs().vector().get_entry(ii));
}


GTEST_TEST(discrete_function, local_dof_vector_view_arithmetic_throws)
{
  auto grid = XT::Grid::make_cube_grid<G>();
  auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);
  const auto n = space.mapper().size();

  auto u = make_discrete_function<V>(space);
  for (size_t ii = 0; ii < n; ++ii)
    u.dofs().vector().set_entry(ii, 1.);

  auto local_dofs = u.dofs().localize();
  const auto element = *grid_view.template begin<0>();
  local_dofs.bind(element);

  // localized read access works as expected
  ASSERT_GT(local_dofs.size(), 0u);
  for (size_t ii = 0; ii < local_dofs.size(); ++ii)
    EXPECT_DOUBLE_EQ(1., local_dofs.get_entry(ii));

  // The container arithmetic required by ContainerInterface does not make sense for a (local) view onto a global
  // vector: it must throw instead of recursing infinitely (the latter happened in NDEBUG builds before the explicit
  // copy/scal/axpy overrides were added to ConstLocalDofVector).
  EXPECT_THROW(local_dofs.copy(), Exceptions::dof_vector_error);
  EXPECT_THROW(local_dofs.scal(2.), Exceptions::dof_vector_error);
  EXPECT_THROW(local_dofs.axpy(2., local_dofs), Exceptions::dof_vector_error);
}


GTEST_TEST(discrete_function, const_discrete_function_from_vector)
{
  auto grid = XT::Grid::make_cube_grid<G>();
  auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);
  const auto n = space.mapper().size();

  const V vector(n, 3.);
  auto u = make_discrete_function(space, vector);
  EXPECT_EQ(n, u.dofs().vector().size());
  for (size_t ii = 0; ii < n; ++ii)
    EXPECT_DOUBLE_EQ(3., u.dofs().vector().get_entry(ii));
}


// Copies made as a (const) discrete function or grid function reference the DoFs of the original. If the original owns
// them, the copies have to keep them alive.
GTEST_TEST(discrete_function, copies_outlive_the_original)
{
  auto grid = XT::Grid::make_cube_grid<G>(0., 1., 16u);
  auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);
  const auto n = space.mapper().size();

  const auto grid_function_copy = make_discrete_function(space, V(n, 3.)).copy_as_grid_function();
  const auto const_copy =
      std::as_const(*make_discrete_function(space, V(n, 4.)).copy_as_discrete_function()).copy_as_discrete_function();
  const XT::Functions::GridFunction<E> converted(make_discrete_function(space, V(n, 5.)));
  // reuses the memory of the original DoFs, if they were freed
  const std::vector<V> others(4, V(n, 17.));

  auto local_converted = converted.local_function();
  for (size_t ii = 0; ii < n; ++ii) {
    ASSERT_DOUBLE_EQ(3., grid_function_copy->dofs().vector().get_entry(ii));
    ASSERT_DOUBLE_EQ(4., const_copy->dofs().vector().get_entry(ii));
  }
  for (auto&& element : elements(grid_view)) {
    local_converted->bind(element);
    ASSERT_NEAR(5., local_converted->evaluate({0.5, 0.5})[0], 1e-14);
  }
}


// Copies of a function which only references its DoFs still see changes to them.
GTEST_TEST(discrete_function, copies_reference_the_dofs_of_the_original)
{
  auto grid = XT::Grid::make_cube_grid<G>();
  auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);

  V vector(space.mapper().size(), 3.);
  auto referencing = make_discrete_function(space, vector);
  auto owning = make_discrete_function<V>(space);
  const auto copy_of_referencing = referencing.copy_as_grid_function();
  const auto copy_of_owning = owning.copy_as_grid_function();
  vector.set_entry(0, 1.);
  owning.dofs().vector().set_entry(0, 2.);
  EXPECT_EQ(&vector, &copy_of_referencing->dofs().vector());
  EXPECT_DOUBLE_EQ(1., copy_of_referencing->dofs().vector().get_entry(0));
  EXPECT_DOUBLE_EQ(2., copy_of_owning->dofs().vector().get_entry(0));
}
