// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2015 - 2019)
//   René Fritze     (2014 - 2019)
//   Tobias Leibner  (2015 - 2016, 2018, 2020)

#include <dune/xt/test/main.hxx>

#include <dune/xt/common/functional.hh>
#include <dune/xt/common/logstreams.hh>

#include <dune/xt/grid/gridprovider/cube.hh>
#include <dune/xt/grid/functors/boundary-detector.hh>
#include <dune/xt/grid/functors/bounding-box.hh>
#include <dune/xt/grid/parallel/partitioning/ranged.hh>
#include <dune/xt/grid/walker.hh>


using namespace Dune::XT::Common;
using namespace Dune::XT::Grid;
using namespace std;

using GridDims = testing::Types<Int<1>, Int<2>, Int<3>>;

template <class T>
struct GridWalkerTest : public ::testing::Test
{
  static constexpr size_t griddim = T::value;
  // Number of elements per dimension (passed as num_elements to make_cube_grid, not a refinement level). Kept small on
  // purpose: at 128 the 3d instance builds a ~2M-element grid and walks it repeatedly, which times out under the
  // instrumented coverage build (the test is killed before it can flush its profile, so the whole TU reports 0%). All
  // assertions below are invariants that hold at any resolution, so a small grid exercises the same code paths.
  static constexpr size_t level = 8;
  using GridType = Dune::YaspGrid<griddim, Dune::EquidistantOffsetCoordinates<double, griddim>>;
  using GridLayerType = typename GridType::LeafGridView;
  using EntityType = extract_entity_t<GridLayerType>;
  using IntersectionType = extract_intersection_t<GridLayerType>;
  const GridProvider<GridType> grid_prv;
  GridWalkerTest()
    : grid_prv(make_cube_grid<GridType>(0.f, 1.f, level))
  {
  }

  void check_count()
  {
    const auto gv = grid_prv.grid().leafGridView();
    Walker<GridLayerType> walker(gv);
    const auto num_elements = gv.size(0);
    atomic<size_t> count(0);
    atomic<size_t> intersection_count(0);
    auto counter =
        GenericElementFunctor<GridLayerType>(do_nothing, [&count](const EntityType&) { count++; }, do_nothing);
    auto intersection_counter = GenericIntersectionFunctor<GridLayerType>(
        do_nothing,
        [&](const IntersectionType&, const EntityType&, const EntityType&) { intersection_count++; },
        do_nothing);
    auto test1 = [&] {
      walker.append(counter);
      walker.walk(false);
    };
    auto test2 = [&] {
      walker.append(counter);
      walker.walk(true);
    };
    auto test3 = [&] { walker.append(counter).walk(true); };
    auto test4 = [&] { walker.append(intersection_counter).walk(false); };
    auto test5 = [&] { walker.append(intersection_counter).walk(true); };

    list<function<void()>> element_tests({test1, test2, test3});
    list<function<void()>> intersection_tests({test4, test5});

    for (const auto& test : element_tests) {
      count = 0;
      test();
      EXPECT_EQ(num_elements, count);
    }
    const auto faces_per_element = 2 * griddim; // only for cube grids
    for (const auto& test : intersection_tests) {
      intersection_count = 0;
      test();
      EXPECT_EQ(num_elements * faces_per_element, intersection_count);
    }
  }

  void check_apply_on()
  {
    const auto gv = grid_prv.grid().leafGridView();
    Walker<GridLayerType> walker(gv);

    size_t filter_count = 0, all_count = 0;
    auto boundaries = [=](const GridLayerType&, const IntersectionType& inter) { return inter.boundary(); };
    auto filter_counter = GenericIntersectionFunctor<GridLayerType>(
        do_nothing, [&](const IntersectionType&, const EntityType&, const EntityType&) { filter_count++; }, do_nothing);
    auto all_counter = GenericIntersectionFunctor<GridLayerType>(
        do_nothing, [&](const IntersectionType&, const EntityType&, const EntityType&) { all_count++; }, do_nothing);

    ApplyOn::GenericFilteredIntersections<GridLayerType> on_filter_boundaries{boundaries};
    ApplyOn::BoundaryIntersections<GridLayerType> on_all_boundaries{};
    walker.append(filter_counter, on_filter_boundaries);
    walker.append(all_counter, on_all_boundaries);
    walker.walk();
    EXPECT_EQ(filter_count, all_count);
  }

  void check_partitionsets()
  {
    const auto gv = grid_prv.grid().leafGridView();
    Walker<GridLayerType> walker(gv);

    size_t filter_count = 0, all_count = 0, inner_count = 0, inner_set_count = 0;
    auto filter_counter =
        GenericElementFunctor<GridLayerType>(do_nothing, [&](const auto&) { filter_count++; }, do_nothing);
    auto inner_filter_counter =
        GenericElementFunctor<GridLayerType>(do_nothing, [&](const auto&) { inner_set_count++; }, do_nothing);
    auto all_counter = GenericElementFunctor<GridLayerType>(do_nothing, [&](const auto&) { all_count++; }, do_nothing);
    auto inner_counter = GenericElementFunctor<GridLayerType>(
        do_nothing,
        [&](const auto& e) { inner_count += e.partitionType() == Dune::PartitionType::InteriorEntity; },
        do_nothing);

    ApplyOn::PartitionSetElements<GridLayerType, Dune::Partitions::Interior> on_interior_partitionset{};
    ApplyOn::PartitionSetElements<GridLayerType, Dune::Partitions::All> on_all_partitionset{};
    ApplyOn::AllElements<GridLayerType> on_all{};
    walker.append(filter_counter, on_all_partitionset);
    walker.append(inner_filter_counter, on_interior_partitionset);
    walker.append(all_counter, on_all);
    walker.append(inner_counter, on_all);
    walker.walk();
    EXPECT_EQ(filter_count, all_count);
    EXPECT_EQ(inner_set_count, inner_count);
  }

