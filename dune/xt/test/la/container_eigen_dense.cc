// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze (2026)

#include <dune/xt/test/main.hxx> // <- has to come first, includes the config.h!

#include <array>
#include <memory>

#include <dune/xt/la/container/eigen/dense.hh>

using VectorType = Dune::XT::LA::EigenMappedDenseVector<double>;


GTEST_TEST(EigenMappedDenseVector, copy_owns_its_memory)
{
  auto original = std::make_unique<VectorType>(3, 2.);
  const VectorType copy(*original);
  original.reset();
  for (size_t ii = 0; ii < 3; ++ii)
    EXPECT_DOUBLE_EQ(2., copy.get_entry(ii));
}

GTEST_TEST(EigenMappedDenseVector, wraps_existing_array_without_taking_ownership)
{
  std::array<double, 3> data{1., 2., 3.};
  {
    VectorType vector(data.data(), data.size());
    vector.set_entry(1, 5.);
  }
  EXPECT_DOUBLE_EQ(5., data[1]);
}

// the memory referred to by the right hand side must not be released before it is copied
GTEST_TEST(EigenMappedDenseVector, assign_map_to_own_memory)
{
  VectorType vector({1., 2., 3.});
  const VectorType::BackendType map(vector.backend().data(), 3);
  vector = map;
  for (size_t ii = 0; ii < 3; ++ii)
    EXPECT_DOUBLE_EQ(ii + 1., vector.get_entry(ii));
}
