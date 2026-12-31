// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2026 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze (2026)

// Regression tests for #528: the shifted QR algorithm used to stall (or to return inaccurate eigenvalues) if the
// matrix has nearly equal eigenvalues, because its shift was computed with cancellation.

#include <dune/xt/test/main.hxx> // <- has to come first (includes the config.h)!

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include <dune/common/dynmatrix.hh>

#include <dune/xt/common/fmatrix.hh>
#include <dune/xt/la/eigen-solver.hh>
#include <dune/xt/la/eigen-solver/internal/shifted-qr.hh>

using namespace Dune;
using namespace Dune::XT;

static constexpr double tolerance = 1e-13;


/// \brief Checks the eigenvalues of the symmetric matrix against expected (in any order) and that A v = lambda v holds.
void check_shifted_qr(const DynamicMatrix<double>& matrix, std::vector<double> expected)
{
  const size_t size = matrix.rows();
  std::vector<double> eigenvalues;
  DynamicMatrix<double> eigenvectors(size, size, 0.);
  ASSERT_NO_THROW(
      LA::internal::compute_real_eigenvalues_and_real_right_eigenvectors_using_qr(matrix, eigenvalues, eigenvectors));
  ASSERT_EQ(size, eigenvalues.size());
  for (size_t ii = 0; ii < size; ++ii)
    for (size_t jj = 0; jj < size; ++jj) {
      double residual = -eigenvalues[jj] * eigenvectors[ii][jj];
      for (size_t kk = 0; kk < size; ++kk)
        residual += matrix[ii][kk] * eigenvectors[kk][jj];
      EXPECT_NEAR(0., residual, tolerance);
    }
  std::sort(eigenvalues.begin(), eigenvalues.end());
  std::sort(expected.begin(), expected.end());
  for (size_t ii = 0; ii < size; ++ii)
    EXPECT_NEAR(expected[ii], eigenvalues[ii], tolerance);
} // ... check_shifted_qr(...)


GTEST_TEST(ShiftedQrEigenSolver, converges_for_nearly_equal_eigenvalues_full_matrix)
{
  // 2 on the diagonal, epsilon everywhere else
  for (const double epsilon : {1e-4, 1e-7, 1e-8, 1e-9, 1e-10, 1e-12, 1e-14})
    for (size_t size = 2; size <= 6; ++size) {
      SCOPED_TRACE(::testing::Message() << "size = " << size << ", epsilon = " << epsilon);
      DynamicMatrix<double> matrix(size, size, epsilon);
      for (size_t ii = 0; ii < size; ++ii)
        matrix[ii][ii] = 2.;
      std::vector<double> expected(size, 2. - epsilon);
      expected[0] = 2. + static_cast<double>(size - 1) * epsilon;
      check_shifted_qr(matrix, expected);
    }
}

GTEST_TEST(ShiftedQrEigenSolver, converges_for_nearly_equal_eigenvalues_tridiagonal_matrix)
{
  // 2 on the diagonal, epsilon next to it
  for (const double epsilon : {1e-4, 1e-7, 1e-8, 1e-9, 1e-10, 1e-12, 1e-14})
    for (size_t size = 2; size <= 6; ++size) {
      SCOPED_TRACE(::testing::Message() << "size = " << size << ", epsilon = " << epsilon);
      DynamicMatrix<double> matrix(size, size, 0.);
      std::vector<double> expected(size);
      for (size_t ii = 0; ii < size; ++ii) {
        matrix[ii][ii] = 2.;
        if (ii + 1 < size)
          matrix[ii][ii + 1] = matrix[ii + 1][ii] = epsilon;
        expected[ii] =
            2.
            + 2. * epsilon * std::cos(static_cast<double>(ii + 1) * std::numbers::pi / static_cast<double>(size + 1));
      }
      check_shifted_qr(matrix, expected);
    }
}

GTEST_TEST(ShiftedQrEigenSolver, is_usable_through_eigen_solver_for_nearly_equal_eigenvalues)
{
  const FieldMatrix<double, 2, 2> matrix{{2., 1e-10}, {1e-10, 2.}};
  const LA::EigenSolver<FieldMatrix<double, 2, 2>> solver(matrix, "shifted_qr");
  // also asserts the eigendecomposition, by default
  const auto eigenvalues = solver.real_eigenvalues();
  ASSERT_EQ(2, eigenvalues.size());
  EXPECT_NEAR(2. - 1e-10, std::min(eigenvalues[0], eigenvalues[1]), tolerance);
  EXPECT_NEAR(2. + 1e-10, std::max(eigenvalues[0], eigenvalues[1]), tolerance);
}
