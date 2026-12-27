// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2019 - 2020)
//   René Fritze     (2019 - 2020)
//   Tobias Leibner  (2019 - 2020)

/// \file
/// \brief Solver for saddle point systems via the Schur complement.

#ifndef DUNE_XT_LA_SOLVER_ISTL_SADDLEPOINT_HH
#define DUNE_XT_LA_SOLVER_ISTL_SADDLEPOINT_HH

#include "config.h"

#include <type_traits>
#include <cmath>

#include <dune/istl/operators.hh>
#include <dune/istl/solvers.hh>

#include "dune/xt/common/exceptions.hh"
#include "dune/xt/common/configuration.hh"
#include "dune/xt/la/container/istl.hh"
#include "dune/xt/la/solver.hh"
#if HAVE_DUNE_ISTL
#  include <dune/xt/la/solver/istl/preconditioners.hh>
#  include <dune/xt/la/solver/istl/schurcomplement.hh>
#endif // HAVE_DUNE_ISTL

namespace Dune::XT::LA {


// Solver for saddle point system (A B1; B2^T C) (u; p) = (f; g) using the Schur complement, i.e., solve (B2^T A^{-1} B1
// - C) p = B2^T A^{-1} f - g first and then u = A^{-1} (F - B1 p)
/// \brief Solves a saddle point system (A B1; B2^T C) (u; p) = (f; g) using the Schur complement.
template <class VectorType, class MatrixType, class CommunicatorType = SequentialCommunication>
class SaddlePointSolver
{
  // dune-istl backend results in NaN runtime errors since the DUNE 2.7 -> 2.10 transition
  static_assert(!std::is_same_v<VectorType, IstlDenseVector<double>>);
  static_assert(!std::is_same_v<MatrixType, IstlRowMajorSparseMatrix<double>>);

public:
  using Vector = VectorType;
  using Matrix = MatrixType;
  using Field = typename VectorType::ScalarType;

  // Matrix and vector dimensions are
  // A: m x m, B1, B2: m x n, C: n x n, f: m, g: n
  SaddlePointSolver(const Matrix& A, const Matrix& B1, const Matrix& B2, const Matrix& C)
    : A_(A)
    , B1_(B1)
    , B2_(B2)
    , C_(C)
  {
  }

  static std::vector<std::string> types()
  {
    std::vector<std::string> ret{"direct"
#if HAVE_DUNE_ISTL
                                 ,
                                 "cg_cg_schurcomplement",
                                 "cg_direct_schurcomplement"
#endif // HAVE_DUNE_ISTL
    };
    return ret;
  } // ... types()

  /// \note The option post_check_solves_system refers to the whole system. The solves with A can be checked
  /// individually
  ///       by setting this option in the sub-configuration inner_solver, which holds the options for these solves.
  static XT::Common::Configuration options(const std::string& type = "")
  {
    const std::string tp = !type.empty() ? type : types()[0];
    internal::SolverUtils::check_given(tp, types());
    Common::Configuration general_opts({"type", "post_check_solves_system", "verbose"}, {tp.c_str(), "0", "0"});
    Common::Configuration iterative_options({"max_iter", "precision"}, {"10000", "1e-10"});
    iterative_options += general_opts;
    if (tp == "direct")
      return general_opts;
#if HAVE_DUNE_ISTL
    if (tp == "cg_direct_schurcomplement" || tp == "cg_cg_schurcomplement")
      return iterative_options;
#endif // HAVE_DUNE_ISTL
    return general_opts;
  } // ... options(...)

  void apply(const Vector& f, const Vector& g, Vector& u, Vector& p) const
  {
    apply(f, g, u, p, types()[0]);
  }

  void apply(const Vector& f, const Vector& g, Vector& u, Vector& p, const std::string& type) const
  {
    apply(f, g, u, p, options(type));
  }

  int verbosity(const Common::Configuration& opts, const Common::Configuration& default_opts) const
  {
    const auto actual_value = opts.get("verbose", default_opts.get<int>("verbose"));
    return actual_value;
  }

