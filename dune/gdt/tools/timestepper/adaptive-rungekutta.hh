// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2016 - 2017)
//   Rene Milk       (2016 - 2018)
//   Tobias Leibner  (2016 - 2017)

/**
 * \file  adaptive-rungekutta.hh
 * \brief Adaptive (embedded) Runge-Kutta time stepping schemes.
 **/
#ifndef DUNE_GDT_TIMESTEPPER_ADAPTIVE_RUNGEKUTTA_HH
#define DUNE_GDT_TIMESTEPPER_ADAPTIVE_RUNGEKUTTA_HH

#include <algorithm>
#include <utility>

#include <dune/gdt/operators/interfaces.hh>

#include <dune/xt/common/memory.hh>
#include <dune/xt/common/string.hh>

#include "interface.hh"

#if __has_include(<tbb/tbb_exception.h>)
#  include <tbb/tbb_exception.h>
#endif

namespace Dune {
namespace GDT {


namespace internal {


// unspecialized
template <class RangeFieldType, TimeStepperMethods method>
struct AdaptiveButcherArrayProvider
{
  static_assert(AlwaysFalse<RangeFieldType>::value,
                "You cannot use AdaptiveRungeKuttaTimeStepper with this value of TimeStepperMethods!");
};

// user-provided Butcher array
template <class RangeFieldType>
struct AdaptiveButcherArrayProvider<RangeFieldType, TimeStepperMethods::adaptive_rungekutta_other>
{
  static Dune::DynamicMatrix<RangeFieldType> A()
  {
    DUNE_THROW(Dune::NotImplemented,
               "You have to provide a Butcher array in AdaptiveRungeKuttaTimeStepper's constructor for this method!");
    return Dune::DynamicMatrix<RangeFieldType>();
  }

  static Dune::DynamicVector<RangeFieldType> b_1()
  {
    DUNE_THROW(Dune::NotImplemented,
               "You have to provide a Butcher array in AdaptiveRungeKuttaTimeStepper's constructor for this method!");
    return Dune::DynamicVector<RangeFieldType>();
  }

  static Dune::DynamicVector<RangeFieldType> b_2()
  {
    DUNE_THROW(Dune::NotImplemented,
               "You have to provide a Butcher array in AdaptiveRungeKuttaTimeStepper's constructor for this method!");
    return Dune::DynamicVector<RangeFieldType>();
  }

  static Dune::DynamicVector<RangeFieldType> c()
  {
    DUNE_THROW(Dune::NotImplemented,
               "You have to provide a Butcher array in AdaptiveRungeKuttaTimeStepper's constructor for this method!");
    return Dune::DynamicVector<RangeFieldType>();
  }
};

// Bogacki-Shampine (adaptive RK23)
template <class RangeFieldType>
class AdaptiveButcherArrayProvider<RangeFieldType, TimeStepperMethods::bogacki_shampine>
{
public:
  static Dune::DynamicMatrix<RangeFieldType> A()
  {
    return {{0., 0., 0., 0.}, {1. / 2., 0., 0., 0.}, {0, 3. / 4., 0., 0.}, {2. / 9., 1. / 3., 4. / 9., 0.}};
  }

  static Dune::DynamicVector<RangeFieldType> b_1()
  {
    return {2. / 9., 1. / 3., 4. / 9., 0.};
  }

  static Dune::DynamicVector<RangeFieldType> b_2()
  {
    return {7. / 24., 1. / 4., 1. / 3., 1. / 8.};
  }

  static Dune::DynamicVector<RangeFieldType> c()
  {
    return {0, 0.5, 0.75, 1.};
  }

  // lower one of the two orders
  static constexpr size_t q = 2;
};

// Dormand-Prince (adaptive RK45)
template <class RangeFieldType>
class AdaptiveButcherArrayProvider<RangeFieldType, TimeStepperMethods::dormand_prince>
{
public:
  static Dune::DynamicMatrix<RangeFieldType> A()
  {
    return {{0., 0., 0., 0., 0., 0., 0.},
            {1. / 5., 0., 0., 0., 0., 0., 0.},
            {3. / 40., 9. / 40., 0., 0., 0., 0., 0.},
            {44. / 45., -56. / 15., 32. / 9., 0., 0., 0., 0.},
            {19372. / 6561., -25360. / 2187., 64448. / 6561., -212. / 729., 0., 0., 0.},
            {9017. / 3168., -355. / 33., 46732. / 5247., 49. / 176., -5103. / 18656., 0., 0.},
            {35. / 384., 0., 500. / 1113., 125. / 192., -2187. / 6784., 11. / 84., 0.}};
  }

