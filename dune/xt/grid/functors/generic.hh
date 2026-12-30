// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2018)
//   René Fritze     (2018 - 2020)
//   Tobias Leibner  (2019 - 2020)

/// \file
/// \brief Generic functors that delegate prepare/apply/finalize to user-provided std::function callbacks.

#ifndef DUNE_XT_GRID_FUNCTORS_GENERIC_HH
#define DUNE_XT_GRID_FUNCTORS_GENERIC_HH

#include <functional>
#include <memory>
#include <utility>

#include "interfaces.hh"

namespace Dune::XT::Grid {


/// \brief Element functor whose behaviour is defined by user-provided prepare/apply/finalize callbacks.
template <class GL>
class GenericElementFunctor : public ElementFunctor<GL>
{
  using BaseType = ElementFunctor<GL>;

public:
  using typename BaseType::ElementType;
  using typename BaseType::GridViewType;

  using GenericPrepareFunctionType = std::function<void()>;
  using GenericApplyFunctionType = std::function<void(const ElementType&)>;
  using GenericFinalizeFunctionType = std::function<void()>;

  GenericElementFunctor(GenericPrepareFunctionType prepare_func,
                        GenericApplyFunctionType apply_func,
                        GenericFinalizeFunctionType finalize_func)
    : prepare_func_(std::move(prepare_func))
    , apply_func_(std::move(apply_func))
    , finalize_func_(std::move(finalize_func))
  {
  }

  std::unique_ptr<BaseType> copy() final
  {
    return std::make_unique<GenericElementFunctor<GL>>(*this);
  }

  void prepare() final
  {
    prepare_func_();
  }

  void apply_local(const ElementType& element) final
  {
    apply_func_(element);
  }

  void finalize() final
  {
    finalize_func_();
  }

private:
  const GenericPrepareFunctionType prepare_func_;
  const GenericApplyFunctionType apply_func_;
  const GenericFinalizeFunctionType finalize_func_;
}; // class GenericElementFunctor


/// \brief Intersection functor whose behaviour is defined by user-provided prepare/apply/finalize callbacks.
template <class GL>
class GenericIntersectionFunctor : public IntersectionFunctor<GL>
{
  using BaseType = IntersectionFunctor<GL>;

public:
  using typename BaseType::ElementType;
  using typename BaseType::GridViewType;
  using typename BaseType::IntersectionType;

  using GenericPrepareFunctionType = std::function<void()>;
  using GenericApplyFunctionType =
      std::function<void(const IntersectionType& intersection, const ElementType&, const ElementType&)>;
  using GenericFinalizeFunctionType = std::function<void()>;

  GenericIntersectionFunctor(GenericPrepareFunctionType prepare_func,
                             GenericApplyFunctionType apply_func,
                             GenericFinalizeFunctionType finalize_func)
    : prepare_func_(std::move(prepare_func))
    , apply_func_(std::move(apply_func))
    , finalize_func_(std::move(finalize_func))
  {
  }

  std::unique_ptr<BaseType> copy() final
  {
    return std::make_unique<GenericIntersectionFunctor>(*this);
  }

  void prepare() final
  {
    prepare_func_();
  }

  void apply_local(const IntersectionType& intersection,
                   const ElementType& inside_element,
                   const ElementType& outside_element) final
  {
    apply_func_(intersection, inside_element, outside_element);
  }

  void finalize() final
  {
    finalize_func_();
  }

private:
  const GenericPrepareFunctionType prepare_func_;
  const GenericApplyFunctionType apply_func_;
  const GenericFinalizeFunctionType finalize_func_;
}; // class GenericIntersectionFunctor


/// \brief Combined element-and-intersection functor whose behaviour is defined by user-provided callbacks.
template <class GL>
class GenericElementAndIntersectionFunctor : public ElementAndIntersectionFunctor<GL>
{
  using BaseType = ElementAndIntersectionFunctor<GL>;

public:
  using typename BaseType::ElementType;
  using typename BaseType::GridViewType;
  using typename BaseType::IntersectionType;

  using GenericPrepareFunctionType = std::function<void()>;
  using GenericElementApplyFunctionType = std::function<void(const ElementType&)>;
  using GenericIntersectionApplyFunctionType =
      std::function<void(const IntersectionType& intersection, const ElementType&, const ElementType&)>;
  using GenericFinalizeFunctionType = std::function<void()>;

  GenericElementAndIntersectionFunctor(GenericPrepareFunctionType prepare_func,
                                       GenericElementApplyFunctionType element_apply_func,
                                       GenericIntersectionApplyFunctionType intersection_apply_func,
                                       GenericFinalizeFunctionType finalize_func)
    : prepare_func_(std::move(prepare_func))
    , element_apply_func_(element_apply_func)
    , intersection_apply_func_(intersection_apply_func)
    , finalize_func_(std::move(finalize_func))
  {
  }

  void prepare() final
  {
    prepare_func_();
  }

  void apply_local(const ElementType& element) final
  {
    element_apply_func_(element);
  }

  void apply_local(const IntersectionType& intersection,
                   const ElementType& inside_element,
                   const ElementType& outside_element) final
  {
    intersection_apply_func_(intersection, inside_element, outside_element);
  }

  void finalize() final
  {
    finalize_func_();
  }

  std::unique_ptr<BaseType> copy() override
  {
    return std::make_unique<GenericElementAndIntersectionFunctor<GL>>(*this);
  }

private:
  const GenericPrepareFunctionType prepare_func_;
  const GenericElementApplyFunctionType element_apply_func_;
  const GenericIntersectionApplyFunctionType intersection_apply_func_;
  const GenericFinalizeFunctionType finalize_func_;
}; // class GenericElementAndIntersectionFunctor


///\todo Implement lambda variants of all other functor types from functors/interfaces.hh!


} // namespace Dune::XT::Grid

#endif // DUNE_XT_GRID_FUNCTORS_GENERIC_HH
