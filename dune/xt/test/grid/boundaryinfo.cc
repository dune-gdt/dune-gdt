// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze (2026)

#include <dune/xt/test/main.hxx>

#include <memory>
#include <string>
#include <type_traits>
#include <utility>

#include <dune/grid/common/rangegenerators.hh>

#include <dune/xt/grid/boundaryinfo.hh>
#include <dune/xt/grid/grids.hh>
#include <dune/xt/grid/gridprovider/cube.hh>
#include <dune/xt/grid/type_traits.hh>

using namespace Dune::XT;
using namespace Dune::XT::Grid;

template <class T>
struct BoundaryInfoTest : public ::testing::Test
{
  static constexpr size_t d = T::value;
  using GridType = Dune::YaspGrid<d, Dune::EquidistantOffsetCoordinates<double, d>>;
  using GridViewType = typename GridType::LeafGridView;
  using IntersectionType = extract_intersection_t<GridViewType>;

  const GridProvider<GridType> grid_prv;

  BoundaryInfoTest()
    : grid_prv(make_cube_grid<GridType>(0., 1., 2))
  {
  }

  // For every boundary info, boundary intersections must be classified as the expected boundary type while inner
  // intersections must be classified as no_boundary.
  template <class BoundaryInfoType, class BoundaryType>
  void check_classification(const BoundaryInfoType& info, const BoundaryType& expected_boundary_type)
  {
    const auto gv = grid_prv.grid().leafGridView();
    size_t num_boundary = 0;
    for (auto&& element : Dune::elements(gv)) {
      for (auto&& intersection : Dune::intersections(gv, element)) {
        if (intersection.boundary() && !intersection.neighbor()) {
          EXPECT_EQ(info.type(intersection), expected_boundary_type);
          ++num_boundary;
        } else if (intersection.neighbor()) {
          EXPECT_EQ(info.type(intersection), no_boundary);
        }
      }
    }
    EXPECT_GT(num_boundary, 0);
  }

  void check_alldirichlet()
  {
    const auto info = make_alldirichlet_boundaryinfo(grid_prv.grid().leafGridView());
    check_classification(*info, dirichlet_boundary);
  }

  void check_allneumann()
  {
    const auto info = make_allneumann_boundaryinfo<IntersectionType>();
    check_classification(*info, neumann_boundary);
  }

  void check_allreflecting()
  {
    const auto info = make_allreflecting_boundaryinfo<IntersectionType>();
    check_classification(*info, reflecting_boundary);
  }

  // The default normal-based configuration maps every axis-aligned normal to a Dirichlet boundary, so for an
  // axis-aligned cube grid all boundary intersections must be classified as Dirichlet.
  void check_normalbased()
  {
    const auto info = make_normalbased_boundaryinfo<IntersectionType>(normalbased_boundaryinfo_default_config<d>());
    check_classification(*info, dirichlet_boundary);
    // exercise the textual representation
    EXPECT_FALSE(info->str().empty());
  }

  // Registered normals do not need to have length 1.
  void check_normalbased_with_scaled_normals()
  {
    NormalBasedBoundaryInfo<IntersectionType> info;
    using WorldType = typename NormalBasedBoundaryInfo<IntersectionType>::WorldType;
    for (size_t ii = 0; ii < d; ++ii) {
      WorldType normal(0.);
      normal[ii] = 2.;
      info.register_new_normal(normal, std::make_unique<DirichletBoundary>());
      // the same direction must not be registered twice, no matter the length
      EXPECT_THROW(info.register_new_normal(normal, std::make_unique<NeumannBoundary>()), Dune::InvalidStateException);
      normal[ii] = 1.;
      EXPECT_THROW(info.register_new_normal(normal, std::make_unique<NeumannBoundary>()), Dune::InvalidStateException);
      normal[ii] = -0.5;
      info.register_new_normal(normal, std::make_unique<DirichletBoundary>());
    }
    check_classification(info, dirichlet_boundary);
  }
};

using GridDims = ::testing::Types<::Int<1>, ::Int<2>, ::Int<3>>;
TYPED_TEST_SUITE(BoundaryInfoTest, GridDims);

