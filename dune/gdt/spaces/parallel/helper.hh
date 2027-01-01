// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2018)
//   René Fritze     (2017 - 2018)
//   Tobias Leibner  (2018)

/**
 * \file  helper.hh
 * \brief Helper for setting up the parallel DoF index set of a space for MPI communication.
 **/
#ifndef DUNE_GDT_SPACES_PARALLEL_HELPER_HH
#define DUNE_GDT_SPACES_PARALLEL_HELPER_HH

#if HAVE_MPI

#  include <algorithm>
#  include <limits>
#  include <numeric>
#  include <vector>

#  include <dune/common/dynvector.hh>

#  include <dune/grid/common/gridenums.hh>
#  include <dune/grid/common/rangegenerators.hh>

#  include <dune/istl/owneroverlapcopy.hh>

#  include "datahandles.hh"

namespace Dune {
namespace GDT {
namespace internal {


/**
 * \brief Replaces each value by the minimum among all ranks which know the DoF.
 *
 * Two ranks may know the same DoF without communicating on its entity (if one of them only knows it from a ghost
 * element of a third rank). So this is repeated until the values do not change anymore on any rank.
 */
template <class GV, class T>
void communicate_minimum(const GV& grid_view, const EntityDofs<GV>& entity_dofs, std::vector<T>& values)
{
  int changed = 1;
  while (changed > 0) {
    const auto previous = values;
    communicate_dofs(grid_view, entity_dofs, values, All_All_Interface, [](const T& lhs, const T& rhs) {
      return std::min(lhs, rhs);
    });
    changed = grid_view.comm().max(static_cast<int>(values != previous));
  }
} // ... communicate_minimum(...)


} // namespace internal


/**
 * \brief Sets up the index set and the remote indices of a dof communicator.
 *
 * The index set contains all DoFs which are known to several ranks. Each of these is owned by the lowest rank on which
 * it is attached to an interior element, and is a copy on all others.
 *
 * \note This is a collective operation.
 */
template <class GV, class DofCommunicatorType>
void setup_parallel_index_set(const MapperInterface<GV>& mapper, DofCommunicatorType& dof_communicator)
{
  using GlobalIndex = typename DofCommunicatorType::ParallelIndexSet::GlobalIndex;
  using LocalIndex = typename DofCommunicatorType::ParallelIndexSet::LocalIndex;
  constexpr auto unknown = std::numeric_limits<GlobalIndex>::max();
  const auto& grid_view = mapper.grid_view();
  const auto& comm = grid_view.comm();
  std::vector<int> owner(mapper.size(), std::numeric_limits<int>::max());
  std::vector<GlobalIndex> parallel_indices(mapper.size(), unknown);

  if (comm.size() > 1) {
    const EntityDofs<GV> entity_dofs(mapper);
    // find the owner of each DoF
    DynamicVector<size_t> global_indices(mapper.max_local_size());
    for (auto&& element : elements(grid_view, Partitions::interior)) {
      mapper.global_indices(element, global_indices);
      for (size_t ii = 0; ii < mapper.local_size(element); ++ii)
        owner[global_indices[ii]] = comm.rank();
    }
    internal::communicate_minimum(grid_view, entity_dofs, owner);

    // mark the DoFs which are known to other ranks, i.e. all those for which something is received
    std::vector<int> shared(mapper.size(), 0);
    communicate_dofs(
        grid_view, entity_dofs, shared, All_All_Interface, [](const int& /*lhs*/, const int& /*rhs*/) { return 1; });

    // number the shared ones consecutively, the owner decides
    const auto is_shared_and_owned = [&](const size_t dof) { return shared[dof] > 0 && owner[dof] == comm.rank(); };
    GlobalIndex num_shared_and_owned = 0;
    for (size_t dof = 0; dof < mapper.size(); ++dof)
      num_shared_and_owned += is_shared_and_owned(dof) ? 1 : 0;
    std::vector<GlobalIndex> all_num_shared_and_owned(comm.size());
    comm.allgather(&num_shared_and_owned, 1, all_num_shared_and_owned.data());
    GlobalIndex next_index = std::accumulate(
        all_num_shared_and_owned.begin(), all_num_shared_and_owned.begin() + comm.rank(), GlobalIndex(0));
    for (size_t dof = 0; dof < mapper.size(); ++dof)
      if (is_shared_and_owned(dof))
        parallel_indices[dof] = next_index++;
    internal::communicate_minimum(grid_view, entity_dofs, parallel_indices);
  }

  // this is also required on a single rank, since the communicator refuses to communicate without (empty) remote
  // indices
  auto& index_set = dof_communicator.indexSet();
  index_set.beginResize();
  for (size_t dof = 0; dof < mapper.size(); ++dof)
    if (parallel_indices[dof] != unknown)
      index_set.add(parallel_indices[dof],
                    LocalIndex(dof,
                               owner[dof] == comm.rank() ? OwnerOverlapCopyAttributeSet::owner
                                                         : OwnerOverlapCopyAttributeSet::copy));
  index_set.endResize();

  // We deliberately do not call setNeighbours(): this would be faster, but the ranks we share DoFs with are not
  // necessarily the ones we receive data from (see communicate_minimum()), and it does not work if there are ranks
  // without any neighbours (these would wait for everyone else).
  dof_communicator.remoteIndices().template rebuild<false>();
} // ... setup_parallel_index_set(...)


} // namespace GDT
} // namespace Dune

#endif // HAVE_MPI

#endif // DUNE_GDT_SPACES_PARALLEL_HELPER_HH
