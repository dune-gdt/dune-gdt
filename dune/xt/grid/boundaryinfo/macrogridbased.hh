// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Tim Keil (2020 - 2021)

/// \file
/// \brief Boundary info of a micro grid, based on the boundary info of a macro grid.

#ifndef DUNE_XT_GRID_BOUNDARYINFO_MACROGRIDBASED_HH
#define DUNE_XT_GRID_BOUNDARYINFO_MACROGRIDBASED_HH

#include <dune/grid/common/rangegenerators.hh>

#include <dune/xt/grid/boundaryinfo/interfaces.hh>
#include <dune/xt/grid/boundaryinfo/types.hh>
#include <dune/xt/grid/intersection.hh>
#include <dune/xt/grid/type_traits.hh>

namespace Dune::XT::Grid {

/**
 * \brief Boundary info for a micro grid view of a single macro element, based on a boundary info for the macro grid.
 *
 * Micro intersections which lie on an intersection of the macro element obtain the boundary type of the latter, all
 * others are of type NoBoundary.
 *
 * \note Stores a reference to macro_boundary_info, which thus has to outlive this object.
 */
template <class MacroGV, class MicroGV>
class MacroGridBasedBoundaryInfo : public Dune::XT::Grid::BoundaryInfo<Dune::XT::Grid::extract_intersection_t<MicroGV>>
{
  using BaseType = Dune::XT::Grid::BoundaryInfo<Dune::XT::Grid::extract_intersection_t<MicroGV>>;

public:
  using typename BaseType::IntersectionType;
  using MacroBoundaryInfoType = Dune::XT::Grid::BoundaryInfo<Dune::XT::Grid::extract_intersection_t<MacroGV>>;
  using MacroElementType = Dune::XT::Grid::extract_entity_t<MacroGV>;

  MacroGridBasedBoundaryInfo(const MacroGV macro_grid_view,
                             const MacroElementType macro_element,
                             const MacroBoundaryInfoType& macro_boundary_info)
    : macro_grid_view_(macro_grid_view)
    , macro_element_(macro_element)
    , macro_boundary_info_(macro_boundary_info)
  {
  }

  const Dune::XT::Grid::BoundaryType& type(const IntersectionType& intersection) const final
  {
    // find out if this micro intersection lies within the macro element or on a macro intersection
    for (auto&& macro_intersection : intersections(macro_grid_view_, macro_element_)) {
      const int num_corners = intersection.geometry().corners();
      int num_corners_inside = 0;
      int num_corners_outside = 0;
      for (int cc = 0; cc < num_corners; ++cc) {
        const auto micro_corner = intersection.geometry().corner(cc);
        if (XT::Grid::contains(macro_intersection, micro_corner))
          ++num_corners_inside;
        else
          ++num_corners_outside;
      }
      if (num_corners_inside == num_corners && num_corners_outside == 0) {
        // we found the macro intersection this micro intersection belongs to
        return macro_boundary_info_.type(macro_intersection);
      }
    }
    // we could not find a macro intersection this micro intersection belongs to
    return no_boundary_;
  } // ... type(...)

  const MacroGV macro_grid_view_;
  const MacroElementType macro_element_;
  const MacroBoundaryInfoType& macro_boundary_info_;
  const XT::Grid::NoBoundary no_boundary_;
}; // class MacroGridBasedBoundaryInfo


} // namespace Dune::XT::Grid

#endif // DUNE_XT_GRID_BOUNDARYINFO_MACROGRIDBASED_HH
