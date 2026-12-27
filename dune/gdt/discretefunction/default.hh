// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2011 - 2018)
//   Kirsten Weber   (2013)
//   René Fritze     (2014 - 2018)
//   René Milk       (2017)
//   Tobias Leibner  (2014, 2016 - 2017)

/**
 * \file  default.hh
 * \brief Default (const and mutable) discrete function as a grid function backed by a space and DoF vector.
 **/
#ifndef DUNE_GDT_DISCRETEFUNCTION_DEFAULT_HH
#define DUNE_GDT_DISCRETEFUNCTION_DEFAULT_HH

#include <memory>
#include <utility>

#include <dune/xt/common/memory.hh>

#include <dune/xt/grid/type_traits.hh>
#include <dune/xt/la/container/vector-interface.hh>
#include <dune/xt/la/container.hh>

#include <dune/xt/functions/interfaces/grid-function.hh>
#include <dune/xt/functions/visualization.hh>

#include <dune/gdt/local/discretefunction.hh>
#include <dune/gdt/discretefunction/dof-vector.hh>
#include <dune/gdt/spaces/interface.hh>

namespace Dune {
namespace GDT {
namespace internal {


template <class Vector, class GridView>
struct AssertArgumentsOfConstDiscreteFunction
{
  static_assert(XT::LA::is_vector<Vector>::value);
  static_assert(XT::Grid::is_view<GridView>::value);
  using E = XT::Grid::extract_entity_t<GridView>;
};


} // namespace internal


/**
 * \brief Read-only discrete function, a grid function defined by a space and an immutable DoF vector.
 *
 * \note Copies reference the same DoF vector (and space). A DoF vector owned by a DiscreteFunction is kept alive by its
 *       copies, any other one (and the space) has to outlive them.
 */
template <class Vector, class GridView, size_t range_dim = 1, size_t range_dim_cols = 1, class RangeField = double>
class ConstDiscreteFunction
  : public XT::Functions::GridFunctionInterface<
        typename internal::AssertArgumentsOfConstDiscreteFunction<Vector, GridView>::E,
        range_dim,
        range_dim_cols,
        RangeField>
{
public:
  using BaseType = XT::Functions::GridFunctionInterface<
      typename internal::AssertArgumentsOfConstDiscreteFunction<Vector, GridView>::E,
      range_dim,
      range_dim_cols,
      RangeField>;
  using ThisType = ConstDiscreteFunction;

  using ConstDofVectorType = ConstDofVector<Vector, GridView>;
  using SpaceType = SpaceInterface<GridView, range_dim, range_dim_cols, RangeField>;
  using VectorType = Vector;
  using ConstLocalDiscreteFunctionType =
      ConstLocalDiscreteFunction<Vector, GridView, range_dim, range_dim_cols, RangeField>;

  using typename BaseType::ElementType;
  using typename BaseType::LocalFunctionType;

  ConstDiscreteFunction(const SpaceType& spc,
                        const VectorType& vector,
                        const std::string nm = "dune.gdt.constdiscretefunction")
    : space_(spc)
    , dofs_(space_.mapper(), vector)
    , name_(nm)
  {
  }

protected:
  /// Shares ownership of the vector with all copies, \sa DiscreteFunction.
  ConstDiscreteFunction(const SpaceType& spc, std::shared_ptr<const VectorType> vector, const std::string& nm)
    : space_(spc)
    , shared_vector_(std::move(vector))
    , dofs_(space_.mapper(), *shared_vector_)
    , name_(nm)
  {
  }

public:
  ConstDiscreteFunction(const ThisType&) = default;

  ConstDiscreteFunction(ThisType&&) noexcept = default;

  const SpaceType& space() const
  {
    return space_;
  }

  const ConstDofVectorType& dofs() const
  {
    return dofs_;
  }

  std::unique_ptr<ConstLocalDiscreteFunctionType> local_discrete_function() const
  {
    return std::make_unique<ConstLocalDiscreteFunctionType>(space_, dofs_);
  }

  std::unique_ptr<ConstLocalDiscreteFunctionType> local_discrete_function(const ElementType& grid_element) const
  {
    auto ldf = local_discrete_function();
    ldf->bind(grid_element);
    return ldf;
  }

  std::unique_ptr<ThisType> copy_as_discrete_function() const
  {
    return std::make_unique<ThisType>(*this);
  }

  std::unique_ptr<ThisType> copy_as_grid_function() const
  {
    return std::make_unique<ThisType>(*this);
  }

  /**
   * \name ``These methods are required by XT::Functions::GridFunctionInterface.''
   * \{
   */

private:
  BaseType* copy_as_grid_function_impl() const override final
  {
    return new ThisType(*this);
  }

public:
  std::string name() const override final
  {
    return name_;
  }

  std::unique_ptr<LocalFunctionType> local_function() const override final
  {
    return local_discrete_function();
  }

  /**
   * \}
   */

  /**
   * \brief Visualizes the function using Dune::XT::Functions::visualize on the grid view
   *        associated with the space.
   * \sa    Dune::XT::Functions::visualize
   * \note  Subsampling is enabled by default for functions of order greater than one.
   */
  [[deprecated("Use visualize(discrete_function) instead (28.02.2022)!")]] void
  visualize(const std::string filename,
            const VTK::OutputType vtk_output_type = VTK::appendedraw,
            const XT::Common::Parameter& param = {}) const
  {
    const bool subsampling =
        param.has_key("subsampling") ? static_cast<bool>(param.get("subsampling")[0]) : (space_.max_polorder() > 1);
    XT::Functions::visualize(*this, space_.grid_view(), filename, subsampling, vtk_output_type, param);
  }

  /**
   * \brief Visualizes the gradient of the function using Dune::XT::Functions::visualize_gradient on the grid view
   *        associated with the space.
   * \sa    Dune::XT::Functions::visualize_gradient
   * \note  Subsampling is enabled by default for functions of order greater than one.
   */
  [[deprecated("Use visualize_gradient(discrete_function) instead (28.02.2022)!")]] void
  visualize_gradient(const std::string filename,
                     const VTK::OutputType vtk_output_type = VTK::appendedraw,
                     const XT::Common::Parameter& param = {}) const
  {
    const bool subsampling =
        param.has_key("subsampling") ? static_cast<bool>(param.get("subsampling")[0]) : (space_.max_polorder() > 1);
    XT::Functions::visualize_gradient(*this, space_.grid_view(), filename, subsampling, vtk_output_type, param);
  }

protected:
  const SpaceType& space_;

private:
  const std::shared_ptr<const VectorType> shared_vector_; // empty if the vector is only referenced
  const ConstDofVectorType dofs_;
  const std::string name_;
}; // class ConstDiscreteFunction


/**
 * \brief Creates a ConstDiscreteFunction from a space and an immutable DoF vector.
 */
template <class V, class GV, size_t r, size_t rC, class R>
ConstDiscreteFunction<typename XT::LA::VectorInterface<V>::derived_type, GV, r, rC, R>
make_discrete_function(const SpaceInterface<GV, r, rC, R>& space,
                       const XT::LA::VectorInterface<V>& vector,
                       const std::string nm = "dune.gdt.constdiscretefunction")
{
  return ConstDiscreteFunction<typename XT::LA::VectorInterface<V>::derived_type, GV, r, rC, R>(
      space, vector.as_imp(), nm);
}


/**
 * \brief Mutable discrete function, a grid function defined by a space and a (owned or referenced) DoF vector.
 */
template <class Vector, class GridView, size_t range_dim = 1, size_t range_dim_cols = 1, class RangeField = double>
class DiscreteFunction
  : XT::Common::StorageProvider<Vector>
  , public ConstDiscreteFunction<Vector, GridView, range_dim, range_dim_cols, RangeField>
{
  using ThisType = DiscreteFunction;
  using VectorStorage = XT::Common::StorageProvider<Vector>;
  using BaseType = ConstDiscreteFunction<Vector, GridView, range_dim, range_dim_cols, RangeField>;

public:
  using typename BaseType::ElementType;
  using typename BaseType::SpaceType;
  using typename BaseType::VectorType;

  using DofVectorType = DofVector<Vector, GridView>;
  using LocalDiscreteFunctionType = LocalDiscreteFunction<Vector, GridView, range_dim, range_dim_cols, RangeField>;

  DiscreteFunction(const SpaceType& spc, VectorType& vector, const std::string nm = "DiscreteFunction")
    : VectorStorage(vector)
    , BaseType(spc, VectorStorage::access(), nm)
    , dofs_(space_.mapper(), VectorStorage::access())
  {
  }

  DiscreteFunction(const SpaceType& spc, VectorType&& vector, const std::string nm = "DiscreteFunction")
    : DiscreteFunction(spc, std::make_shared<VectorType>(std::move(vector)), nm)
  {
  }

  explicit DiscreteFunction(const SpaceType& spc, const std::string nm = "DiscreteFunction")
    : DiscreteFunction(spc, std::make_shared<VectorType>(spc.mapper().size(), 0.), nm)
  {
  }

  DiscreteFunction(const ThisType&) = delete;

  DiscreteFunction(ThisType& other) = delete;

  DiscreteFunction(ThisType&&) noexcept = default;

  using BaseType::dofs;

  DofVectorType& dofs()
  {
    return dofs_;
  }

  using BaseType::local_discrete_function;

  std::unique_ptr<LocalDiscreteFunctionType> local_discrete_function()
  {
    return std::make_unique<LocalDiscreteFunctionType>(space_, dofs_);
  }

  std::unique_ptr<LocalDiscreteFunctionType> local_discrete_function(const ElementType& grid_element)
  {
    auto ldf = local_discrete_function();
    ldf->bind(grid_element);
    return ldf;
  }

  using BaseType::copy_as_discrete_function;

  std::unique_ptr<ThisType> copy_as_discrete_function()
  {
    return std::make_unique<ThisType>(space_, dofs_.vector().copy());
  }

  ThisType& operator+=(const BaseType& other)
  {
    dofs().vector() += other.dofs().vector();
    return *this;
  }

  ThisType& operator-=(const BaseType& other)
  {
    dofs().vector() -= other.dofs().vector();
    return *this;
  }

private:
  DiscreteFunction(const SpaceType& spc, std::shared_ptr<VectorType> vector, const std::string& nm)
    : VectorStorage(vector)
    , BaseType(spc, vector, nm)
    , dofs_(space_.mapper(), VectorStorage::access())
  {
  }

  using BaseType::space_;
  DofVectorType dofs_;
}; // class DiscreteFunction


/**
 * \brief Creates a DiscreteFunction referencing an existing mutable DoF vector.
 */
template <class V, class GV, size_t r, size_t rC, class R>
DiscreteFunction<typename XT::LA::VectorInterface<V>::derived_type, GV, r, rC, R>
make_discrete_function(const SpaceInterface<GV, r, rC, R>& space,
                       XT::LA::VectorInterface<V>& vector,
                       const std::string nm = "dune.gdt.discretefunction")
{
  return DiscreteFunction<typename XT::LA::VectorInterface<V>::derived_type, GV, r, rC, R>(space, vector.as_imp(), nm);
}


/**
 * \brief Creates a DiscreteFunction taking ownership of a moved-in DoF vector.
 */
template <class V, class GV, size_t r, size_t rC, class R>
DiscreteFunction<typename XT::LA::VectorInterface<V>::derived_type, GV, r, rC, R>
make_discrete_function(const SpaceInterface<GV, r, rC, R>& space,
                       XT::LA::VectorInterface<V>&& vector,
                       const std::string nm = "dune.gdt.discretefunction")
{
  return DiscreteFunction<typename XT::LA::VectorInterface<V>::derived_type, GV, r, rC, R>(
      space, std::move(vector.as_imp()), nm);
}


/**
 * \brief Creates a DiscreteFunction with a freshly allocated DoF vector of the explicitly given vector type.
 */
template <class VectorType, class GV, size_t r, size_t rC, class R>
DiscreteFunction<VectorType, GV, r, rC, R> make_discrete_function(const SpaceInterface<GV, r, rC, R>& space,
                                                                  const std::string nm = "dune.gdt.discretefunction")
{
  return DiscreteFunction<VectorType, GV, r, rC, R>(space, nm);
}


/**
 * \brief Creates a DiscreteFunction with a freshly allocated default DoF vector for the range field.
 */
template <class GV, size_t r, size_t rC, class R>
DiscreteFunction<typename XT::LA::Container<R>::VectorType, GV, r, rC, R>
make_discrete_function(const SpaceInterface<GV, r, rC, R>& space, const std::string nm = "dune.gdt.discretefunction")
{
  return DiscreteFunction<typename XT::LA::Container<R>::VectorType, GV, r, rC, R>(space, nm);
}


using XT::Functions::visualize;
using XT::Functions::visualize_gradient;


template <class V, class GV, size_t r, size_t rC, class R>
void visualize(
    const ConstDiscreteFunction<V, GV, r, rC, R>& discrete_function,
    const std::string path,
    const bool subsampling = true,
    const VTK::OutputType vtk_output_type = VTK::appendedraw,
    const XT::Common::Parameter& param = {},
    const XT::Functions::VisualizerInterface<r, rC, R>& visualizer = XT::Functions::default_visualizer<r, rC, R>())
{
  XT::Functions::visualize(
      discrete_function, discrete_function.space().grid_view(), path, subsampling, vtk_output_type, param, visualizer);
}


template <class V, class GV, class R>
void visualize_gradient(const ConstDiscreteFunction<V, GV, 1, 1, R>& discrete_function,
                        const std::string path,
                        const bool subsampling = true,
                        const VTK::OutputType vtk_output_type = VTK::appendedraw,
                        const XT::Common::Parameter& param = {},
                        const XT::Functions::VisualizerInterface<GV::dimension, 1, R>& visualizer =
                            XT::Functions::default_visualizer<GV::dimension, 1, R>())
{
  XT::Functions::visualize_gradient(
      discrete_function, discrete_function.space().grid_view(), path, subsampling, vtk_output_type, param, visualizer);
} // ... visualize_gradient(...)


} // namespace GDT
} // namespace Dune

#include "default-datahandle.hh"

#endif // DUNE_GDT_DISCRETEFUNCTION_DEFAULT_HH
