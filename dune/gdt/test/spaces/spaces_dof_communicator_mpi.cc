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

#if HAVE_MPI

#  include <algorithm>
#  include <array>
#  include <cmath>
#  include <limits>
#  include <numeric>
#  include <string>
#  include <type_traits>
#  include <vector>

#  include <dune/grid/common/rangegenerators.hh>

#  include <dune/istl/owneroverlapcopy.hh>

#  include <dune/xt/grid/grids.hh>
#  include <dune/xt/grid/gridprovider/cube.hh>
#  include <dune/xt/la/container/istl.hh>
#  include <dune/xt/la/solver.hh>

#  include <dune/gdt/local/bilinear-forms/integrals.hh>
#  include <dune/gdt/local/integrands/laplace.hh>
#  include <dune/gdt/local/integrands/product.hh>
#  include <dune/gdt/operators/bilinear-form.hh>
#  include <dune/gdt/operators/matrix.hh>
#  include <dune/gdt/spaces/h1/continuous-lagrange.hh>
#  include <dune/gdt/spaces/hdiv/raviart-thomas.hh>
#  include <dune/gdt/spaces/l2/discontinuous-lagrange.hh>
#  include <dune/gdt/spaces/l2/finite-volume.hh>
#  include <dune/gdt/spaces/skeleton/finite-volume.hh>

using namespace Dune;
using namespace Dune::GDT;

using MatrixType = XT::LA::IstlRowMajorSparseMatrix<double>;
using VectorType = XT::LA::IstlDenseVector<double>;


// Maps each DoF to a value which is the same on each rank and, for a given space, different for each DoF.
template <class SpaceType>
VectorType unique_values(const SpaceType& space)
{
  VectorType values(space.mapper().size(), 0.);
  DynamicVector<size_t> global_indices(space.mapper().max_local_size());
  // The coordinates are rational numbers and the square roots are linearly independent over these, so the sums differ.
  const std::array<double, 3> point_weights{1., std::sqrt(2.), std::sqrt(3.)};
  const std::array<double, 3> center_weights{std::sqrt(5.), std::sqrt(7.), std::sqrt(11.)};
  const auto weighted_sum = [](const auto& coordinates, const auto& weights) {
    double result = 0.;
    for (size_t ii = 0; ii < coordinates.size(); ++ii)
      result += weights[ii] * coordinates[ii];
    return result;
  };
  for (auto&& element : elements(space.grid_view())) {
    const auto geometry = element.geometry();
    space.mapper().global_indices(element, global_indices);
    for (size_t ii = 0; ii < space.mapper().local_size(element); ++ii) {
      auto& value = values[global_indices[ii]];
      const auto [sub_entity, codim] = space.mapper().attached_sub_entity(element, ii);
      if (codim > 0) {
        // there is at most one DoF per sub entity in all spaces below
        value =
            1. + weighted_sum(geometry.global(referenceElement(geometry).position(sub_entity, codim)), point_weights);
      } else {
        const auto& points = space.finite_elements().get(element.type(), space.max_polorder()).lagrange_points();
        value = 1. + weighted_sum(geometry.global(points[ii]), point_weights);
        // distinguishes the DoFs of discontinuous spaces, which share their Lagrange points
        value += weighted_sum(geometry.center(), center_weights);
      }
    }
  }
  return values;
}


template <class SpaceType>
std::vector<bool> owned_dofs(const SpaceType& space)
{
  // those which are only known to one rank are not part of the index set
  std::vector<bool> owned(space.mapper().size(), true);
  for (const auto& index : space.dof_communicator().indexSet())
    if (index.local().attribute() != OwnerOverlapCopyAttributeSet::owner)
      owned[index.local().local()] = false;
  return owned;
}


// The values of all DoFs of the global space, i.e. the ones of all ranks without the duplicates.
template <class Comm>
std::vector<double> gather_unique_values(const VectorType& values, const Comm& comm)
{
  const std::vector<double> local_values(values.begin(), values.end());
  const auto local_size = static_cast<int>(local_values.size());
  std::vector<int> sizes(comm.size());
  comm.allgather(&local_size, 1, sizes.data());
  std::vector<int> offsets(comm.size(), 0);
  std::partial_sum(sizes.begin(), sizes.end() - 1, offsets.begin() + 1);
  std::vector<double> all_values(std::accumulate(sizes.begin(), sizes.end(), 0));
  comm.allgatherv(local_values.data(), local_size, all_values.data(), sizes.data(), offsets.data());
  std::sort(all_values.begin(), all_values.end());
  all_values.erase(std::unique(all_values.begin(),
                               all_values.end(),
                               [](const auto& lhs, const auto& rhs) { return std::abs(lhs - rhs) < 1e-12; }),
                   all_values.end());
  return all_values;
}


template <class SpaceType>
void check_dof_communicator(const SpaceType& space)
{
  const auto& comm = space.grid_view().comm();
  const auto expected = unique_values(space);
  const auto global_values = gather_unique_values(expected, comm);
  // each DoF has exactly one owner
  const auto owned = owned_dofs(space);
  const size_t num_owned = std::count(owned.begin(), owned.end(), true);
  EXPECT_EQ(global_values.size(), comm.sum(num_owned));
  // which sends the value of this DoF to everyone else
  auto actual = expected.copy();
  for (size_t ii = 0; ii < actual.size(); ++ii)
    if (!owned[ii])
      actual[ii] = std::numeric_limits<double>::max();
  space.dof_communicator().copyOwnerToAll(actual.backend(), actual.backend());
  for (size_t ii = 0; ii < actual.size(); ++ii)
    EXPECT_NEAR(expected[ii], actual[ii], 1e-12) << "DoF " << ii << " on rank " << comm.rank();
  // global scalar products count each DoF once
  const double squared_norm = std::inner_product(global_values.begin(), global_values.end(), global_values.begin(), 0.);
  double actual_squared_norm = 0.;
  space.dof_communicator().dot(expected.backend(), expected.backend(), actual_squared_norm);
  EXPECT_NEAR(squared_norm, actual_squared_norm, 1e-10 * squared_norm);
}


