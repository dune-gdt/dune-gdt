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
 * \file  datahandles.hh
 * \brief Exchanges DoF data of a space between MPI processes, communicating on the grid entities the DoFs are attached
 *        to.
 **/
#ifndef DUNE_GDT_SPACES_PARALLEL_DATAHANDLES_HH
#define DUNE_GDT_SPACES_PARALLEL_DATAHANDLES_HH

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <utility>
#include <vector>

#include <dune/common/dynvector.hh>

#include <dune/geometry/type.hh>

#include <dune/grid/common/datahandleif.hh>
#include <dune/grid/common/gridenums.hh>
#include <dune/grid/common/mcmgmapper.hh>
#include <dune/grid/common/rangegenerators.hh>

#include <dune/gdt/spaces/mapper/interfaces.hh>

namespace Dune {
namespace GDT {


/**
 * \brief Knows for each entity of a grid view (of any codim) the global indices of the DoFs attached to it.
 *
 * It is not enough to know the DoFs of each element to communicate them: there are parallel grids without any ghost or
 * overlap elements (such as the conforming ALUGrid), where the ranks only share the lower dimensional entities in
 * between.
 *
 * \sa MapperInterface::attached_sub_entity
 */
template <class GV>
class EntityDofs
{
  static constexpr int d = GV::dimension;

public:
  //! \note This is a collective operation.
  explicit EntityDofs(const MapperInterface<GV>& mapper)
    : entity_mapper_(mapper.grid_view(), [](const GeometryType& /*type*/, int /*dim*/) { return true; })
    , dofs_(entity_mapper_.size())
  {
    has_dofs_.fill(0);
    DynamicVector<size_t> global_indices(mapper.max_local_size());
    for (auto&& element : elements(mapper.grid_view())) {
      mapper.global_indices(element, global_indices);
      for (size_t ii = 0; ii < mapper.local_size(element); ++ii) {
        const auto [sub_entity, codim] = mapper.attached_sub_entity(element, ii);
        dofs_[entity_mapper_.subIndex(element, sub_entity, codim)].push_back(global_indices[ii]);
        has_dofs_[codim] = 1;
      }
    }
    // each DoF has been visited from all elements which share the entity, and the order has to be the same on all ranks
    for (auto& dofs : dofs_) {
      std::sort(dofs.begin(), dofs.end());
      dofs.erase(std::unique(dofs.begin(), dofs.end()), dofs.end());
    }
    // all ranks have to agree on what is communicated, also those without any elements
    mapper.grid_view().comm().max(has_dofs_.data(), static_cast<int>(has_dofs_.size()));
  }

  //! Returns true if there are DoFs attached to entities of this codim (on any rank).
  bool contains(const int codim) const
  {
    return has_dofs_[codim] > 0;
  }

  template <class Entity>
  const std::vector<size_t>& operator()(const Entity& entity) const
  {
    return dofs_[entity_mapper_.index(entity)];
  }

private:
  const MultipleCodimMultipleGeomTypeMapper<GV> entity_mapper_;
  std::vector<std::vector<size_t>> dofs_;
  std::array<int, d + 1> has_dofs_;
}; // class EntityDofs


/**
 * \brief Data handle to communicate one value per DoF, which combines each received value with the one which is already
 *        there.
 *
 * \tparam Combine maps the present and the received value to the new one.
 */
template <class GV, class T, class Combine>
class DofDataHandle : public Dune::CommDataHandleIF<DofDataHandle<GV, T, Combine>, T>
{
public:
  using DataType = T;

  DofDataHandle(const EntityDofs<GV>& entity_dofs, std::vector<T>& values, Combine combine)
    : entity_dofs_(entity_dofs)
    , values_(values)
    , combine_(std::move(combine))
  {
  }

  bool contains(int /*dim*/, int codim) const
  {
    return entity_dofs_.contains(codim);
  }

  //! \note  has to be spelled fixedSize: CommDataHandleIF dispatches via CRTP and its default implementation calls
  //!        asImp().fixedSize(...), so a misspelled override recurses infinitely (stack overflow) when communicating
  bool fixedSize(int /*dim*/, int /*codim*/) const
  {
    // there may be several geometry types per codim
    return false;
  }

  template <class Entity>
  size_t size(const Entity& entity) const
  {
    return entity_dofs_(entity).size();
  }

  template <class MessageBuffer, class Entity>
  void gather(MessageBuffer& buffer, const Entity& entity) const
  {
    for (const auto& dof : entity_dofs_(entity))
      buffer.write(values_[dof]);
  }

  template <class MessageBuffer, class Entity>
  void scatter(MessageBuffer& buffer, const Entity& entity, [[maybe_unused]] size_t size)
  {
    assert(size == entity_dofs_(entity).size());
    for (const auto& dof : entity_dofs_(entity)) {
      T received;
      buffer.read(received);
      values_[dof] = combine_(values_[dof], received);
    }
  }

private:
  const EntityDofs<GV>& entity_dofs_;
  std::vector<T>& values_;
  const Combine combine_;
}; // class DofDataHandle


//! Communicates one value per DoF over the given interface, see DofDataHandle.
template <class GV, class T, class Combine>
void communicate_dofs(const GV& grid_view,
                      const EntityDofs<GV>& entity_dofs,
                      std::vector<T>& values,
                      InterfaceType interface,
                      Combine combine)
{
  DofDataHandle<GV, T, Combine> data_handle(entity_dofs, values, std::move(combine));
  grid_view.communicate(data_handle, interface, ForwardCommunication);
}


} // namespace GDT
} // namespace Dune
#endif // DUNE_GDT_SPACES_PARALLEL_DATAHANDLES_HH