  void check_partitioning()
  {
    const auto gv = grid_prv.grid().leafGridView();
    Walker<GridLayerType> walker(gv);

    size_t all_count = 0, inner_count = 0;
    auto all_set_counter =
        GenericElementFunctor<GridLayerType>(do_nothing, [&](const auto&) { all_count++; }, do_nothing);
    auto inner_set_counter =
        GenericElementFunctor<GridLayerType>(do_nothing, [&](const auto&) { inner_count++; }, do_nothing);
    ApplyOn::PartitionSetElements<GridLayerType, Dune::Partitions::Interior> on_interior_partitionset{};
    ApplyOn::PartitionSetElements<GridLayerType, Dune::Partitions::All> on_all_partitionset{};
    walker.append(inner_set_counter, on_interior_partitionset);
    walker.append(all_set_counter, on_all_partitionset);
    walker.walk();

    Dune::XT::Grid::RangedPartitioning<GridLayerType, 0, Dune::Interior_Partition> interior_part(gv, 1);
    Dune::XT::Grid::RangedPartitioning<GridLayerType, 0, Dune::All_Partition> all_part(gv, 1);

    auto filter_inner = inner_count;

    ApplyOn::AllElements<GridLayerType> on_all_elements{};
    walker.append(all_set_counter, on_all_elements);
    walker.append(inner_set_counter, on_all_elements).walk(interior_part);
    EXPECT_EQ(inner_count, 2 * filter_inner);
    if (gv.grid().comm().size() > 1)
      EXPECT_LT(inner_count, all_count);
    else
      EXPECT_EQ(inner_count, all_count);
    walker.append(all_set_counter, on_all_elements);
    walker.append(inner_set_counter, on_all_elements).walk(all_part);
    EXPECT_EQ(inner_count, 3 * filter_inner);
    if (gv.grid().comm().size() > 1)
      EXPECT_LT(inner_count, all_count);
    else
      EXPECT_EQ(inner_count, all_count);
  }

  void check_boundaries()
  {
    const auto gv = grid_prv.grid().leafGridView();
    Walker<GridLayerType> walker(gv);

    std::atomic<size_t> filter_count{0};
    auto filter_counter = GenericIntersectionFunctor<GridLayerType>(
        do_nothing, [&](const IntersectionType&, const EntityType&, const EntityType&) { filter_count++; }, do_nothing);
    const auto info = make_alldirichlet_boundaryinfo(gv);
    BoundaryDetectorFunctor<GridLayerType> detector(*info, new DirichletBoundary());

    ApplyOn::BoundaryIntersections<GridLayerType> on_all_boundaries;
    walker.append(filter_counter, ApplyOn::BoundaryIntersections<GridLayerType>());
    walker.walk(false);
    walker.clear();
    walker.append(detector, on_all_boundaries);
    Walker<GridLayerType> walker_copy(walker);
    walker.walk(true);
    EXPECT_EQ(filter_count, detector.result());
    walker_copy.walk(true);
    EXPECT_EQ(2 * filter_count, detector.result());
  }

  void check_walker_to_walker()
  {
    const auto gv = grid_prv.grid().leafGridView();

    Walker<GridLayerType> inner_walker(gv);
    // This functor is restricted to some elements of the grid view.
    size_t num_elements_applied = 0;
    auto functor = GenericElementFunctor<GridLayerType>(
        do_nothing, [&](const auto& /*element*/) { ++num_elements_applied; }, do_nothing);
    inner_walker.append(functor,
                        ApplyOn::GenericFilteredElements<GridLayerType>([](const auto& grid_view, const auto& element) {
                          return grid_view.indexSet().index(element) < grid_view.indexSet().size(0) / 2;
                        }));
    inner_walker.walk(false, /*clear_functors=*/false); // We want to keep the functor.
    ASSERT_LT(num_elements_applied, gv.indexSet().size(0));
    auto num_half_elements = num_elements_applied;
    num_elements_applied = 0;

    // When we add this walker to another walker without a restricting filter ...
    Walker<GridLayerType> walker(gv);
    walker.append(inner_walker);
    walker.walk();
    // ... we also expect the functor of inner_walker to be applied only to some elements of the grid view, according to
    // its original filter.
    EXPECT_EQ(num_elements_applied, num_half_elements);
  }
};

TYPED_TEST_SUITE(GridWalkerTest, GridDims);
TYPED_TEST(GridWalkerTest, count)
{
  this->check_count();
}
TYPED_TEST(GridWalkerTest, apply_on)
{
  this->check_apply_on();
  this->check_partitionsets();
}
TYPED_TEST(GridWalkerTest, boundaries)
{
  this->check_boundaries();
  this->check_partitioning();
}
TYPED_TEST(GridWalkerTest, walker_to_walker)
{
  this->check_walker_to_walker();
}

GTEST_TEST(MinMaxCoordinateFunctor, works_for_negative_coordinates)
{
  using GridType = Dune::YaspGrid<2, Dune::EquidistantOffsetCoordinates<double, 2>>;
  const auto grid = make_cube_grid<GridType>(-3., -1., 4u);
  for (const bool use_tbb : {false, true}) {
    MinMaxCoordinateFunctor<typename GridType::LeafGridView> bounding_box;
    auto walker = make_walker(grid.leaf_view());
    walker.append(bounding_box);
    walker.walk(use_tbb);
    const auto result = bounding_box.result();
    for (size_t ii = 0; ii < 2; ++ii) {
      EXPECT_DOUBLE_EQ(-3., result.first[ii]);
      EXPECT_DOUBLE_EQ(-1., result.second[ii]);
    }
  }
}
