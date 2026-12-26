// This file is part of the dune-gdt project:
//   https://github.com/dune-gdt/dune-gdt
// Copyright 2010-2026 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze    (2026)

#include <dune/xt/test/main.hxx> // <- this one has to come first (includes the config.h)!

#include <cmath>
#include <vector>

#include <dune/xt/common/parameter.hh>
#include <dune/xt/grid/grids.hh>
#include <dune/xt/grid/gridprovider/cube.hh>
#include <dune/xt/la/container/common/vector/dense.hh>

#include <dune/gdt/discretefunction/default.hh>
#include <dune/gdt/operators/identity.hh>
#include <dune/gdt/spaces/l2/finite-volume.hh>
#include <dune/gdt/tools/timestepper/adaptive-rungekutta.hh>

using namespace Dune;
using namespace Dune::GDT;

using G = YASP_1D_EQUIDISTANT_OFFSET;
using GV = typename G::LeafGridView;
using OperatorType = IdentityOperator<GV>;
using V = typename OperatorType::VectorType;
using DF = DiscreteFunction<V, GV>;


/// Solves u' = -u, u(0) = 1 (via the identity operator L(u) = u and the scalar factor r = -1) up to T = 1 and
/// compares against the exact solution exp(-1). Aside from the accuracy check, this instantiates
/// AdaptiveRungeKuttaTimeStepper at all, which used to fail to compile (its solve() override did not match any
/// virtual base method and it stored DiscreteFunctions by value, whose copy constructor is deleted).
struct AdaptiveRungeKuttaTimeStepperTest : public ::testing::Test
{
  void SetUp() override
  {
    grid_provider_ = std::make_unique<XT::Grid::GridProvider<G>>(XT::Grid::make_cube_grid<G>(0., 1., 4u));
    space_ = std::make_unique<FiniteVolumeSpace<GV>>(grid_provider_->leaf_view());
    op_ = std::make_unique<OperatorType>(*space_);
  }

  template <TimeStepperMethods method, class... Args>
  void check_solves_exponential_decay(Args&&... args)
  {
    DF initial_values(*space_);
    for (size_t ii = 0; ii < space_->mapper().size(); ++ii)
      initial_values.dofs().vector()[ii] = 1.; // u(0) = 1
    AdaptiveRungeKuttaTimeStepper<OperatorType, DF, method> stepper(
        *op_, initial_values, /*r=*/-1., /*t_0=*/0., /*tol=*/1e-8, 0.2, 5, std::forward<Args>(args)...);
    stepper.solve(/*t_end=*/1., /*initial_dt=*/0.1, /*num_save_steps=*/size_t(-1), /*num_output_steps=*/0);
    EXPECT_NEAR(stepper.current_time(), 1., 1e-10);
    for (size_t ii = 0; ii < space_->mapper().size(); ++ii)
      EXPECT_NEAR(stepper.current_solution().dofs().vector()[ii], std::exp(-1.), 1e-5);
  }

  double solve_exponential_decay(const double initial_dt, const double tol)
  {
    DF initial_values(*space_);
    for (size_t ii = 0; ii < space_->mapper().size(); ++ii)
      initial_values.dofs().vector()[ii] = 1.; // u(0) = 1
    AdaptiveRungeKuttaTimeStepper<OperatorType, DF> stepper(*op_, initial_values, /*r=*/-1., /*t_0=*/0., tol);
    stepper.solve(/*t_end=*/1., initial_dt, /*num_save_steps=*/size_t(-1), /*num_output_steps=*/0);
    return stepper.current_solution().dofs().vector()[0];
  }

  std::unique_ptr<XT::Grid::GridProvider<G>> grid_provider_;
  std::unique_ptr<FiniteVolumeSpace<GV>> space_;
  std::unique_ptr<OperatorType> op_;
}; // struct AdaptiveRungeKuttaTimeStepperTest


TEST_F(AdaptiveRungeKuttaTimeStepperTest, dormand_prince)
{
  check_solves_exponential_decay<TimeStepperMethods::dormand_prince>();
}

TEST_F(AdaptiveRungeKuttaTimeStepperTest, bogacki_shampine)
{
  check_solves_exponential_decay<TimeStepperMethods::bogacki_shampine>();
}

