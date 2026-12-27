// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2017 - 2018)
//   René Fritze     (2018 - 2020)
//   Tim Keil        (2021)
//   Tobias Leibner  (2020 - 2021)

#include <dune/xt/test/main.hxx> // <- this one has to come first (includes the config.h)!

#include "dd_glued.hh"

#if HAVE_DUNE_GRID_GLUE

namespace Dune {
namespace XT {
namespace Grid {


template <>
struct ExpectedResults<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>,
                       YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>>
{
  static int num_coarse_refinements()
  {
    return 0;
  }

  static int num_local_refinements()
  {
    return 2;
  }

  static std::string id()
  {
    return "2d_yaspgrid_yaspgrid";
  }

  static std::set<size_t> num_local_couplings_intersections()
  {
    return {4};
  }
}; // struct ExpectedResults<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>, YaspGrid<2,
// EquidistantOffsetCoordinates<double, 2>>, anything>

#  if HAVE_DUNE_UGGRID

template <>
struct ExpectedResults<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>, UGGrid<2>>
{
  static int num_coarse_refinements()
  {
    return 0;
  }

  static int num_local_refinements()
  {
    return 2;
  }

  static std::string id()
  {
    return "2d_yaspgrid_uggrid";
  }

  static std::set<size_t> num_local_couplings_intersections()
  {
    return {4};
  }
}; // struct ExpectedResults<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>, UGGrid<2>, anything>

#  endif // HAVE_DUNE_UGGRID
#  if HAVE_ALBERTA

template <>
struct ExpectedResults<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>, AlbertaGrid<2, 2>>
{
  static int num_coarse_refinements()
  {
    return 0;
  }

  static int num_local_refinements()
  {
    return 2;
  }

  static std::string id()
  {
    return "2d_yaspgrid_albertagrid";
  }

  static std::set<size_t> num_local_couplings_intersections()
  {
    return {2};
  }
}; // struct ExpectedResults<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>, AlbertaGrid<2, 2>, anything>

#  endif // HAVE_ALBERTA


} // namespace Grid
} // namespace XT
} // namespace Dune


using namespace Dune;
using namespace Dune::XT::Grid;


// clang-format off
using GridTypes = ::testing::Types< std::tuple<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>,
                                     YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>>
//#if HAVE_DUNE_ALUGRID // both the conforming as well as the nonconforming alugrid don't work
//                      , std::tuple<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>,
//                                   ALUGrid<2, 2, simplex, conforming>>
//#endif
#if !HAVE_MPI && HAVE_DUNE_UGGRID
                        , std::tuple<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>, UGGrid<2>>
#endif
#if HAVE_ALBERTA
                        , std::tuple<YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>, AlbertaGrid<2, 2>>
#endif
                        >; // clang-format on

TYPED_TEST_SUITE(GluedDdGridTest, GridTypes);
TYPED_TEST(GluedDdGridTest, setup_works)
{
  this->setup();
}
TYPED_TEST(GluedDdGridTest, glues_can_be_prepared)
{
  this->glues_can_be_prepared();
}
TYPED_TEST(GluedDdGridTest, visualize_is_callable)
{
  this->visualize_is_callable();
}
TYPED_TEST(GluedDdGridTest, couplings_are_of_correct_size)
{
  this->couplings_are_of_correct_size();
}
TYPED_TEST(GluedDdGridTest, local_grids_are_constructable)
{
  this->local_grids_are_constructable();
}
TYPED_TEST(GluedDdGridTest, walk_coupling_views)
{
  this->walk_coupling_views();
}


// The local grid of each macro element has to cover exactly this element, wherever it is.
GTEST_TEST(GluedDdGrid, local_grids_cover_macro_elements_with_negative_coordinates)
{
  using GridType = YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>;
  auto macro_grid = make_cube_grid<GridType>(-3., -1., 2u);
  const DD::Glued<GridType, GridType, Layers::leaf> dd_grid(macro_grid);
  for (auto&& macro_element : elements(dd_grid.macro_grid_view())) {
    // without any refinement, there is a single local element
    const auto local_view = dd_grid.local_grid(macro_element).leaf_view();
    ASSERT_EQ(1, local_view.size(0));
    const auto local_element = *local_view.template begin<0>();
    ASSERT_EQ(macro_element.geometry().corners(), local_element.geometry().corners());
    for (int cc = 0; cc < macro_element.geometry().corners(); ++cc)
      for (size_t ii = 0; ii < 2; ++ii)
        EXPECT_DOUBLE_EQ(macro_element.geometry().corner(cc)[ii], local_element.geometry().corner(cc)[ii]);
  }
}


// The boundary entities are cached, but have to be collected again if the local grid changes.
GTEST_TEST(GluedDdGrid, local_boundary_entities_are_updated_after_local_refinement)
{
  using GridType = YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>;
  auto macro_grid = make_cube_grid<GridType>(0., 1., 1u);
  DD::Glued<GridType, GridType, Layers::leaf> dd_grid(macro_grid, 1);
  const auto macro_element = *dd_grid.macro_grid_view().template begin<0>();
  const auto level = dd_grid.max_local_level(macro_element);
  // 2 x 2 elements, all of them are at the boundary
  EXPECT_EQ(4, dd_grid.local_boundary_entities(macro_element, level).size());
  EXPECT_EQ(4, dd_grid.local_boundary_entities(macro_element, level).size());
  dd_grid.local_grid(macro_element).global_refine(1);
  // 4 x 4 elements, except for the 2 x 2 inner ones
  EXPECT_EQ(12, dd_grid.local_boundary_entities(macro_element, level).size());
}


GTEST_TEST(GluedDdGrid, vtk_writer_uses_the_requested_level)
{
  using GridType = YaspGrid<2, EquidistantOffsetCoordinates<double, 2>>;
  auto macro_grid = make_cube_grid<GridType>(0., 1., 1u);
  const DD::Glued<GridType, GridType, Layers::level> dd_grid(macro_grid, 1);
  // one element on level 0, 2 x 2 elements on the finest level
  auto coarse_writer = DD::make_glued_vtk_writer(dd_grid, 0);
  EXPECT_NO_THROW(coarse_writer.addCellData(0, std::vector<double>(1, 0.), "data"));
  auto fine_writer = DD::make_glued_vtk_writer(dd_grid);
  EXPECT_NO_THROW(fine_writer.addCellData(0, std::vector<double>(4, 0.), "data"));
  EXPECT_NO_THROW(coarse_writer.write("dd_glued_2d_coarse"));
}

#endif // HAVE_DUNE_GRID_GLUE
