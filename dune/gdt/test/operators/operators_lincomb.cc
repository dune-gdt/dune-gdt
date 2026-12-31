// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   dune-gdt developers

#ifndef DUNE_XT_COMMON_TEST_MAIN_CATCH_EXCEPTIONS
#  define DUNE_XT_COMMON_TEST_MAIN_CATCH_EXCEPTIONS 1
#endif

#include <dune/xt/test/main.hxx> // <- this one has to come first (includes the config.h)!

#include <array>
#include <memory>
#include <type_traits>

#include <dune/xt/common/configuration.hh>
#include <dune/xt/common/string.hh>
#include <dune/xt/grid/grids.hh>
#include <dune/xt/grid/gridprovider/cube.hh>
#include <dune/xt/la/container/istl.hh>

#include <dune/gdt/exceptions.hh>
#include <dune/gdt/operators/lincomb.hh>
#include <dune/gdt/operators/matrix.hh>
#include <dune/gdt/spaces/h1/continuous-lagrange.hh>
#include <dune/gdt/tools/sparsity-pattern.hh>

using namespace Dune;
using namespace Dune::GDT;

using G = YASP_2D_EQUIDISTANT_OFFSET;
using GV = typename G::LeafGridView;
using M = XT::LA::IstlRowMajorSparseMatrix<double>;
using V = XT::LA::IstlDenseVector<double>;


// Shared fixture for the lincomb tests: a continuous-Lagrange space with two diagonal matrix operators A and B, plus a
// ramp source vector. The matrices must outlive the operators (and the operators the lincomb) that reference them, so
// everything is built as locals here and handed to the test body via a callback, keeping all addresses stable for its
// duration. Centralising the setup keeps it in a single place instead of being copy-pasted into every test.
template <class TestBody>
static void with_two_diagonal_operators(TestBody&& test_body)
{
  auto grid = XT::Grid::make_cube_grid<G>();
  auto grid_view = grid.leaf_view();
  const auto space = make_continuous_lagrange_space(grid_view, 1);
  const auto n = space.mapper().size();

  const auto pattern = make_element_sparsity_pattern(space);
  M matrix_a(n, n, pattern);
  M matrix_b(n, n, pattern);
  for (size_t ii = 0; ii < n; ++ii) {
    matrix_a.set_entry(ii, ii, 1. + double(ii % 3)); // a_ii in [1, 3]
    matrix_b.set_entry(ii, ii, 2. + double(ii % 2)); // b_ii in [2, 3]
  }
  auto op_a = make_matrix_operator(space, matrix_a);
  auto op_b = make_matrix_operator(space, matrix_b);

  V source(n, 0.);
  for (size_t ii = 0; ii < n; ++ii)
    source.set_entry(ii, 1. + double(ii));

  test_body(space, n, matrix_a, matrix_b, op_a, op_b, source);
}


GTEST_TEST(operators_lincomb, apply_and_jacobian_are_the_linear_combination)
{
  with_two_diagonal_operators([](const auto& space,
                                 const auto n,
                                 const auto& matrix_a,
                                 const auto& matrix_b,
                                 auto& op_a,
                                 auto& op_b,
                                 const auto& source) {
    const double a = 2.;
    const double b = 3.;

    auto lincomb = make_lincomb_operator(space);
    lincomb.add(op_a, a);
    lincomb.add(op_b, b);

    // the accessors report the two summands with their coefficients
    ASSERT_EQ(2u, lincomb.num_ops());
    EXPECT_DOUBLE_EQ(a, lincomb.coeff(0));
    EXPECT_DOUBLE_EQ(b, lincomb.coeff(1));

    // apply(v) == a * A.apply(v) + b * B.apply(v)
    const auto range = lincomb.apply(source);
    const auto range_a = op_a.apply(source);
    const auto range_b = op_b.apply(source);
    ASSERT_EQ(n, range.size());
    for (size_t ii = 0; ii < n; ++ii) {
      const double expected = a * range_a.get_entry(ii) + b * range_b.get_entry(ii);
      EXPECT_DOUBLE_EQ(expected, range.get_entry(ii));
    }

    // the jacobian is a * A + b * B (diagonal since both summands are diagonal)
    const auto jac = lincomb.jacobian(source);
    const auto& jac_matrix = jac.matrix();
    ASSERT_EQ(n, jac_matrix.rows());
    for (size_t ii = 0; ii < n; ++ii) {
      const double expected = a * matrix_a.get_entry(ii, ii) + b * matrix_b.get_entry(ii, ii);
      EXPECT_DOUBLE_EQ(expected, jac_matrix.get_entry(ii, ii));
    }
  });
}