  static Dune::DynamicVector<RangeFieldType> b_1()
  {
    return {35. / 384., 0., 500. / 1113., 125. / 192., -2187. / 6784., 11. / 84., 0.};
  }

  static Dune::DynamicVector<RangeFieldType> b_2()
  {
    return {5179. / 57600., 0., 7571. / 16695., 393. / 640., -92097. / 339200., 187. / 2100., 1. / 40};
  }

  static Dune::DynamicVector<RangeFieldType> c()
  {
    return {0., 1. / 5., 3. / 10., 4. / 5., 8. / 9., 1., 1.};
  }

  // lower one of the two orders
  static constexpr size_t q = 4;
}; // Dormand-Prince (RK45)


} // namespace internal


/** \brief Time stepper using adaptive Runge Kutta methods
 *
 * Timestepper using adaptive Runge Kutta methods to solve equations of the form u_t = r * L(u, t) where u is a
 * discrete function, L an operator acting on u and \alpha a scalar factor (e.g. -1).
 * The specific Runge Kutta method can be chosen as the third template argument. If your desired Runge Kutta method is
 * not contained in AdaptiveRungeKuttaMethods, choose AdaptiveRungeKuttaMethods::other and
 * supply a DynamicMatrix< RangeFieldType > A and vectors b_1, b_2 (DynamicVector< RangeFieldType >) and c
 * (DynamicVector< RangeFieldType >) in the constructor. Here, A, b_1, b_2 and c form the butcher tableau (see
 * https://en.wikipedia.org/wiki/List_of_Runge%E2%80%93Kutta_methods#Embedded_methods, A is composed of the coefficients
 * a_{ij}, b_1 of b_j, b_2 of b_j^* and c of c_j). The default is the Dormand-Prince RK45 method.
 * In each time step, the error is estimated using the difference between the two solutions obtained using either b_1 or
 * b_2. If the estimated error is higher than a specified tolerance tol, the calculation is repeated with a smaller
 * time step. The tolerance tol and the error estimate are also used to estimate the optimal time step length for the
 * next time step via dt_new = dt_old*min(max(0.9*(tol/error)^(1/5), scale_factor_min), scale_factor_max_);
 *
 * If the method allows for it, the last stage of a step is reused as the first stage of the next one, unless
 * current_solution() or current_time() were changed in between. An operator which depends on "dt" (which is passed as
 * part of the parameter) has to announce this in its parameter_type(), since the last stage cannot be reused then.
 *
 * Notation: For an s-stage method,
 * \mathbf{u}^{n+1} = \mathbf{u}^n + dt \sum_{i=0}^{s-1} b_i \mathbf{k}_i
 * \mathbf{k}_i = L(\mathbf{u}_i, t^n + dt c_i)
 * \mathbf{u}_i = \mathbf{u}^n + dt \sum_{j=0}^{i-1} a_{ij} \mathbf{k}_j,
 *
 * \tparam OperatorImp Type of operator L
 * \tparam DiscreteFunctionImp Type of initial values and solution at a fixed time
 * \tparam method Adaptive Runge-Kutta method that is used (default is AdaptiveRungeKuttaMethods::dormand_prince)
 */
template <class OperatorImp, class DiscreteFunctionImp, TimeStepperMethods method = TimeStepperMethods::dormand_prince>
class AdaptiveRungeKuttaTimeStepper : public TimeStepperInterface<DiscreteFunctionImp>
{
  using BaseType = TimeStepperInterface<DiscreteFunctionImp>;
  using ButcherArrayProviderType =
      typename internal::AdaptiveButcherArrayProvider<typename BaseType::RangeFieldType, method>;

public:
  using OperatorType = OperatorImp;
  using DiscreteFunctionType = DiscreteFunctionImp;

