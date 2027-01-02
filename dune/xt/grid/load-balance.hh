// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   dune-gdt developers

/// \file
/// \brief Provides load_balance(), which distributes a grid among the MPI ranks.

#ifndef DUNE_XT_GRID_LOAD_BALANCE_HH
#define DUNE_XT_GRID_LOAD_BALANCE_HH

#include <dune/xt/grid/type_traits.hh>

namespace Dune::XT::Grid {


/**
 * \brief Distributes the grid among the MPI ranks.
 *
 * In contrast to calling loadBalance() on the grid, this may be called several times. This makes a difference for
 * UGGrid, whose loadBalance() can only distribute a grid which is still completely on the first rank and throws
 * otherwise. So a UGGrid stays as it is once it is distributed.
 *
 * \note This is a collective operation.
 */
template <class GridType>
void load_balance(GridType& grid)
{
  static_assert(is_grid<GridType>::value);
  if constexpr (is_uggrid<GridType>::value) {
    const auto& comm = grid.comm();
    const int num_elements_on_other_ranks = comm.rank() == 0 ? 0 : grid.levelGridView(0).size(0);
    if (comm.max(num_elements_on_other_ranks) > 0)
      return;
  }
  grid.loadBalance();
} // ... load_balance(...)


} // namespace Dune::XT::Grid

#endif // DUNE_XT_GRID_LOAD_BALANCE_HH