template <class G>
struct DofCommunicatorTest : public ::testing::Test
{
  static_assert(XT::UseParallelCommunication<typename G::Communication>::value);

  DofCommunicatorTest()
    : grid(make_grid())
  {
  }

  // by default a different number of elements per direction, so that the subdomains are not symmetric
  static auto make_grid(const std::string& num_elements = "[7 5 3]")
  {
    auto config = XT::Grid::cube_gridprovider_default_config();
    config["num_elements"] = num_elements;
    return XT::Grid::make_cube_grid<G>(config);
  }

  XT::Grid::GridProvider<G> grid;
};


using Grids = ::testing::Types<YASP_2D_EQUIDISTANT_OFFSET,
                               YASP_3D_EQUIDISTANT_OFFSET
#  if HAVE_DUNE_ALUGRID
                               ,
                               ALU_2D_SIMPLEX_CONFORMING,
                               ALU_3D_SIMPLEX_CONFORMING
#  endif
#  if HAVE_DUNE_UGGRID
                               ,
                               UG_2D
#  endif
                               >;
TYPED_TEST_SUITE(DofCommunicatorTest, Grids);


TYPED_TEST(DofCommunicatorTest, finite_volume)
{
  check_dof_communicator(make_finite_volume_space(this->grid.leaf_view()));
}

TYPED_TEST(DofCommunicatorTest, discontinuous_lagrange)
{
  check_dof_communicator(make_discontinuous_lagrange_space(this->grid.leaf_view(), 1));
}

TYPED_TEST(DofCommunicatorTest, continuous_lagrange_p1)
{
  check_dof_communicator(make_continuous_lagrange_space(this->grid.leaf_view(), 1));
}

TYPED_TEST(DofCommunicatorTest, continuous_lagrange_p2)
{
  check_dof_communicator(make_continuous_lagrange_space(this->grid.leaf_view(), 2));
}

TYPED_TEST(DofCommunicatorTest, raviart_thomas)
{
  check_dof_communicator(make_raviart_thomas_space(this->grid.leaf_view(), 0));
}

TYPED_TEST(DofCommunicatorTest, finite_volume_skeleton)
{
  check_dof_communicator(make_finite_volume_skeleton_space(this->grid.leaf_view()));
}

TYPED_TEST(DofCommunicatorTest, ranks_without_elements)
{
  if (XT::Grid::is_yaspgrid<TypeParam>::value)
    GTEST_SKIP() << "YaspGrid requires at least one element per rank";
  // a single cube, which has to end up on one rank (or its simplices on a few)
  const auto coarse_grid = TestFixture::make_grid("[1 1 1]");
  check_dof_communicator(make_finite_volume_space(coarse_grid.leaf_view()));
  check_dof_communicator(make_discontinuous_lagrange_space(coarse_grid.leaf_view(), 1));
  check_dof_communicator(make_continuous_lagrange_space(coarse_grid.leaf_view(), 1));
  check_dof_communicator(make_continuous_lagrange_space(coarse_grid.leaf_view(), 2));
  check_dof_communicator(make_raviart_thomas_space(coarse_grid.leaf_view(), 0));
  check_dof_communicator(make_finite_volume_skeleton_space(coarse_grid.leaf_view()));
}


// Solves a distributed reaction diffusion problem with a known solution by each of the solvers. This needs a grid with
// an overlap, as the solvers require the complete rows of the matrix for the DoFs owned by a rank.
GTEST_TEST(MatrixOperatorTest, solves_a_distributed_problem)
{
  const auto grid = DofCommunicatorTest<YASP_2D_EQUIDISTANT_OFFSET>::make_grid();
  const auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);
  using E = XT::Grid::extract_entity_t<std::decay_t<decltype(grid_view)>>;
  BilinearForm bilinear_form(grid_view);
  bilinear_form += LocalElementIntegralBilinearForm<E>(LocalLaplaceIntegrand<E>());
  bilinear_form += LocalElementIntegralBilinearForm<E>(LocalProductIntegrand<E>());
  auto op = make_matrix_operator<MatrixType>(space, Stencil::element);
  op.append(bilinear_form);
  op.assemble();

  const auto expected = unique_values(space);
  // the rows of the DoFs at the boundary of the overlap are incomplete, but only the ones of the owner are used
  VectorType rhs(expected.size(), 0.);
  op.matrix().mv(expected, rhs);
  space.dof_communicator().copyOwnerToAll(rhs.backend(), rhs.backend());

  // not op.invert_options(), which also contains the newton scheme
  using Solver = XT::LA::Solver<MatrixType, typename std::decay_t<decltype(space)>::DofCommunicatorType>;
  for (const auto& type : Solver::types()) {
    SCOPED_TRACE(type);
    VectorType solution(expected.size(), 0.);
    op.apply_inverse(rhs, solution, op.invert_options(type));
    for (size_t ii = 0; ii < expected.size(); ++ii)
      EXPECT_NEAR(expected[ii], solution[ii], 1e-6) << "DoF " << ii << " on rank " << grid_view.comm().rank();
  }
}


#else // HAVE_MPI


GTEST_TEST(DofCommunicatorTest, all)
{
  GTEST_SKIP() << "requires MPI";
}


#endif // HAVE_MPI