  using DomainFieldType = typename DiscreteFunctionType::DomainFieldType;
  using RangeFieldType = typename DiscreteFunctionType::RangeFieldType;
  using MatrixType = typename Dune::DynamicMatrix<RangeFieldType>;
  using VectorType = typename Dune::DynamicVector<RangeFieldType>;
  using SolutionType = typename std::vector<std::pair<RangeFieldType, DiscreteFunctionType>>;

  /**
   * \brief Constructor for AdaptiveRungeKuttaTimeStepper time stepper
   * \param op Operator L
   * \param initial_values Discrete function containing initial values for u at time t_0.
   * \param r Scalar factor (see above, default is 1)
   * \param t_0 Initial time (default is 0)
   * \param tol Error tolerance for the adaptive scheme (default is 1e-4)
   * \param scale_factor_min Minimum allowed factor for time step scaling (default is 0.2).
   * \param scale_factor_max Maximum allowed factor for time step scaling (default is 5).
   * \param A Coefficient matrix (only provide if you use AdaptiveRungeKuttaMethods::other)
   * \param b_1 First set of coefficients (only provide if you use AdaptiveRungeKuttaMethods::other)
   * \param b_2 Second set of coefficients (only provide if you use AdaptiveRungeKuttaMethods::other)
   * \param c Coefficients for time steps (only provide if you use AdaptiveRungeKuttaMethods::other)
   */
  AdaptiveRungeKuttaTimeStepper(const OperatorType& op,
                                DiscreteFunctionType& initial_values,
                                const RangeFieldType r = 1.0,
                                const double t_0 = 0.0,
                                const RangeFieldType tol = 1e-4,
                                const RangeFieldType scale_factor_min = 0.2,
                                const RangeFieldType scale_factor_max = 5,
                                const MatrixType& A = ButcherArrayProviderType::A(),
                                const VectorType& b_1 = ButcherArrayProviderType::b_1(),
                                const VectorType& b_2 = ButcherArrayProviderType::b_2(),
                                const VectorType& c = ButcherArrayProviderType::c())
    : BaseType(t_0, initial_values)
    , op_(op)
    , r_(r)
    , tol_(tol)
    , scale_factor_min_(scale_factor_min)
    , scale_factor_max_(scale_factor_max)
    , A_(A)
    , b_1_(b_1)
    , b_2_(b_2)
    , c_(c)
    , b_diff_(b_2_ - b_1_)
    , num_stages_(A_.rows())
  {
    assert(Dune::XT::Common::FloatCmp::gt(tol_, 0.0));
    assert(Dune::XT::Common::FloatCmp::le(scale_factor_min_, 1.0));
    assert(Dune::XT::Common::FloatCmp::ge(scale_factor_max_, 1.0));
    assert(A_.rows() == A_.cols() && "A has to be a square matrix");
    assert(b_1_.size() == A_.rows());
    assert(b_2_.size() == A_.rows());
    assert(c_.size() == A_.rows());
    for (size_t ii = 0; ii < A_.rows(); ++ii) {
      for (size_t jj = ii; jj < A_.cols(); ++jj) {
        DUNE_THROW_IF(XT::Common::FloatCmp::ne(A_[ii][jj], 0.0),
                      XT::Common::Exceptions::wrong_input_given,
                      "A has to be a lower triangular matrix with 0 on the main diagonal");
      }
    }
    // store as many discrete functions as needed for intermediate stages
    for (size_t ii = 0; ii < num_stages_; ++ii) {
      stages_k_.emplace_back(current_solution().copy_as_discrete_function());
    }
    // The first-same-as-last (FSAL) optimization in step() reuses the last stage of the previous (accepted) step as
    // the first stage of the new step. This is only valid if the last stage is evaluated at (u_{n+1}, t_{n+1}), i.e.
    // if the last row of A equals b_1, c_0 = 0 and c_{s-1} = 1 (true for Bogacki-Shampine and Dormand-Prince, but
    // not for arbitrary user-provided embedded methods).
    fsal_ = Dune::XT::Common::FloatCmp::eq(c_[0], 0.) && Dune::XT::Common::FloatCmp::eq(c_[num_stages_ - 1], 1.);
    for (size_t jj = 0; jj < num_stages_; ++jj)
      fsal_ = fsal_ && Dune::XT::Common::FloatCmp::eq(A_[num_stages_ - 1][jj], b_1_[jj]);
  } // constructor AdaptiveRungeKuttaTimeStepper

