// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2018)
//   René Fritze     (2018)

/**
 * \file  default.hh
 * \brief Default implementations of the local finite element interfaces (FE, FE family and L2 interpolation).
 **/
#ifndef DUNE_GDT_LOCAL_FINITE_ELEMENTS_DEFAULT_HH
#define DUNE_GDT_LOCAL_FINITE_ELEMENTS_DEFAULT_HH

#include <memory>
#include <mutex>
#include <shared_mutex>

#include <dune/geometry/quadraturerules.hh>

#include <dune/xt/common/memory.hh>
#include <dune/xt/grid/integrals.hh>

#include "interfaces.hh"

namespace Dune {
namespace GDT {


/**
 * \brief Implements LocalFiniteElementInterface, given a basis, coefficients and an interpolation.
 */
template <class D, size_t d, class R, size_t r, size_t rC = 1>
class LocalFiniteElementDefault : public LocalFiniteElementInterface<D, d, R, r, rC>
{
  using ThisType = LocalFiniteElementDefault;
  using BaseType = LocalFiniteElementInterface<D, d, R, r, rC>;

public:
  using typename BaseType::BasisType;
  using typename BaseType::CoefficientsType;
  using typename BaseType::DomainType;
  using typename BaseType::InterpolationType;

  LocalFiniteElementDefault(const int ord,
                            const BasisType& bas,
                            const CoefficientsType& coeffs,
                            const InterpolationType& inter,
                            std::vector<DomainType> lps = {})
    : geometry_type_(bas.geometry_type())
    , order_(ord)
    , basis_(bas)
    , coefficients_(coeffs)
    , interpolation_(inter)
    , lagrange_points_(lps)
  {
    check_input();
  }

  /**
   * \attention Do not delete any of the moved in raw pointers manually afterwads!
   **/
  LocalFiniteElementDefault(const int ord,
                            BasisType*&& bas_ptr,
                            CoefficientsType*&& coeffs_ptr,
                            InterpolationType*&& inter_ptr,
                            std::vector<DomainType> lps = {},
                            const bool pwrd = false)
    : geometry_type_(bas_ptr->geometry_type())
    , order_(ord)
    , basis_(std::move(bas_ptr))
    , coefficients_(std::move(coeffs_ptr))
    , interpolation_(std::move(inter_ptr))
    , lagrange_points_(lps)
    , powered_(pwrd)
  {
    check_input();
  }

  LocalFiniteElementDefault(const int ord,
                            std::unique_ptr<BasisType> bas_ptr,
                            std::unique_ptr<CoefficientsType> coeffs_ptr,
                            std::unique_ptr<InterpolationType> inter_ptr,
                            std::vector<DomainType> lps = {},
                            const bool pwrd = false)
    : geometry_type_(bas_ptr->geometry_type())
    , order_(ord)
    , basis_(std::unique_ptr<const BasisType>(std::move(bas_ptr)))
    , coefficients_(std::unique_ptr<const CoefficientsType>(std::move(coeffs_ptr)))
    , interpolation_(std::unique_ptr<const InterpolationType>(std::move(inter_ptr)))
    , lagrange_points_(lps)
    , powered_(pwrd)
  {
    check_input();
  }

  const GeometryType& geometry_type() const override
  {
    return geometry_type_;
  }

  int order() const override
  {
    return order_;
  }

  size_t size() const override
  {
    return basis_.access().size();
  }

  const BasisType& basis() const override
  {
    return basis_.access();
  }

  const CoefficientsType& coefficients() const override
  {
    return coefficients_.access();
  }

  const InterpolationType& interpolation() const override
  {
    return interpolation_.access();
  }

  bool is_lagrangian() const override
  {
    return lagrange_points_.size() > 0;
  }

  const std::vector<DomainType>& lagrange_points() const override
  {
    if (!is_lagrangian())
      DUNE_THROW(Exceptions::finite_element_error, "do not call lagrange_points() if is_lagrangian() is false!");
    return lagrange_points_;
  }

  bool powered() const override final
  {
    return powered_;
  }

private:
  void check_input()
  {
    DUNE_THROW_IF(coefficients_.access().geometry_type() != geometry_type_,
                  Exceptions::finite_element_error,
                  "\n   coefficients_.access().geometry_type() = " << coefficients_.access().geometry_type()
                                                                   << "\n   geometry_type_ = " << geometry_type_);
    DUNE_THROW_IF(coefficients_.access().size() != basis_.access().size(),
                  Exceptions::finite_element_error,
                  "\n   coefficients_.access().size() = "
                      << coefficients_.access().size() << "\n   basis_.access().size() = " << basis_.access().size());
    DUNE_THROW_IF(interpolation_.access().geometry_type() != geometry_type_,
                  Exceptions::finite_element_error,
                  "\n   interpolation_.access().geometry_type() = " << interpolation_.access().geometry_type()
                                                                    << "\n   " << geometry_type_);
    DUNE_THROW_IF(interpolation_.access().size() != basis_.access().size(),
                  Exceptions::finite_element_error,
                  "\n   interpolation_.access().size() = "
                      << interpolation_.access().size() << "\n   basis_.access().size() = " << basis_.access().size());
    DUNE_THROW_IF(!(lagrange_points_.size() == basis_.access().size() / (r * rC) || lagrange_points_.size() == 0),
                  Exceptions::finite_element_error,
                  "\n   lagrange_points_.size() = " << lagrange_points_.size()
                                                    << "\n   basis_.access().size() / (r * rC) = "
                                                    << basis_.access().size() / (r * rC));
  } // ... check_input(...)