  void apply(const Vector& f, const Vector& g, Vector& u, Vector& p, const Common::Configuration& opts) const
  {
    const auto threshold = opts.get("post_check_solves_system", 0.);
    if (threshold > 0.) {
      // u and p may refer to the same vectors as f and g, so keep the original right hand side for the check
      const Vector original_f = f;
      const Vector original_g = g;
      solve(f, g, u, p, opts);
      post_check(original_f, original_g, u, p, opts, threshold);
    } else
      solve(f, g, u, p, opts);
  }

private:
  void solve(const Vector& f, const Vector& g, Vector& u, Vector& p, const Common::Configuration& opts) const
  {
    const auto type = opts.get<std::string>("type");
    if (type == "direct")
      solve_direct(f, g, u, p, opts);
#if HAVE_DUNE_ISTL
    else if (type == "cg_direct_schurcomplement" || type == "cg_cg_schurcomplement")
      solve_schurcomplement(f, g, u, p, opts);
#endif // HAVE_DUNE_ISTL
  } // ... solve(...)

  /// Assembles the matrix [A B1; B2^T C], where A is of size m x m and C is of size n x n.
  Matrix system_matrix(const size_t m, const size_t n) const
  {
    // copy matrices to saddle point system matrix
    // create pattern first
    XT::LA::SparsityPatternDefault system_matrix_pattern(m + n);
    const auto pattern_A = A_.pattern();
    const auto pattern_B1 = B1_.pattern();
    const auto pattern_B2 = B2_.pattern();
    const auto pattern_C = C_.pattern();
    for (size_t ii = 0; ii < m; ++ii) {
      for (const auto& jj : pattern_A.inner(ii))
        system_matrix_pattern.insert(ii, jj);
      for (const auto& jj : pattern_B1.inner(ii))
        system_matrix_pattern.insert(ii, m + jj);
      for (const auto& jj : pattern_B2.inner(ii))
        system_matrix_pattern.insert(m + jj, ii);
    } // ii
    for (size_t ii = 0; ii < n; ++ii)
      for (const auto& jj : pattern_C.inner(ii))
        system_matrix_pattern.insert(m + ii, m + jj);
    system_matrix_pattern.sort();

    // now copy the matrices
    Matrix ret(m + n, m + n, system_matrix_pattern);
    for (size_t ii = 0; ii < m; ++ii) {
      for (const auto& jj : pattern_A.inner(ii))
        ret.set_entry(ii, jj, A_.get_entry(ii, jj));
      for (const auto& jj : pattern_B1.inner(ii))
        ret.set_entry(ii, m + jj, B1_.get_entry(ii, jj));
      for (const auto& jj : pattern_B2.inner(ii))
        ret.set_entry(m + jj, ii, B2_.get_entry(ii, jj));
    } // ii
    for (size_t ii = 0; ii < n; ++ii)
      for (const auto& jj : pattern_C.inner(ii))
        ret.set_entry(m + ii, m + jj, C_.get_entry(ii, jj));
    return ret;
  } // ... system_matrix(...)