  using BaseType::current_solution;
  using BaseType::current_time;
  using BaseType::solve;

  // NOTE: reset_begin_time was added to TimeStepperInterface::solve after this override was written;
  // without it this is not an override and the class does not even instantiate (this went unnoticed
  // for as long as nothing instantiated AdaptiveRungeKuttaTimeStepper, see the Python bindings).
  RangeFieldType solve(const RangeFieldType t_end,
                       const RangeFieldType initial_dt,
                       const size_t num_save_steps,
                       const size_t num_output_steps,
                       const bool save_solution,
                       const bool visualize,
                       const bool write_discrete,
                       const bool write_exact,
                       const bool reset_begin_time,
                       const std::string prefix,
                       typename BaseType::DiscreteSolutionType& sol,
                       const typename BaseType::VisualizerType& visualizer,
                       const typename BaseType::StringifierType& stringifier,
                       const typename BaseType::GridFunctionType& exact_solution) override final
  {
    const auto ret = BaseType::solve(t_end,
                                     initial_dt,
                                     num_save_steps,
                                     num_output_steps,
                                     save_solution,
                                     visualize,
                                     write_discrete,
                                     write_exact,
                                     reset_begin_time,
                                     prefix,
                                     sol,
                                     visualizer,
                                     stringifier,
                                     exact_solution);
    // in a fractional step scheme, we cannot use last_stage_of_previous_step
    last_stage_of_previous_step_ = nullptr;
    return ret;
  }