GTEST_TEST(operators_lincomb, const_lincomb_on_a_single_space)
{
  with_two_diagonal_operators([](const auto& space,
                                 const auto n,
                                 const auto& /*matrix_a*/,
                                 const auto& /*matrix_b*/,
                                 const auto& op_a,
                                 const auto& op_b,
                                 const auto& source) {
    const auto check = [&](auto lincomb) {
      EXPECT_EQ(&space, &lincomb.source_space());
      EXPECT_EQ(&space, &lincomb.range_space());
      lincomb.add(op_a, 2.);
      lincomb.add(op_b, 3.);
      const auto range = lincomb.apply(source);
      const auto range_a = op_a.apply(source);
      const auto range_b = op_b.apply(source);
      ASSERT_EQ(n, range.size());
      for (size_t ii = 0; ii < n; ++ii)
        EXPECT_DOUBLE_EQ(2. * range_a.get_entry(ii) + 3. * range_b.get_entry(ii), range.get_entry(ii));
    };
    check(make_const_lincomb_operator(space));
    check(make_const_lincomb_operator<M>(space));
  });
}


GTEST_TEST(operators_lincomb, operator_algebra_scaling_and_sum)
{
  with_two_diagonal_operators([]([[maybe_unused]] const auto& space,
                                 const auto n,
                                 [[maybe_unused]] const auto& matrix_a,
                                 [[maybe_unused]] const auto& matrix_b,
                                 auto& op_a,
                                 auto& op_b,
                                 const auto& source) {
    // build (A + B) via operator+ and scale it in place by *= 2
    auto sum = op_a + op_b;
    sum *= 2.;
    ASSERT_EQ(2u, sum.num_ops());

    const auto range = sum.apply(source);
    const auto range_a = op_a.apply(source);
    const auto range_b = op_b.apply(source);
    for (size_t ii = 0; ii < n; ++ii) {
      const double expected = 2. * (range_a.get_entry(ii) + range_b.get_entry(ii));
      EXPECT_DOUBLE_EQ(expected, range.get_entry(ii));
    }
  });
}


// Creates 3 * (2 * A) + 7 * (5 * B), handing over the operators and the inner lincombs as smart and as raw pointers.
// The inner lincombs are gone after adding them, the operators they owned have to stay alive.
template <class MatrixOperatorType, class SpaceType>
static auto make_lincomb_of_owned_lincombs(const SpaceType& space, const M& matrix_a, const M& matrix_b)
{
  using LincombType = std::decay_t<decltype(make_lincomb_operator(space))>;
  const auto make_owning_op = [&](const M& matrix) {
    return std::make_unique<MatrixOperatorType>(space.grid_view(), space, space, std::make_unique<M>(matrix));
  };
  auto lincomb = make_lincomb_operator(space);
  auto inner_a = std::make_unique<LincombType>(make_lincomb_operator(space));
  inner_a->add(make_owning_op(matrix_a), 2.);
  lincomb.add(std::move(inner_a), 3.);
  auto inner_b = std::make_unique<LincombType>(make_lincomb_operator(space));
  inner_b->add(make_owning_op(matrix_b).release(), 5.);
  lincomb.add(inner_b.release(), 7.);
  return lincomb;
}


GTEST_TEST(operators_lincomb, takes_ownership_of_operators_and_lincombs)
{
  with_two_diagonal_operators([]<class MatrixOperatorType>(const auto& space,
                                                           const auto n,
                                                           const auto& matrix_a,
                                                           const auto& matrix_b,
                                                           MatrixOperatorType& op_a,
                                                           auto& op_b,
                                                           const auto& source) {
    auto lincomb = make_lincomb_of_owned_lincombs<MatrixOperatorType>(space, matrix_a, matrix_b);
    ASSERT_EQ(2u, lincomb.num_ops());

    lincomb.assemble();
    const auto range = lincomb.apply(source);
    const auto range_a = op_a.apply(source);
    const auto range_b = op_b.apply(source);
    for (size_t ii = 0; ii < n; ++ii)
      EXPECT_DOUBLE_EQ(6. * range_a.get_entry(ii) + 35. * range_b.get_entry(ii), range.get_entry(ii));
  });
}


template <class LincombType>
class DerivedLincombOperator : public LincombType
{
public:
  explicit DerivedLincombOperator(LincombType&& lincomb)
    : LincombType(std::move(lincomb))
  {
  }
}; // class DerivedLincombOperator


