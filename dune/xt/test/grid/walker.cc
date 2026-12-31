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

#include <array>
#include <memory>
#include <stdexcept>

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

// Functor which cannot be copied, to check what happens to the original if Walker::append throws.
template <class FunctorInterface>
class ThrowOnCopyFunctor : public FunctorInterface
{
public:
  explicit ThrowOnCopyFunctor(size_t& num_destructions)
    : num_destructions_(num_destructions)
  {
  }

  ~ThrowOnCopyFunctor() override
  {
    ++num_destructions_;
  }

  std::unique_ptr<FunctorInterface> copy() override
  {
    throw std::runtime_error("copy() failed");
  }

private:
  size_t& num_destructions_;
}; // class ThrowOnCopyFunctor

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
    BoundaryDetectorFunctor<GridLayerType> detector(*info, std::make_unique<DirichletBoundary>());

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

  // Each functor given by functions is counted together with the filter it was appended with.
  void check_append_functions()
  {
    const auto gv = grid_prv.grid().leafGridView();
    const size_t num_elements = gv.indexSet().size(0);
    const auto first_only = [](const auto& grid_view, const EntityType& element) {
      return grid_view.indexSet().index(element) == 0;
    };
    const auto on_boundary = [](const auto& /*grid_view*/, const IntersectionType& intersection) {
      return intersection.boundary();
    };
    size_t num_boundary_intersections = 0;
    for (auto&& element : elements(gv))
      for (auto&& intersection : intersections(gv, element))
        num_boundary_intersections += intersection.boundary() ? 1 : 0;

    size_t num_prepared = 0;
    size_t num_finalized = 0;
    const auto prepare = [&num_prepared] { ++num_prepared; };
    const auto finalize = [&num_finalized] { ++num_finalized; };
    std::array<size_t, 4> element_counts{};
    std::array<size_t, 4> intersection_counts{};
    const auto count_element = [&element_counts](const size_t ii) {
      return [&element_counts, ii](const EntityType& /*element*/) { ++element_counts[ii]; };
    };
    const auto count_intersection = [&intersection_counts](const size_t ii) {
      return [&intersection_counts, ii](const IntersectionType& /*intersection*/,
                                        const EntityType& /*inside*/,
                                        const EntityType& /*outside*/) { ++intersection_counts[ii]; };
    };
    const ApplyOn::NoElements<GridLayerType> no_elements;
    const ApplyOn::BoundaryIntersections<GridLayerType> boundary_intersections;

    Walker<GridLayerType> walker(gv);
    walker.append(prepare, count_element(0), finalize, no_elements);
    walker.append(prepare, count_element(1), finalize, first_only);
    walker.append(prepare, count_intersection(0), finalize, boundary_intersections);
    walker.append(prepare, count_intersection(1), finalize, on_boundary);
    walker.append(prepare,
                  count_element(2),
                  count_intersection(2),
                  finalize,
                  ApplyOn::AllElements<GridLayerType>(),
                  boundary_intersections);
    walker.append(prepare, count_element(3), count_intersection(3), finalize, first_only, on_boundary);
    walker.walk();

    EXPECT_EQ((std::array<size_t, 4>{0, 1, num_elements, 1}), element_counts);
    const auto nbi = num_boundary_intersections;
    EXPECT_EQ((std::array<size_t, 4>{nbi, nbi, nbi, nbi}), intersection_counts);
    EXPECT_EQ(6, num_prepared);
    EXPECT_EQ(6, num_finalized);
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

  // The overloads of append which take a pointer own the functor, also if they throw.
  template <class FunctorInterface, class... Filters>
  void check_append_deletes_functor_on_throw(const Filters&... filters)
  {
    Walker<GridLayerType> walker(grid_prv.grid().leafGridView());
    size_t num_destructions = 0;
    EXPECT_THROW(walker.append(new ThrowOnCopyFunctor<FunctorInterface>(num_destructions), filters...),
                 std::runtime_error);
    EXPECT_EQ(1, num_destructions);
  }

  void check_append_throws()
  {
    const function<bool(const GridLayerType&, const EntityType&)> element_filter = [](const auto&, const auto&) {
      return true;
    };
    const function<bool(const GridLayerType&, const IntersectionType&)> intersection_filter =
        [](const auto&, const auto&) { return true; };
    check_append_deletes_functor_on_throw<ElementFunctor<GridLayerType>>();
    check_append_deletes_functor_on_throw<ElementFunctor<GridLayerType>>(element_filter);
    check_append_deletes_functor_on_throw<IntersectionFunctor<GridLayerType>>();
    check_append_deletes_functor_on_throw<IntersectionFunctor<GridLayerType>>(intersection_filter);
    check_append_deletes_functor_on_throw<ElementAndIntersectionFunctor<GridLayerType>>();
    check_append_deletes_functor_on_throw<ElementAndIntersectionFunctor<GridLayerType>>(element_filter,
                                                                                        intersection_filter);
  }

  void check_append_to_itself()
  {
    // A walker which is appended to itself must not be deleted, it is still in use (and owned by walker here).
    const auto gv = grid_prv.grid().leafGridView();
    const auto walker = std::make_unique<Walker<GridLayerType>>(gv);
    EXPECT_THROW(walker->append(static_cast<ElementAndIntersectionFunctor<GridLayerType>*>(walker.get())),
                 Dune::XT::Common::Exceptions::you_are_using_this_wrong);
    size_t num_elements_applied = 0;
    auto functor = GenericElementFunctor<GridLayerType>(
        do_nothing, [&](const auto& /*element*/) { ++num_elements_applied; }, do_nothing);
    walker->append(functor);
    walker->walk();
    EXPECT_EQ(gv.size(0), num_elements_applied);
  }

  // Appends an element and an intersection lambda with the given filters and checks how often each of them is applied.
  template <class... Filters>
  void
  check_append_lambdas(const size_t expected_elements, const size_t expected_intersections, const Filters&... filters)
  {
    Walker<GridLayerType> walker(grid_prv.grid().leafGridView());
    size_t num_elements = 0;
    size_t num_intersections = 0;
    walker.append(
        do_nothing,
        [&num_elements](const EntityType&) { ++num_elements; },
        [&num_intersections](const IntersectionType&, const EntityType&, const EntityType&) { ++num_intersections; },
        do_nothing,
        filters...);
    walker.walk();
    EXPECT_EQ(expected_elements, num_elements);
    EXPECT_EQ(expected_intersections, num_intersections);
  }

  void check_append_element_and_intersection_lambdas()
  {
    const auto gv = grid_prv.grid().leafGridView();
    const size_t num_elements = gv.size(0);
    const size_t num_intersections = 2 * griddim * num_elements; // only for cube grids
    const size_t num_boundary_intersections = num_intersections / level;
    const function<bool(const GridLayerType&, const EntityType&)> is_first_element =
        [](const auto& grid_view, const auto& element) { return grid_view.indexSet().index(element) == 0; };
    const function<bool(const GridLayerType&, const IntersectionType&)> is_on_boundary =
        [](const auto&, const auto& intersection) { return intersection.boundary(); };
    const ApplyOn::GenericFilteredElements<GridLayerType> on_first_element(is_first_element);
    const ApplyOn::BoundaryIntersections<GridLayerType> on_boundary;
    check_append_lambdas(num_elements, num_intersections);
    check_append_lambdas(1, num_intersections, on_first_element);
    check_append_lambdas(1, num_boundary_intersections, on_first_element, on_boundary);
    check_append_lambdas(1, num_boundary_intersections, is_first_element, is_on_boundary);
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
TYPED_TEST(GridWalkerTest, append_functions)
{
  this->check_append_functions();
}
TYPED_TEST(GridWalkerTest, walker_to_walker)
{
  this->check_walker_to_walker();
}
TYPED_TEST(GridWalkerTest, append_throws)
{
  this->check_append_throws();
}
TYPED_TEST(GridWalkerTest, append_to_itself)
{
  this->check_append_to_itself();
}
TYPED_TEST(GridWalkerTest, append_element_and_intersection_lambdas)
{
  this->check_append_element_and_intersection_lambdas();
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
