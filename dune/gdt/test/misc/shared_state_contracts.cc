// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)

#include <dune/xt/test/main.hxx> // <- this one has to come first (includes the config.h)!

#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include <dune/common/exceptions.hh>
#include <dune/common/fmatrix.hh>
#include <dune/common/fvector.hh>

#include <dune/grid/common/rangegenerators.hh>

#include <dune/xt/grid/grids.hh>
#include <dune/xt/grid/gridprovider/cube.hh>
#include <dune/xt/grid/type_traits.hh>
#include <dune/xt/grid/walker.hh>
#include <dune/xt/la/container/common.hh>
#include <dune/xt/la/container/istl.hh>

#include <dune/gdt/local/assembler/bilinear-form-assemblers.hh>
#include <dune/gdt/local/bilinear-forms/integrals.hh>
#include <dune/gdt/local/finite-elements/default.hh>
#include <dune/gdt/local/finite-elements/lagrange.hh>
#include <dune/gdt/local/integrands/product.hh>
#include <dune/gdt/spaces/h1/continuous-lagrange.hh>
#include <dune/gdt/spaces/hdiv/raviart-thomas.hh>
#include <dune/gdt/spaces/l2/discontinuous-lagrange.hh>
#include <dune/gdt/spaces/l2/finite-volume.hh>
#include <dune/gdt/tools/sparsity-pattern.hh>

using namespace Dune;
using namespace Dune::GDT;

using G = YASP_2D_EQUIDISTANT_OFFSET;
using GV = typename G::LeafGridView;
using E = XT::Grid::extract_entity_t<GV>;


// A throwing factory must not leave an empty entry behind: the next get() for the same key has to try again.
GTEST_TEST(shared_state_contracts, finite_element_family_recovers_from_throwing_factory)
{
  using FiniteElementType = LocalFiniteElementInterface<double, 2, double, 1, 1>;
  size_t num_calls = 0;
  const ThreadSafeDefaultLocalFiniteElementFamily<double, 2> family(
      [&num_calls](const auto& geometry_type, const auto& order) -> std::unique_ptr<FiniteElementType> {
        if (++num_calls <= 2)
          throw std::runtime_error("not yet");
        return make_local_lagrange_finite_element<double, 2, double>(geometry_type, order);
      });
  const auto geometry_type = GeometryTypes::cube(2);
  EXPECT_THROW(family.get(geometry_type, 1), std::runtime_error);
  EXPECT_THROW(family.get(geometry_type, 1), std::runtime_error);
  const auto& finite_element = family.get(geometry_type, 1);
  EXPECT_EQ(4u, finite_element.size());
  // from now on, the cached one is used
  EXPECT_EQ(&finite_element, &family.get(geometry_type, 1));
  EXPECT_EQ(3u, num_calls);
}


template <class SpaceType>
void check_copy_taken_during_adaptation(const int order)
{
  auto grid_provider = XT::Grid::make_cube_grid<G>(0., 1., 2u);
  auto& grid = grid_provider.grid();
  const auto make_space = [&]() {
    if constexpr (std::is_constructible_v<SpaceType, GV, int>)
      return std::make_unique<SpaceType>(grid.leafGridView(), order);
    else
      return std::make_unique<SpaceType>(grid.leafGridView());
  };
  auto space = make_space();
  // first cycle, a copy is taken before the original is done
  grid.globalRefine(1);
  space->adapt();
  const std::unique_ptr<std::remove_pointer_t<decltype(space->copy())>> copy(space->copy());
  space->post_adapt();
  // second cycle, owned by the copy
  const auto old_size = copy->mapper().size();
  grid.globalRefine(1);
  copy->adapt();
  const auto expected_size = make_space()->mapper().size();
  ASSERT_LT(old_size, expected_size);
  EXPECT_EQ(expected_size, copy->mapper().size());
  EXPECT_EQ(expected_size, space->mapper().size());
} // ... check_copy_taken_during_adaptation(...)


GTEST_TEST(shared_state_contracts, copies_taken_during_adaptation_take_part_in_the_next_one)
{
  check_copy_taken_during_adaptation<RaviartThomasSpace<GV>>(0);
  check_copy_taken_during_adaptation<FiniteVolumeSpace<GV>>(0);
  check_copy_taken_during_adaptation<DiscontinuousLagrangeSpace<GV>>(1);
  check_copy_taken_during_adaptation<ContinuousLagrangeSpace<GV>>(1);
}


template <int size>
void expect_double_eq(const FieldVector<double, size>& expected, const FieldVector<double, size>& actual)
{
  for (int ii = 0; ii < size; ++ii)
    EXPECT_DOUBLE_EQ(expected[ii], actual[ii]);
}


template <int rows, int cols>
void expect_double_eq(const FieldMatrix<double, rows, cols>& expected, const FieldMatrix<double, rows, cols>& actual)
{
  for (int ii = 0; ii < rows; ++ii)
    expect_double_eq(expected[ii], actual[ii]);
}