TEST_F(AdaptiveRungeKuttaTimeStepperTest, non_fsal_user_provided_tableau)
{
  // Fehlberg 4(5): c_last = 1/2 != 1 and the last row of A differs from b_1, so the first-same-as-last reuse of the
  // previous step's last stage is invalid for this method and must not be applied by the time stepper
  using M = Dune::DynamicMatrix<double>;
  using X = Dune::DynamicVector<double>;
  const M A{{0., 0., 0., 0., 0., 0.},
            {1. / 4., 0., 0., 0., 0., 0.},
            {3. / 32., 9. / 32., 0., 0., 0., 0.},
            {1932. / 2197., -7200. / 2197., 7296. / 2197., 0., 0., 0.},
            {439. / 216., -8., 3680. / 513., -845. / 4104., 0., 0.},
            {-8. / 27., 2., -3544. / 2565., 1859. / 4104., -11. / 40., 0.}};
  const X b_1{16. / 135., 0., 6656. / 12825., 28561. / 56430., -9. / 50., 2. / 55.};
  const X b_2{25. / 216., 0., 1408. / 2565., 2197. / 4104., -1. / 5., 0.};
  const X c{0., 1. / 4., 3. / 8., 12. / 13., 1., 1. / 2.};
  check_solves_exponential_decay<TimeStepperMethods::adaptive_rungekutta_other>(A, b_1, b_2, c);
}

TEST_F(AdaptiveRungeKuttaTimeStepperTest, solves_exponential_decay)
{
  const double exact = std::exp(-1.);
  EXPECT_NEAR(solve_exponential_decay(/*initial_dt=*/1e-2, /*tol=*/1e-6), exact, 1e-4);
}

/// A too large initial dt forces the error estimator to reject and repeat steps, exercising the rollback of the
/// current solution to the previous time step.
TEST_F(AdaptiveRungeKuttaTimeStepperTest, recovers_from_rejected_steps)
{
  const double exact = std::exp(-1.);
  EXPECT_NEAR(solve_exponential_decay(/*initial_dt=*/10., /*tol=*/1e-6), exact, 1e-4);
}


/// L(u, t, dt) = (1 + t + dt_factor * dt) * u, counts how often it is applied. Announces its dependency on dt.
template <class VectorType>
struct CountingOperator
{
  explicit CountingOperator(const double dt_factor = 0.)
    : dt_factor_(dt_factor)
    , parameter_type_(dt_factor == 0. ? XT::Common::ParameterType("t", 1)
                                      : XT::Common::ParameterType({{"t", 1}, {"dt", 1}}))
  {
  }

  const XT::Common::ParameterType& parameter_type() const
  {
    return parameter_type_;
  }

  void apply(const VectorType& source, VectorType& range, const XT::Common::Parameter& param) const
  {
    ++num_applications_;
    range = source;
    range *= 1. + param.get("t")[0] + dt_factor_ * param.get("dt")[0];
  }

  void make_dependent_on_dt()
  {
    dt_factor_ = 1.;
    parameter_type_ = XT::Common::ParameterType({{"t", 1}, {"dt", 1}});
  }

  size_t num_applications() const
  {
    return num_applications_;
  }

private:
  mutable size_t num_applications_{0};
  double dt_factor_;
  XT::Common::ParameterType parameter_type_;
}; // struct CountingOperator

/// Takes a single step starting from the given state, without any history.
template <class Op>
double
single_step(const FiniteVolumeSpace<GV>& space, const Op& op, const double u_0, const double t_0, const double dt)
{
  DF u(space);
  u.dofs().vector() = u_0;
  AdaptiveRungeKuttaTimeStepper<Op, DF> stepper(op, u, /*r=*/-1., t_0, /*tol=*/1e-2);
  stepper.step(dt, dt);
  return u.dofs().vector()[0];
}

TEST_F(AdaptiveRungeKuttaTimeStepperTest, rejected_steps_keep_writing_to_the_buffer_of_the_caller)
{
  using ExternalVectorType = XT::LA::CommonDenseVector<double>;
  std::vector<double> buffer(space_->mapper().size(), 1.);
  ExternalVectorType external_vector(buffer.size(), buffer.data(), 1, true);
  DiscreteFunction<ExternalVectorType, GV> u(*space_, external_vector);
  const CountingOperator<ExternalVectorType> op;
  AdaptiveRungeKuttaTimeStepper<CountingOperator<ExternalVectorType>, DiscreteFunction<ExternalVectorType, GV>> stepper(
      op, u, /*r=*/-1., /*t_0=*/0., /*tol=*/1e-6);
  stepper.step(/*dt=*/10., /*max_dt=*/10.);
  ASSERT_LT(stepper.current_time(), 10.) << "no step was rejected, this test does not check anything!";
  EXPECT_EQ(buffer.data(), u.dofs().vector().data());
  const double t = stepper.current_time();
  for (const auto& value : buffer)
    EXPECT_NEAR(std::exp(-t - 0.5 * t * t), value, 1e-5);
}

