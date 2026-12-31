// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2016 - 2018)
//   René Fritze     (2016, 2018 - 2020)
//   Tobias Leibner  (2016 - 2020)

/// \file
/// \brief Concrete boundary type classes and a factory to create them by id.

#ifndef DUNE_XT_GRID_BOUNDARYINFO_TYPES_HH
#define DUNE_XT_GRID_BOUNDARYINFO_TYPES_HH

#include <memory>

#include <dune/xt/grid/exceptions.hh>
#include "interfaces.hh"

namespace Dune::XT::Grid {

/// \brief Boundary type denoting an intersection that is not a boundary.
class NoBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "no_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<NoBoundary>();
  }
};


/// \brief Boundary type denoting an unknown boundary.
class UnknownBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "unknown_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<UnknownBoundary>();
  }
};


/// \brief Boundary type denoting a Dirichlet boundary.
class DirichletBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "dirichlet_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<DirichletBoundary>();
  }
};


/// \brief Boundary type denoting a Neumann boundary.
class NeumannBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "neumann_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<NeumannBoundary>();
  }
};


/// \brief Boundary type denoting a Robin boundary.
class RobinBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "robin_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<RobinBoundary>();
  }
};


/// \brief Boundary type denoting a reflecting boundary.
class ReflectingBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "reflecting_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<ReflectingBoundary>();
  }
};


/// \brief Boundary type denoting an absorbing boundary.
class AbsorbingBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "absorbing_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<AbsorbingBoundary>();
  }
};


/// \brief Boundary type denoting an inflow boundary.
class InflowBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "inflow_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<InflowBoundary>();
  }
};


/// \brief Boundary type denoting an outflow boundary.
class OutflowBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "outflow_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<OutflowBoundary>();
  }
};


/// \brief Boundary type denoting a combined inflow/outflow boundary.
class InflowOutflowBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "inflow_outflow_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<InflowOutflowBoundary>();
  }
};


/// \brief Boundary type denoting an impermeable boundary.
class ImpermeableBoundary : public BoundaryType
{
public:
  std::string id() const final
  {
    return "impermeable_boundary";
  }

  std::unique_ptr<BoundaryType> copy() const final
  {
    return std::make_unique<ImpermeableBoundary>();
  }
};


/// \brief Creates a new BoundaryType instance matching the given id string.
// NOLINTNEXTLINE(clang-diagnostic-unused-function)
static inline std::unique_ptr<BoundaryType> make_boundary_type(const std::string& id)
{
  if (id == NoBoundary().id())
    return std::make_unique<NoBoundary>();
  if (id == UnknownBoundary().id())
    return std::make_unique<UnknownBoundary>();
  if (id == DirichletBoundary().id())
    return std::make_unique<DirichletBoundary>();
  if (id == NeumannBoundary().id())
    return std::make_unique<NeumannBoundary>();
  if (id == RobinBoundary().id())
    return std::make_unique<RobinBoundary>();
  if (id == ReflectingBoundary().id())
    return std::make_unique<ReflectingBoundary>();
  if (id == AbsorbingBoundary().id())
    return std::make_unique<AbsorbingBoundary>();
  if (id == InflowBoundary().id())
    return std::make_unique<InflowBoundary>();
  if (id == OutflowBoundary().id())
    return std::make_unique<OutflowBoundary>();
  if (id == InflowOutflowBoundary().id())
    return std::make_unique<InflowOutflowBoundary>();
  if (id == ImpermeableBoundary().id())
    return std::make_unique<ImpermeableBoundary>();
  DUNE_THROW(Exceptions::boundary_type_error, "id: " << id);
  return std::make_unique<UnknownBoundary>();

} // ... make_boundary_type(...)


static constexpr AbsorbingBoundary absorbing_boundary{};
static constexpr DirichletBoundary dirichlet_boundary{};
static constexpr NeumannBoundary neumann_boundary{};
static constexpr NoBoundary no_boundary{};
static constexpr ReflectingBoundary reflecting_boundary{};
static constexpr RobinBoundary robin_boundary{};
static constexpr UnknownBoundary unknown_boundary{};


} // namespace Dune::XT::Grid

#endif // DUNE_XT_GRID_BOUNDARYINFO_TYPES_HH