template <class SpaceType>
void check_cached_shape_functions(const SpaceType& space)
{
  auto basis = space.basis().localize();
  using BasisType = std::decay_t<decltype(*basis)>;
  const FieldVector<double, 2> point{0.25, 0.6};
  for (auto&& element : elements(space.grid_view())) {
    basis->bind(element);
    // compute the expected values without the cache
    const auto& shape_functions = basis->finite_element().basis();
    const auto expected_values = shape_functions.evaluate(point);
    auto expected_jacobians = shape_functions.jacobian(point);
    const auto J_inv_T = element.geometry().jacobianInverseTransposed(point);
    for (auto& jacobian : expected_jacobians)
      for (auto& row : jacobian) {
        const auto reference_row = row;
        J_inv_T.mv(reference_row, row);
      }
    // twice, the second one is a lookup in any case
    for (size_t ii = 0; ii < 2; ++ii) {
      std::vector<typename BasisType::RangeType> values(17);
      std::vector<typename BasisType::DerivativeRangeType> jacobians(17);
      basis->evaluate(point, values);
      basis->jacobians(point, jacobians);
      ASSERT_EQ(basis->size(), values.size());
      ASSERT_EQ(basis->size(), jacobians.size());
      for (size_t jj = 0; jj < basis->size(); ++jj) {
        expect_double_eq(expected_values[jj], values[jj]);
        expect_double_eq(expected_jacobians[jj], jacobians[jj]);
      }
    }
  }
} // ... check_cached_shape_functions(...)


// Looking shape functions up in the cache of the localized basis has to yield the same as evaluating them.
GTEST_TEST(shared_state_contracts, cached_shape_functions_match_evaluated_ones)
{
  auto grid_provider = XT::Grid::make_cube_grid<G>(0., 1., 2u);
  check_cached_shape_functions(ContinuousLagrangeSpace<GV>(grid_provider.leaf_view(), 1));
  // the vector-valued basis never shrinks the result on its own
  check_cached_shape_functions(DiscontinuousLagrangeSpace<GV, 2>(grid_provider.leaf_view(), 1));
}


// If merging the staged contributions fails, trying again must not add those twice which made it into the matrix.
GTEST_TEST(shared_state_contracts, matrix_scatter_buffer_does_not_repeat_contributions_after_failed_flush)
{
  struct ThrowingOnceMatrix : public XT::LA::CommonDenseMatrix<double>
  {
    using XT::LA::CommonDenseMatrix<double>::CommonDenseMatrix;

    void add_to_entry(const size_t ii, const size_t jj, const double& value)
    {
      if (ii == 1 && !has_thrown) {
        has_thrown = true;
        DUNE_THROW(InvalidStateException, "missing entry");
      }
      XT::LA::CommonDenseMatrix<double>::add_to_entry(ii, jj, value);
    }

    bool has_thrown{false};
  };

  ThrowingOnceMatrix matrix(3, 3, 0.);
  Dune::GDT::internal::MatrixScatterBuffer<ThrowingOnceMatrix> buffer;
  for (size_t ii = 0; ii < 3; ++ii)
    buffer.stage(ii, ii, 1., matrix);
  EXPECT_THROW(buffer.flush(matrix), InvalidStateException);
  buffer.flush(matrix);
  for (size_t ii = 0; ii < 3; ++ii)
    EXPECT_DOUBLE_EQ(1., matrix.get_entry(ii, ii));
}


// The matrix assemblers stage their contributions, anyone using Walker::walk_range() directly has to call prepare()
// and finalize(), as walk() does.
GTEST_TEST(shared_state_contracts, walk_range_with_finalize_assembles_the_same_matrix_as_walk)
{
  using M = XT::LA::IstlRowMajorSparseMatrix<double>;
  auto grid_provider = XT::Grid::make_cube_grid<G>(0., 1., 4u);
  auto grid_view = grid_provider.leaf_view();
  const ContinuousLagrangeSpace<GV> space(grid_view, 1);
  const auto size = space.mapper().size();
  const auto pattern = make_element_sparsity_pattern(space);
  const LocalElementIntegralBilinearForm<E> bilinear_form(LocalProductIntegrand<E>(1.));

  M expected(size, size, pattern);
  auto walker = XT::Grid::make_walker(grid_view);
  LocalElementBilinearFormAssembler<M, GV> expected_assembler(space, space, bilinear_form, expected);
  walker.append(expected_assembler);
  walker.walk();
  ASSERT_GT(expected.sup_norm(), 0.);

  M actual(size, size, pattern);
  auto range_walker = XT::Grid::make_walker(grid_view);
  LocalElementBilinearFormAssembler<M, GV> actual_assembler(space, space, bilinear_form, actual);
  range_walker.append(actual_assembler);
  range_walker.prepare();
  range_walker.walk_range(elements(grid_view));
  range_walker.finalize();
  // contributions must not be added twice
  range_walker.finalize();
  for (size_t ii = 0; ii < size; ++ii)
    for (const auto& jj : pattern.inner(ii))
      EXPECT_DOUBLE_EQ(expected.get_entry(ii, jj), actual.get_entry(ii, jj));
}