TYPED_TEST(BoundaryInfoTest, alldirichlet)
{
  this->check_alldirichlet();
}
TYPED_TEST(BoundaryInfoTest, allneumann)
{
  this->check_allneumann();
}
TYPED_TEST(BoundaryInfoTest, allreflecting)
{
  this->check_allreflecting();
}
TYPED_TEST(BoundaryInfoTest, normalbased)
{
  this->check_normalbased();
}
TYPED_TEST(BoundaryInfoTest, normalbased_with_scaled_normals)
{
  this->check_normalbased_with_scaled_normals();
}


GTEST_TEST(BoundaryTypes, make_and_compare)
{
  for (const auto& id : {NoBoundary().id(),
                         UnknownBoundary().id(),
                         DirichletBoundary().id(),
                         NeumannBoundary().id(),
                         RobinBoundary().id(),
                         ReflectingBoundary().id(),
                         AbsorbingBoundary().id(),
                         InflowBoundary().id(),
                         OutflowBoundary().id(),
                         InflowOutflowBoundary().id(),
                         ImpermeableBoundary().id()}) {
    const auto created = make_boundary_type(id);
    EXPECT_EQ(created->id(), id);
    // a copy compares equal to its original ...
    const auto copied = created->copy();
    EXPECT_EQ(*created, *copied);
    EXPECT_FALSE(*created != *copied);
  }
  // ... while distinct types compare unequal
  EXPECT_NE(DirichletBoundary(), NeumannBoundary());
  EXPECT_THROW(make_boundary_type("not_a_valid_boundary_type"), Exceptions::boundary_type_error);
}

// The boundary types are usable in constant expressions, despite the virtual destructor.
static_assert(std::has_virtual_destructor_v<BoundaryType>);
static_assert([] {
  constexpr DirichletBoundary original{};
  DirichletBoundary copied(original);
  copied = original;
  [[maybe_unused]] const DirichletBoundary moved(std::move(copied));
  return true;
}());

class DestructionCountingBoundary : public BoundaryType
{
public:
  explicit DestructionCountingBoundary(size_t& num_destructions)
    : num_destructions_(num_destructions)
  {
  }

  ~DestructionCountingBoundary() override
  {
    ++num_destructions_;
  }

  std::string id() const final
  {
    return "destruction_counting_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<DestructionCountingBoundary>(num_destructions_);
  }

private:
  size_t& num_destructions_;
}; // class DestructionCountingBoundary

GTEST_TEST(BoundaryTypes, destroys_derived_type_through_base)
{
  size_t num_destructions = 0;
  std::unique_ptr<BoundaryType> boundary_type = std::make_unique<DestructionCountingBoundary>(num_destructions);
  auto copied = boundary_type->copy();
  boundary_type.reset();
  EXPECT_EQ(1, num_destructions);
  copied.reset();
  EXPECT_EQ(2, num_destructions);
}

GTEST_TEST(NormalBasedBoundaryInfo, takes_ownership_of_boundary_types)
{
  using I = extract_intersection_t<typename YASP_2D_EQUIDISTANT_OFFSET::LeafGridView>;
  size_t num_destructions = 0;
  const auto make_type = [&num_destructions] {
    return std::make_unique<DestructionCountingBoundary>(num_destructions);
  };
  {
    NormalBasedBoundaryInfo<I> info(1e-10, make_type());
    info.register_new_normal({1., 0.}, make_type());
    info.register_new_normal({0., 1.}, make_type().release());
    EXPECT_EQ(0, num_destructions);
    // rejected ones are released immediately
    EXPECT_THROW(info.register_new_normal({1., 0.}, make_type()), Dune::InvalidStateException);
    EXPECT_THROW(info.register_new_normal({0., 0.}, make_type().release()), Dune::InvalidStateException);
    EXPECT_EQ(2, num_destructions);
  }
  EXPECT_EQ(5, num_destructions);
  {
    const NormalBasedBoundaryInfo<I> info(1e-10, make_type().release());
    EXPECT_EQ(5, num_destructions);
  }
  EXPECT_EQ(6, num_destructions);
}