// Hands over inner lincombs of 2 * A + 3 * B as smart and as raw pointer, expects that these are decomposed.
template <class InnerType, class OuterType, class OperatorType>
static void check_adding_owned_derived_lincombs(OuterType outer, OperatorType& op_a, OperatorType& op_b)
{
  const auto make_inner = [&op_a, &op_b] {
    auto inner = std::make_unique<InnerType>(make_lincomb_operator(op_a.source_space()));
    inner->add(op_a, 2.);
    inner->add(op_b, 3.);
    return inner;
  };
  outer.add(make_inner(), 5.);
  outer.add(make_inner().release(), 7.);
  ASSERT_EQ(4u, outer.num_ops());
  const std::array<double, 4> expected_coeffs{10., 15., 14., 21.};
  for (size_t ii = 0; ii < 4; ++ii) {
    EXPECT_DOUBLE_EQ(expected_coeffs[ii], outer.coeff(ii));
    EXPECT_EQ(ii % 2 == 0 ? &op_a : &op_b, &outer.op(ii));
  }
} // ... check_adding_owned_derived_lincombs(...)


GTEST_TEST(operators_lincomb, decomposes_owned_derived_lincombs)
{
  with_two_diagonal_operators([](const auto& space,
                                 const auto /*n*/,
                                 const auto& /*matrix_a*/,
                                 const auto& /*matrix_b*/,
                                 auto& op_a,
                                 auto& op_b,
                                 const auto& /*source*/) {
    using LincombType = std::decay_t<decltype(make_lincomb_operator(space))>;
    check_adding_owned_derived_lincombs<LincombType>(
        make_const_lincomb_operator(space.grid_view(), space, space), op_a, op_b);
    check_adding_owned_derived_lincombs<DerivedLincombOperator<LincombType>>(
        make_const_lincomb_operator(space.grid_view(), space, space), op_a, op_b);
    check_adding_owned_derived_lincombs<DerivedLincombOperator<LincombType>>(make_lincomb_operator(space), op_a, op_b);
  });
}


// Owns its summand as a member, the base class only references it.
template <class LincombType, class MatrixOperatorType>
class MemberOwningLincombOperator : public LincombType
{
public:
  MemberOwningLincombOperator(LincombType&& lincomb, std::unique_ptr<MatrixOperatorType> op, bool& destroyed)
    : LincombType(std::move(lincomb))
    , op_(std::move(op))
    , destroyed_(destroyed)
  {
    this->add(*op_, 2.);
  }

  ~MemberOwningLincombOperator() override
  {
    destroyed_ = true;
  }

private:
  const std::unique_ptr<MatrixOperatorType> op_;
  bool& destroyed_;
}; // class MemberOwningLincombOperator


GTEST_TEST(operators_lincomb, keeps_owned_lincombs_alive)
{
  with_two_diagonal_operators([]<class MatrixOperatorType>(const auto& space,
                                                           const auto n,
                                                           const auto& matrix_a,
                                                           const auto& /*matrix_b*/,
                                                           MatrixOperatorType& op_a,
                                                           auto& /*op_b*/,
                                                           const auto& source) {
    using LincombType = std::decay_t<decltype(make_lincomb_operator(space))>;
    using OwningType = MemberOwningLincombOperator<LincombType, MatrixOperatorType>;
    const auto check = [&space, &n, &matrix_a, &op_a, &source](auto outer, auto outermost) {
      bool destroyed = false;
      {
        auto owned_op =
            std::make_unique<MatrixOperatorType>(space.grid_view(), space, space, std::make_unique<M>(matrix_a));
        outer.add(std::make_unique<OwningType>(make_lincomb_operator(space), std::move(owned_op), destroyed), 3.);
        EXPECT_FALSE(destroyed);
        // decomposing outer has to share the ownership
        outermost.add(std::make_unique<decltype(outer)>(std::move(outer)), 5.);
        EXPECT_FALSE(destroyed);
        const auto range = outermost.apply(source);
        const auto range_a = op_a.apply(source);
        for (size_t ii = 0; ii < n; ++ii)
          EXPECT_DOUBLE_EQ(30. * range_a.get_entry(ii), range.get_entry(ii));
        [[maybe_unused]] const auto released = std::move(outermost);
      }
      EXPECT_TRUE(destroyed);
    };
    check(make_lincomb_operator(space), make_lincomb_operator(space));
    check(make_const_lincomb_operator(space.grid_view(), space, space),
          make_const_lincomb_operator(space.grid_view(), space, space));
  });
}


