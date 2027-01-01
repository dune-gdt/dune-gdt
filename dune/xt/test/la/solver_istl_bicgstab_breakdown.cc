// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2026 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze (2026)

// This one has to come first (includes the config.h)!
#include <dune/xt/test/main.hxx>

#include <string>
#include <vector>

#include <dune/xt/la/container/istl.hh>
#include <dune/xt/la/container/pattern.hh>
#include <dune/xt/la/solver.hh>
#include <dune/xt/la/solver/istl.hh>

using namespace Dune::XT;
using namespace Dune::XT::LA;

namespace {


using MatrixType = IstlRowMajorSparseMatrix<double>;
using VectorType = IstlDenseVector<double>;
using SolverType = Solver<MatrixType>;


/// \brief A 3x3 matrix with constant diagonal and constant off-diagonal.
MatrixType make_matrix(const double diagonal, const double off_diagonal)
{
  MatrixType matrix(3, 3, dense_pattern(3, 3));
  for (size_t ii = 0; ii < 3; ++ii)
    for (size_t jj = 0; jj < 3; ++jj)
      matrix.set_entry(ii, jj, ii == jj ? diagonal : off_diagonal);
  return matrix;
}


double relative_residual(const MatrixType& matrix, const VectorType& solution, const VectorType& rhs)
{
  VectorType residual(rhs.size());
  matrix.mv(solution, residual);
  residual -= rhs;
  return residual.l2_norm() / rhs.l2_norm();
}


} // namespace


// <rt, v> becomes exactly zero in the second iteration for this system, see issue #532.
GTEST_TEST(istl_solver_bicgstab_breakdown, default_type_solves_issue_532)
{
  const auto matrix = make_matrix(4., 1.);
  const VectorType rhs(std::vector<double>{1., 0., 0.});
  VectorType solution(3, 0.);
  SolverType(matrix).apply(rhs, solution);
  // the restarted solver has to reach the precision requested for the original system, which is 1e-10 by default
  EXPECT_LT(relative_residual(matrix, solution, rhs), 1e-9);
}


// Systems with this structure are particularly prone to breakdowns.
GTEST_TEST(istl_solver_bicgstab_breakdown, all_types_solve_structured_systems)
{
  for (const double diagonal : {3., 4., 5., 6., 8., 10.}) {
    for (const double off_diagonal : {-1., 1., 2.}) {
      const auto matrix = make_matrix(diagonal, off_diagonal);
      const SolverType solver(matrix);
      for (int ii = 1; ii < 27; ++ii) {
        const VectorType rhs(std::vector<double>{ii % 3 - 1., (ii / 3) % 3 - 1., ii / 9 - 1.});
        if (rhs.l2_norm() == 0.)
          continue;
        for (const auto& type : SolverType::types()) {
#if !HAVE_SUPERLU && !HAVE_SUITESPARSE_UMFPACK
          // without a direct solver, the AMG of dune-istl solves the coarse system by a BiCGSTAB of its own, which we
          // cannot restart
          if (type.substr(0, 13) == "bicgstab.amg.")
            continue;
#endif
          VectorType solution(3, 0.);
          EXPECT_NO_THROW(solver.apply(rhs, solution, type)) << "type = " << type << ", diagonal = " << diagonal
                                                             << ", off_diagonal = " << off_diagonal << ", ii = " << ii;
          EXPECT_LT(relative_residual(matrix, solution, rhs), 1e-8)
              << "type = " << type << ", diagonal = " << diagonal << ", off_diagonal = " << off_diagonal
              << ", ii = " << ii;
        }
      }
    }
  }
}


// For a skew-symmetric matrix, the very first <rt, v> is zero without a preconditioner. Restarting cannot help, as no
// progress was made, so this has to be reported (instead of restarting forever).
GTEST_TEST(istl_solver_bicgstab_breakdown, breakdown_without_progress_throws)
{
  MatrixType matrix(2, 2, dense_pattern(2, 2));
  matrix.set_entry(0, 0, 0.);
  matrix.set_entry(0, 1, 1.);
  matrix.set_entry(1, 0, -1.);
  matrix.set_entry(1, 1, 0.);
  const VectorType rhs(std::vector<double>{1., 0.});
  VectorType solution(2, 0.);
  EXPECT_THROW(SolverType(matrix).apply(rhs, solution, "bicgstab"), LA::Exceptions::linear_solver_failed);
}


// This system requires one iteration before and two after the restart to reach the given precision. Each start on its
// own would thus get along with two iterations, but max_iter is meant to limit their sum.
GTEST_TEST(istl_solver_bicgstab_breakdown, max_iter_limits_the_total_number_of_iterations)
{
  const auto matrix = make_matrix(4., 1.);
  const VectorType rhs(std::vector<double>{1., 0., 0.});
  const SolverType solver(matrix);
  auto options = SolverType::options("bicgstab.ssor");
  options.set("precision", "1e-13", /*overwrite=*/true);
  options.set("max_iter", "2", /*overwrite=*/true);
  VectorType solution(3, 0.);
  EXPECT_THROW(solver.apply(rhs, solution, options), LA::Exceptions::linear_solver_failed);
  options.set("max_iter", "3", /*overwrite=*/true);
  solution *= 0.;
  EXPECT_NO_THROW(solver.apply(rhs, solution, options));
}