  void solve_direct(const Vector& f, const Vector& g, Vector& u, Vector& p, const Common::Configuration& opts) const
  {
    const size_t m = f.size();
    const size_t n = g.size();
    const auto matrix = system_matrix(m, n);

    // also copy the rhs
    Vector system_vector(m + n, 0.), solution_vector(m + n, 0.);
    for (size_t ii = 0; ii < m; ++ii)
      system_vector[ii] = f[ii];
    for (size_t ii = 0; ii < n; ++ii)
      system_vector[m + ii] = g[ii];

    // solve the system by a direct solver
    if (opts.has_sub("inner_solver"))
      XT::LA::solve(matrix, system_vector, solution_vector, opts.sub("inner_solver"));
    else
      XT::LA::solve(matrix, system_vector, solution_vector);

    // copy to result vectors
    for (size_t ii = 0; ii < m; ++ii)
      u[ii] = solution_vector[ii];
    for (size_t ii = 0; ii < n; ++ii)
      p[ii] = solution_vector[m + ii];
  } // ... solve_direct(...)

#if HAVE_DUNE_ISTL
  void
  solve_schurcomplement(const Vector& f, const Vector& g, Vector& u, Vector& p, const Common::Configuration& opts) const
  {
    const auto type = opts.get<std::string>("type");
    // calculate rhs B2^T A^{-1} f - g
    auto Ainv_f = f;
    auto rhs_p = g;
    SchurComplementOperator<Vector, Matrix, CommunicatorType> schur_complement_op(
        A_,
        B1_,
        B2_,
        C_,
        opts.has_sub("inner_solver") ? opts.sub("inner_solver")
                                     : XT::LA::SolverOptions<Matrix, CommunicatorType>::options(
                                           type == "cg_direct_schurcomplement" ? "" : "cg"));
    apply_A_inv(schur_complement_op, f, Ainv_f);
    B2_.mtv(Ainv_f, rhs_p);
    rhs_p -= g;

    // Solve S p = rhs
    IdentityPreconditioner<SchurComplementOperator<Vector, Matrix, CommunicatorType>> prec(
        SolverCategory::Category::sequential);
    Dune::CGSolver<Vector> outer_solver(schur_complement_op, prec, 1e-10, 10000, 0, false);
    InverseOperatorResult res;
    outer_solver.apply(p, rhs_p, res);

    // Now solve u = A^{-1}(f - B1 p)
    auto rhs_u = f;
    rhs_u -= B1_ * p;
    apply_A_inv(schur_complement_op, rhs_u, u);
  } // ... solve_schurcomplement(...)
#endif // HAVE_DUNE_ISTL

#if HAVE_DUNE_ISTL
  static void apply_A_inv(const SchurComplementOperator<Vector, Matrix, CommunicatorType>& schur_complement_op,
                          const Vector& rhs,
                          Vector& solution)
  {
    // avoid calling the dune-istl CG solver with an initial defect of 0, see SchurComplementOperator::apply
    if (XT::Common::is_zero(rhs.two_norm()))
      solution *= 0.;
    else
      schur_complement_op.apply_A_inv(rhs, solution);
  }
#endif // HAVE_DUNE_ISTL

  /// Checks that (u, p) solves the whole system up to the given threshold.
  void post_check(const Vector& f,
                  const Vector& g,
                  const Vector& u,
                  const Vector& p,
                  const Common::Configuration& opts,
                  const double threshold) const
  {
    // A u + B1 p - f
    auto residual_u = f;
    auto B1_p = f;
    A_.mv(u, residual_u);
    B1_.mv(p, B1_p);
    residual_u += B1_p;
    residual_u -= f;
    // B2^T u + C p - g
    auto residual_p = g;
    auto C_p = g;
    B2_.mtv(u, residual_p);
    C_.mv(p, C_p);
    residual_p += C_p;
    residual_p -= g;
    for (const auto* residual : {&residual_u, &residual_p}) {
      const auto sup_norm = residual->sup_norm();
      // the maximum may miss a nan, the sum in the two_norm does not
      DUNE_THROW_IF(!(sup_norm <= threshold) || Common::isnan(residual->two_norm()),
                    Exceptions::linear_solver_failed_bc_the_solution_does_not_solve_the_system,
                    "The computed solution does not solve the saddle point system and you requested checking (see "
                    "options below)!\n"
                        << "If you want to disable this check, set 'post_check_solves_system = 0' in the options.\n\n"
                        << "  residual.sup_norm() = " << sup_norm << "\n\n"
                        << "Those were the given options:\n\n"
                        << opts);
    }
  } // ... post_check(...)

  const Matrix& A_;
  const Matrix& B1_;
  const Matrix& B2_;
  const Matrix& C_;
};


} // namespace Dune::XT::LA

#endif // DUNE_XT_LA_SOLVER_ISTL_SADDLEPOINT_HH