GTEST_TEST(operators_lincomb, accepts_named_pointers_to_derived_operators)
{
  with_two_diagonal_operators([]<class MatrixOperatorType>(const auto& space,
                                                           const auto /*n*/,
                                                           const auto& matrix_a,
                                                           const auto& /*matrix_b*/,
                                                           MatrixOperatorType& /*op_a*/,
                                                           auto& /*op_b*/,
                                                           const auto& /*source*/) {
    const auto check = [&space, &matrix_a](auto lincomb) {
      MatrixOperatorType* op =
          std::make_unique<MatrixOperatorType>(space.grid_view(), space, space, std::make_unique<M>(matrix_a))
              .release();
      lincomb.add(op, 2.);
      ASSERT_EQ(1u, lincomb.num_ops());
      EXPECT_EQ(op, &lincomb.op(0));
    };
    check(make_lincomb_operator(space));
    check(make_const_lincomb_operator(space.grid_view(), space, space));
  });
}


GTEST_TEST(operators_lincomb, jacobian_with_structured_per_summand_opts)
{
  with_two_diagonal_operators([](const auto& space,
                                 const auto n,
                                 const auto& matrix_a,
                                 const auto& matrix_b,
                                 auto& op_a,
                                 auto& op_b,
                                 const auto& source) {
    const double a = 2.;
    const double b = 3.;
    auto lincomb = make_lincomb_operator(space);
    lincomb.add(op_a, a);
    lincomb.add(op_b, b);

    // The plain jacobian(source) forwards the operator's default jacobian_options(): those carry no "op.<i>.opts"
    // subtree, so inside LincombOperator::jacobian the two has_sub(...) checks are false and op_opts stays empty (the
    // if (op_opts.empty()) branch is taken).
    const auto jac_default = lincomb.jacobian(source);

    // Passing structured per-summand opts flips all three: each "op.<i>.opts"/"back_op.<i>.opts" subtree makes the
    // has_sub(...) checks true, and op_opts is then non-empty. The per-summand type is "matrix" (the summands are
    // matrix operators), so both routes assemble the same linear combination.
    XT::Common::Configuration opts;
    opts["type"] = "lincomb";
    for (size_t ii = 0; ii < lincomb.num_ops(); ++ii) {
      const auto op_prefix = "op." + XT::Common::to_string(ii);
      const auto back_op_prefix = "back_op." + XT::Common::to_string(ii);
      opts[op_prefix + ".type"] = "matrix";
      opts[op_prefix + ".opts.type"] = "matrix";
      opts[back_op_prefix + ".type"] = "matrix";
      opts[back_op_prefix + ".opts.type"] = "matrix";
    }
    const auto jac_structured = lincomb.jacobian(source, opts);

    const auto& m_default = jac_default.matrix();
    const auto& m_structured = jac_structured.matrix();
    ASSERT_EQ(n, m_default.rows());
    ASSERT_EQ(m_default.rows(), m_structured.rows());
    for (size_t ii = 0; ii < n; ++ii) {
      const double expected = a * matrix_a.get_entry(ii, ii) + b * matrix_b.get_entry(ii, ii);
      EXPECT_DOUBLE_EQ(expected, m_default.get_entry(ii, ii));
      EXPECT_DOUBLE_EQ(expected, m_structured.get_entry(ii, ii));
    }
  });
}


GTEST_TEST(operators_lincomb, structured_per_summand_opts_are_forwarded_to_the_summand)
{
  with_two_diagonal_operators([](const auto& space,
                                 [[maybe_unused]] const auto n,
                                 [[maybe_unused]] const auto& matrix_a,
                                 [[maybe_unused]] const auto& matrix_b,
                                 auto& op_a,
                                 [[maybe_unused]] auto& op_b,
                                 const auto& source) {
    auto lincomb = make_lincomb_operator(space);
    lincomb.add(op_a, 1.);

    // The "op.0.opts" subtree makes the has_sub(...) check fire, so op_opts is taken from "op.0" and forwarded to the
    // summand. Its type is bogus, which the matrix operator's own jacobian-option validation must reject -- proving the
    // per-summand opts are actually passed through rather than silently ignored. back_op.0 mirrors op.0 to keep the
    // conflict guard from firing first (the lincomb has a single summand, so op.0 and back_op.0 coincide).
    XT::Common::Configuration bad_opts;
    bad_opts["type"] = "lincomb";
    bad_opts["op.0.type"] = "not_a_valid_matrix_jacobian_type";
    bad_opts["op.0.opts.type"] = "matrix";
    bad_opts["back_op.0.type"] = "not_a_valid_matrix_jacobian_type";
    bad_opts["back_op.0.opts.type"] = "matrix";
    EXPECT_THROW(lincomb.jacobian(source, bad_opts), Exceptions::operator_error);
  });
}