TEST_F(AdaptiveRungeKuttaTimeStepperTest, last_stage_is_reused_if_nothing_changed)
{
  const CountingOperator<V> op;
  DF u(*space_);
  u.dofs().vector() = 1.;
  AdaptiveRungeKuttaTimeStepper<CountingOperator<V>, DF> stepper(op, u, /*r=*/-1., /*t_0=*/0., /*tol=*/1e-2);
  stepper.step(0.1, 0.1);
  EXPECT_EQ(7u, op.num_applications());
  const double u_1 = u.dofs().vector()[0];
  stepper.step(0.2, 0.2);
  EXPECT_EQ(7u + 6u, op.num_applications());
  EXPECT_DOUBLE_EQ(single_step(*space_, op, u_1, 0.1, 0.2), u.dofs().vector()[0]);
}

TEST_F(AdaptiveRungeKuttaTimeStepperTest, last_stage_is_not_reused_if_solution_changed)
{
  const CountingOperator<V> op;
  DF u(*space_);
  u.dofs().vector() = 1.;
  AdaptiveRungeKuttaTimeStepper<CountingOperator<V>, DF> stepper(op, u, /*r=*/-1., /*t_0=*/0., /*tol=*/1e-2);
  stepper.step(0.1, 0.1);
  stepper.current_solution().dofs().vector() = 1.1;
  stepper.step(0.1, 0.1);
  EXPECT_DOUBLE_EQ(single_step(*space_, op, 1.1, 0.1, 0.1), u.dofs().vector()[0]);
}

TEST_F(AdaptiveRungeKuttaTimeStepperTest, last_stage_is_not_reused_if_time_changed)
{
  const CountingOperator<V> op;
  DF u(*space_);
  u.dofs().vector() = 1.;
  AdaptiveRungeKuttaTimeStepper<CountingOperator<V>, DF> stepper(op, u, /*r=*/-1., /*t_0=*/0., /*tol=*/1e-2);
  stepper.step(0.1, 0.1);
  const double u_1 = u.dofs().vector()[0];
  stepper.current_time() = 0.2;
  stepper.step(0.1, 0.1);
  EXPECT_DOUBLE_EQ(single_step(*space_, op, u_1, 0.2, 0.1), u.dofs().vector()[0]);
}

TEST_F(AdaptiveRungeKuttaTimeStepperTest, last_stage_is_not_reused_if_operator_depends_on_dt)
{
  const CountingOperator<V> op(/*dt_factor=*/1.);
  DF u(*space_);
  u.dofs().vector() = 1.;
  AdaptiveRungeKuttaTimeStepper<CountingOperator<V>, DF> stepper(op, u, /*r=*/-1., /*t_0=*/0., /*tol=*/1e-2);
  stepper.step(0.1, 0.1);
  const double u_1 = u.dofs().vector()[0];
  stepper.step(0.2, 0.2);
  EXPECT_DOUBLE_EQ(single_step(*space_, op, u_1, 0.1, 0.2), u.dofs().vector()[0]);
}

/// Local operators may be added to an operator after the time stepper was created.
TEST_F(AdaptiveRungeKuttaTimeStepperTest, last_stage_is_not_reused_if_operator_depends_on_dt_later_on)
{
  CountingOperator<V> op;
  DF u(*space_);
  u.dofs().vector() = 1.;
  AdaptiveRungeKuttaTimeStepper<CountingOperator<V>, DF> stepper(op, u, /*r=*/-1., /*t_0=*/0., /*tol=*/1e-2);
  op.make_dependent_on_dt();
  stepper.step(0.1, 0.1);
  const double u_1 = u.dofs().vector()[0];
  stepper.step(0.2, 0.2);
  EXPECT_DOUBLE_EQ(single_step(*space_, op, u_1, 0.1, 0.2), u.dofs().vector()[0]);
}


/// L(u, t) = t * u, takes the time as a number
template <class VectorType>
struct ScalarTimeOperator
{
  void apply(const VectorType& source, VectorType& range, const double time) const
  {
    range = source;
    range *= time;
  }
};

TEST_F(AdaptiveRungeKuttaTimeStepperTest, accepts_operators_with_scalar_time)
{
  const ScalarTimeOperator<V> op;
  DF u(*space_);
  for (size_t ii = 0; ii < space_->mapper().size(); ++ii)
    u.dofs().vector()[ii] = 1.;
  AdaptiveRungeKuttaTimeStepper<ScalarTimeOperator<V>, DF> stepper(op, u, /*r=*/-1., /*t_0=*/0., /*tol=*/1e-8);
  stepper.solve(/*t_end=*/1., /*initial_dt=*/0.1, /*num_save_steps=*/size_t(-1), /*num_output_steps=*/0);
  // u' = -t * u, u(0) = 1
  for (size_t ii = 0; ii < space_->mapper().size(); ++ii)
    EXPECT_NEAR(stepper.current_solution().dofs().vector()[ii], std::exp(-0.5), 1e-6);
}
