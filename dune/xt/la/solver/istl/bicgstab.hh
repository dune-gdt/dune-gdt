// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2026 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze (2026)

/// \file
/// \brief A BiCGSTAB solver based on dune-istl, which is restarted on breakdown.

#ifndef DUNE_XT_LA_SOLVER_ISTL_BICGSTAB_HH
#define DUNE_XT_LA_SOLVER_ISTL_BICGSTAB_HH

#include <iostream>

#include <dune/istl/istlexception.hh>
#include <dune/istl/operators.hh>
#include <dune/istl/preconditioner.hh>
#include <dune/istl/scalarproducts.hh>
#include <dune/istl/solver.hh>
#include <dune/istl/solvers.hh>

namespace Dune::XT::LA::internal {


/**
 * \brief Applies Dune::BiCGSTABSolver and restarts it from the current iterate if it breaks down.
 *
 * BiCGSTAB breaks down if one of its denominators vanishes, which happens in particular for small structured systems,
 * even if these are well-conditioned. Dune::BiCGSTABSolver throws a SolverAbort in that case, but the iterate computed
 * so far is still valid. Restarting from it chooses a new shadow residual, which usually avoids the breakdown.
 *
 * The defect reduction is always measured with respect to the initial defect of the first start, and max_iter bounds
 * the total number of iterations. The SolverAbort is passed on if no full iteration was completed since the last start
 * (as the next one would break down in the same way) or if no iterations are left.
 *
 * \param solution initial guess on entry, solution on exit
 * \param rhs      is overwritten with the defect
 */
template <class VectorType, class RealType>
InverseOperatorResult apply_bicgstab_with_restarts(LinearOperator<VectorType, VectorType>& matrix_operator,
                                                   ScalarProduct<VectorType>& scalar_product,
                                                   Preconditioner<VectorType, VectorType>& preconditioner,
                                                   const RealType precision,
                                                   const int max_iter,
                                                   const int verbose,
                                                   VectorType& solution,
                                                   VectorType& rhs)
{
  const VectorType original_rhs = rhs;
  double achieved_reduction = 1.;
  double elapsed = 0.;
  int iterations = 0;
  while (true) {
    InverseOperatorResult result;
    BiCGSTABSolver<VectorType> solver(matrix_operator,
                                      scalar_product,
                                      preconditioner,
                                      static_cast<RealType>(precision / achieved_reduction),
                                      max_iter - iterations,
                                      verbose);
    try {
      solver.apply(solution, rhs, result);
      result.reduction *= achieved_reduction;
      result.iterations += iterations;
      result.elapsed += elapsed;
      return result;
    } catch (const SolverAbort& e) {
      // dune-istl also fills the result if it throws
      iterations += result.iterations;
      if (result.iterations == 0 || iterations >= max_iter)
        throw;
      achieved_reduction *= result.reduction;
      elapsed += result.elapsed;
      if (verbose > 0)
        std::cout << "=== restarting BiCGSTAB after " << iterations << " iterations: " << e.what() << std::endl;
      // the solver skips this if it throws
      preconditioner.post(solution);
      rhs = original_rhs;
    }
  }
} // ... apply_bicgstab_with_restarts(...)


} // namespace Dune::XT::LA::internal

#endif // DUNE_XT_LA_SOLVER_ISTL_BICGSTAB_HH