  RangeFieldType step(const RangeFieldType dt, const RangeFieldType max_dt) override final
  {
    RangeFieldType actual_dt = std::min(dt, max_dt);
    RangeFieldType mixed_error = std::numeric_limits<RangeFieldType>::max();
    RangeFieldType time_step_scale_factor = 1.0;

    auto& t = current_time();
    auto& u_n = current_solution();

    // The last stage was evaluated with the dt of the previous step. Checked in each step, since local operators may be
    // added to op_ at any time.
    if (operator_depends_on_dt())
      last_stage_of_previous_step_ = nullptr;
    // After an accepted step, u_backup_ holds the solution the last stage was evaluated for (see below).
    const auto& backup_vector = std::as_const(*u_backup_).dofs().vector();
    if (last_stage_of_previous_step_) {
      const auto& u_n_vector = std::as_const(u_n).dofs().vector();
      if (t != time_of_last_stage_
          || !std::equal(u_n_vector.begin(), u_n_vector.end(), backup_vector.begin(), backup_vector.end()))
        last_stage_of_previous_step_ = nullptr;
    }
    // keep a backup to be able to roll back a rejected step exactly
    if (!last_stage_of_previous_step_)
      u_backup_->dofs().vector() = u_n.dofs().vector();

    while (Dune::XT::Common::FloatCmp::gt(mixed_error, tol_)) {
      bool skip_error_computation = false;
      actual_dt *= time_step_scale_factor;
      size_t first_stage_to_compute = 0;
      if (fsal_ && last_stage_of_previous_step_) {
        stages_k_[0]->dofs().vector() = last_stage_of_previous_step_->dofs().vector();
        first_stage_to_compute = 1;
      }

      for (size_t ii = first_stage_to_compute; ii < num_stages_; ++ii) {
        std::fill(stages_k_[ii]->dofs().vector().begin(), stages_k_[ii]->dofs().vector().end(), RangeFieldType(0.));
        u_tmp_->dofs().vector() = u_n.dofs().vector();
        for (size_t jj = 0; jj < ii; ++jj)
          u_tmp_->dofs().vector().axpy(actual_dt * r_ * A_[ii][jj], stages_k_[jj]->dofs().vector());
        try {
          apply_operator(u_tmp_->dofs().vector(), stages_k_[ii]->dofs().vector(), t + actual_dt * c_[ii], actual_dt);
        } catch (const Dune::MathError&) {
          mixed_error = 1e10;
          skip_error_computation = true;
          time_step_scale_factor = 0.5;
          break;
#if __has_include(<tbb/tbb_exception.h>)
        } catch (const tbb::captured_exception&) {
          mixed_error = 1e10;
          skip_error_computation = true;
          time_step_scale_factor = 0.5;
          break;
#endif
        }
      }

      if (!skip_error_computation) {
        // compute error vector
        u_tmp_->dofs().vector() = stages_k_[0]->dofs().vector();
        u_tmp_->dofs().vector() *= b_diff_[0];
        for (size_t ii = 1; ii < num_stages_; ++ii)
          u_tmp_->dofs().vector().axpy(b_diff_[ii], stages_k_[ii]->dofs().vector());
        u_tmp_->dofs().vector() *= actual_dt * r_;

        // calculate u at timestep n+1
        for (size_t ii = 0; ii < num_stages_; ++ii)
          u_n.dofs().vector().axpy(actual_dt * r_ * b_1_[ii], stages_k_[ii]->dofs().vector());

        // scale error, use absolute error if norm is less than 0.01 and relative error else
        auto& diff_vector = u_tmp_->dofs().vector();
        for (size_t ii = 0; ii < diff_vector.size(); ++ii) {
          if (std::abs(u_n.dofs().vector()[ii]) > 0.01)
            diff_vector[ii] /= std::abs(u_n.dofs().vector()[ii]);
        }
        mixed_error = diff_vector.sup_norm();
        // scale dt to get the estimated optimal time step length, TODO: adapt formula
        time_step_scale_factor =
            std::min(std::max(0.9 * std::pow(tol_ / mixed_error, 1.0 / 5.0), scale_factor_min_), scale_factor_max_);

        // go back from u at timestep n+1 to timestep n, only copy the entries since u_n may wrap external memory
        if (mixed_error > tol_)
          std::copy(backup_vector.begin(), backup_vector.end(), u_n.dofs().vector().begin());
      }
    } // while (mixed_error > tol_)

    t += actual_dt;

    if (fsal_) {
      if (!last_stage_of_previous_step_)
        last_stage_of_previous_step_ = u_n.copy_as_discrete_function();
      last_stage_of_previous_step_->dofs().vector() = stages_k_[num_stages_ - 1]->dofs().vector();
      u_backup_->dofs().vector() = u_n.dofs().vector();
      time_of_last_stage_ = t;
    }

    return actual_dt * time_step_scale_factor;
  } // ... step(...)

private:
  /// Operators either take a Parameter with "t" and "dt" or only the time as a number.
  template <class SourceVectorType, class RangeVectorType>
  void apply_operator(const SourceVectorType& source,
                      RangeVectorType& range,
                      const RangeFieldType time,
                      const RangeFieldType dt) const
  {
    if constexpr (requires(const XT::Common::Parameter& param) { op_.apply(source, range, param); })
      op_.apply(source, range, XT::Common::Parameter({{"t", {time}}, {"dt", {dt}}}));
    else
      op_.apply(source, range, time);
  }

  bool operator_depends_on_dt() const
  {
    if constexpr (requires { op_.parameter_type().has_key("dt"); })
      return op_.parameter_type().has_key("dt");
    else
      return false;
  }

  const OperatorType& op_;
  const RangeFieldType r_;
  const RangeFieldType tol_;
  const RangeFieldType scale_factor_min_;
  const RangeFieldType scale_factor_max_;
  std::unique_ptr<DiscreteFunctionType> u_tmp_{BaseType::current_solution().copy_as_discrete_function()};
  std::unique_ptr<DiscreteFunctionType> u_backup_{BaseType::current_solution().copy_as_discrete_function()};
  const MatrixType A_;
  const VectorType b_1_;
  const VectorType b_2_;
  const VectorType c_;
  const VectorType b_diff_;
  std::vector<std::unique_ptr<DiscreteFunctionType>> stages_k_;
  const size_t num_stages_;
  bool fsal_;
  std::unique_ptr<DiscreteFunctionType> last_stage_of_previous_step_;
  RangeFieldType time_of_last_stage_{0.};
}; // class AdaptiveRungeKuttaTimeStepper


} // namespace GDT
} // namespace Dune

#endif // DUNE_GDT_TIMESTEPPER_ADAPTIVE_RUNGEKUTTA_HH