  const GeometryType geometry_type_;
  const int order_;
  const XT::Common::ConstStorageProvider<BasisType> basis_;
  const XT::Common::ConstStorageProvider<CoefficientsType> coefficients_;
  const XT::Common::ConstStorageProvider<InterpolationType> interpolation_;
  const std::vector<DomainType> lagrange_points_;
  const bool powered_;
}; // class LocalFiniteElementDefault


/**
 * \brief Implements LocalFiniteElementFamilyInterface by lazily creating and caching local finite elements from a
 *        user-provided factory, with cache accesses synchronized by a shared mutex.
 * \note  get() may be called concurrently from several threads; this class is the single synchronized home of the
 *        finite element cache (spaces, mappers and bases all funnel through it).
 */
template <class D, size_t d, class R = double, size_t r = 1, size_t rC = 1>
class ThreadSafeDefaultLocalFiniteElementFamily : public LocalFiniteElementFamilyInterface<D, d, R, r, rC>
{
  using ThisType = ThreadSafeDefaultLocalFiniteElementFamily;
  using BaseType = LocalFiniteElementFamilyInterface<D, d, R, r, rC>;

public:
  using typename BaseType::LocalFiniteElementType;

  explicit ThreadSafeDefaultLocalFiniteElementFamily(
      std::function<std::unique_ptr<LocalFiniteElementType>(const GeometryType&, const int&)> factory)
    : factory_(factory)
  {
  }

  ThreadSafeDefaultLocalFiniteElementFamily(const ThisType& other)
    : factory_(other.factory_)
  {
    // we do not even try to create the FEs in a thread safe way, they will just be recreated when required
  }

  ThreadSafeDefaultLocalFiniteElementFamily(ThisType&& source) noexcept
    : factory_(std::move(source.factory_))
    , fes_(std::move(source.fes_))
  {
  }

  const LocalFiniteElementType& get(const GeometryType& geometry_type, const int order) const override final
  {
    const auto key = std::make_pair(geometry_type, order);
    {
      // common case: the FE already exists, a shared lock suffices (references into the map remain valid while other
      // threads insert)
      std::shared_lock read_guard(mutex_);
      const auto it = fes_.find(key);
      if (it != fes_.end())
        return *it->second;
    }
    // the FE (probably) needs to be created, we need exclusive access; someone else may have created it while we were
    // waiting to acquire the lock, so we have to check again
    std::scoped_lock write_guard(mutex_);
    auto it = fes_.find(key);
    if (it == fes_.end()) {
      // create first, insert afterwards: a throwing factory must not leave an empty entry behind
      auto fe = factory_(geometry_type, order);
      it = fes_.emplace(key, std::move(fe)).first;
    }
    return *it->second;
  } // ... get(...)

private:
  const std::function<std::unique_ptr<LocalFiniteElementType>(const GeometryType&, const int&)> factory_;
  mutable std::map<std::pair<GeometryType, int>, std::unique_ptr<LocalFiniteElementType>> fes_;
  mutable std::shared_mutex mutex_;
}; // class ThreadSafeDefaultLocalFiniteElementFamily


/**
 * \brief Implements LocalFiniteElementInterpolationInterface by L2 projection onto a given local basis.
 */
template <class D, size_t d, class R, size_t r = 1>
class LocalL2FiniteElementInterpolation : public LocalFiniteElementInterpolationInterface<D, d, R, r, 1>
{
  using ThisType = LocalL2FiniteElementInterpolation;
  using BaseType = LocalFiniteElementInterpolationInterface<D, d, R, r, 1>;

public:
  using typename BaseType::DomainType;
  using typename BaseType::RangeType;

  using LocalBasisType = LocalFiniteElementBasisInterface<D, d, R, r, 1>;

  explicit LocalL2FiniteElementInterpolation(const LocalBasisType& local_basis)
    : local_basis_(local_basis.copy())
  {
  }

  LocalL2FiniteElementInterpolation(const ThisType& other)
    : local_basis_(other.local_basis_->copy())
  {
  }

  LocalL2FiniteElementInterpolation(ThisType& source) = default;

  std::unique_ptr<BaseType> copy() const override final
  {
    return std::make_unique<ThisType>(*this);
  }

  const GeometryType& geometry_type() const override final
  {
    return local_basis_->geometry_type();
  }

  size_t size() const override final
  {
    return local_basis_->size();
  }

  using BaseType::interpolate;

  void interpolate(const std::function<RangeType(DomainType)>& local_function,
                   const int order,
                   DynamicVector<R>& dofs) const override final
  {
    if (dofs.size() < this->size())
      dofs.resize(this->size());
    dofs *= 0.;
    std::vector<RangeType> basis_values(local_basis_->size());
    RangeType function_value;
    const auto quadrature_rule = QuadratureRules<D, d>::rule(this->geometry_type(), order + local_basis_->order());
    for (auto&& quadrature_point : quadrature_rule) {
      const auto point_in_reference_element = quadrature_point.position();
      const auto quadrature_weight = quadrature_point.weight();
      local_basis_->evaluate(point_in_reference_element, basis_values);
      function_value = local_function(point_in_reference_element);
      for (size_t ii = 0; ii < local_basis_->size(); ++ii)
        dofs[ii] += (basis_values[ii] * function_value) * quadrature_weight;
    }
  } // ... interpolate(...)

private:
  std::unique_ptr<LocalBasisType> local_basis_;
}; // class LocalL2FiniteElementInterpolation


} // namespace GDT
} // namespace Dune

#endif // DUNE_GDT_LOCAL_FINITE_ELEMENTS_DEFAULT_HH
