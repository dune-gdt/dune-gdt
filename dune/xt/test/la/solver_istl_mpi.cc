// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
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
#  include <cmath>

#  include <dune/istl/owneroverlapcopy.hh>

#  include <dune/xt/la/container/istl.hh>
#  include <dune/xt/la/container/pattern.hh>
#  include <dune/xt/la/solver/istl.hh>

using namespace Dune;

using CommunicatorType = OwnerOverlapCopyCommunication<unsigned long, int>;
using MatrixType = XT::LA::IstlRowMajorSparseMatrix<double>;
using VectorType = XT::LA::IstlDenseVector<double>;


static double expected_solution(const double global_index)
{
  return std::sin(0.1 * global_index) + 0.01 * global_index;
}


// Solves the finite difference discretization of the Laplace operator in 1d with Dirichlet boundary values, distributed
// among the ranks with an overlap of one row, and compares with the known solution.
GTEST_TEST(solver_istl_mpi, solves_a_distributed_system)
{
  const auto world = MPIHelper::getCommunication();
  const size_t rank = world.rank();
  const size_t num_ranks = world.size();
  const size_t global_size = 100;
  // these are our own rows ...
  const size_t owned_begin = rank * global_size / num_ranks;
  const size_t owned_end = (rank + 1) * global_size / num_ranks;
  // ... and these include the overlap
  const size_t begin = owned_begin == 0 ? 0 : owned_begin - 1;
  const size_t end = std::min(owned_end + 1, global_size);
  const size_t local_size = end - begin;

  CommunicatorType communicator(MPIHelper::getCommunicator(), SolverCategory::overlapping);
  using LocalIndex = typename CommunicatorType::ParallelIndexSet::LocalIndex;
  communicator.indexSet().beginResize();
  for (size_t ii = 0; ii < local_size; ++ii) {
    const auto global = begin + ii;
    const bool owned = global >= owned_begin && global < owned_end;
    communicator.indexSet().add(
        global, LocalIndex(ii, owned ? OwnerOverlapCopyAttributeSet::owner : OwnerOverlapCopyAttributeSet::copy, true));
  }
  communicator.indexSet().endResize();
  communicator.remoteIndices().template rebuild<false>();

  XT::LA::SparsityPatternDefault pattern(local_size);
  for (size_t ii = 0; ii < local_size; ++ii) {
    if (ii > 0)
      pattern.insert(ii, ii - 1);
    pattern.insert(ii, ii);
    if (ii + 1 < local_size)
      pattern.insert(ii, ii + 1);
  }
  pattern.sort();
  MatrixType matrix(local_size, local_size, pattern);
  VectorType rhs(local_size, 0.);
  for (size_t ii = 0; ii < local_size; ++ii) {
    const auto global = static_cast<double>(begin + ii);
    matrix.set_entry(ii, ii, 2.);
    if (ii > 0)
      matrix.set_entry(ii, ii - 1, -1.);
    if (ii + 1 < local_size)
      matrix.set_entry(ii, ii + 1, -1.);
    rhs[ii] = 2. * expected_solution(global) - expected_solution(global - 1.) - expected_solution(global + 1.);
  }
  // the boundary values
  if (begin == 0)
    rhs[0] += expected_solution(-1.);
  if (end == global_size)
    rhs[local_size - 1] += expected_solution(static_cast<double>(global_size));

  using Solver = XT::LA::Solver<MatrixType, CommunicatorType>;
  const Solver solver(matrix, communicator);
  for (const auto& type : Solver::types()) {
    SCOPED_TRACE(type);
    VectorType solution(local_size, 0.);
    ASSERT_NO_THROW(solver.apply(rhs, solution, type));
    // the solution has to be correct in the overlap as well
    for (size_t ii = 0; ii < local_size; ++ii)
      EXPECT_NEAR(expected_solution(static_cast<double>(begin + ii)), solution[ii], 1e-6)
          << "global index " << begin + ii;
  }
}


#else // HAVE_MPI


GTEST_TEST(solver_istl_mpi, solves_a_distributed_system)
{
  GTEST_SKIP() << "requires MPI";
}


#endif // HAVE_MPI
