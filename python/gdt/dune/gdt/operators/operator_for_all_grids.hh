// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2020)

#ifndef PYTHON_DUNE_GDT_OPERATORS_OPERATOR_FOR_ALL_GRIDS_HH
#define PYTHON_DUNE_GDT_OPERATORS_OPERATOR_FOR_ALL_GRIDS_HH


#include <memory>

#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <dune/xt/grid/type_traits.hh>
#include <dune/xt/grid/grids.hh>
#include <dune/xt/grid/gridprovider/provider.hh>
#include <dune/xt/la/type_traits.hh>

#include <dune/gdt/operators/operator.hh>

#include <python/xt/dune/xt/common/configuration.hh>
#include <python/xt/dune/xt/common/fvector.hh>
#include <python/xt/dune/xt/common/parameter.hh>
#include <python/xt/dune/xt/grid/grids.bindings.hh>
#include <python/xt/dune/xt/grid/walker.hh>
#include <python/xt/dune/xt/la/traits.hh>

#include "interfaces.hh"


namespace Dune {
namespace GDT {
namespace bindings {


template <class M, class MT, class GV, size_t s_r = 1, size_t r_r = s_r>
class Operator
{
  using G = std::decay_t<XT::Grid::extract_grid_t<GV>>;
  static const size_t d = G::dimension;
  using GP = XT::Grid::GridProvider<G>;

public:
  using type = GDT::Operator<GV, s_r, 1, r_r>; // M
  using base_type = GDT::OperatorInterface<GV, s_r, 1, r_r>; // M
  using bound_type = pybind11::class_<type, base_type>;

private:
  using SS = typename type::SourceSpaceType;
  using RS = typename type::RangeSpaceType;
  using Eop = typename type::LocalElementOperatorType;
  using Iop = typename type::LocalIntersectionOperatorType;

public:
  static bound_type bind(pybind11::module& m,
                         const std::string& matrix_id,
                         const std::string& grid_id,
                         const std::string& layer_id = "",
                         const std::string& class_id = "operator")
  {
    namespace py = pybind11;
    using namespace pybind11::literals;

    const auto ClassName = XT::Common::to_camel_case(
        bindings::OperatorInterface<M, GV, s_r, r_r>::class_name(matrix_id, grid_id, layer_id, class_id));
    bound_type c(m, ClassName.c_str(), ClassName.c_str());
    c.def(py::init(
              [](const GP& grid [[maybe_unused]], const SS& source_space, const RS& range_space, const bool parallel) {
                // NOTE: GDT::Operator stores the assembly grid view BY REFERENCE, so it must outlive
                // the operator. grid.leaf_view() returns a temporary (-> dangling ref -> segfault on
                // apply); use the source space's grid view instead (the space is kept alive below).
                return std::make_unique<type>(source_space.grid_view(), source_space, range_space, parallel);
              }),
          "grid"_a,
          "source_space"_a,
          "range_space"_a,
          "parallel"_a = false,
          py::keep_alive<1, 2>(),
          py::keep_alive<1, 3>(),
          py::keep_alive<1, 4>());

    // methods from base, to allow for overrides
    bindings::OperatorInterface<M, GV, s_r, r_r>::addbind_methods(c);
    // our methods overriding/extending the ones from above
    using SF = typename type::SourceFunctionType;
    //    using RF = typename type::RangeFunctionType;
    using V = typename type::VectorType;
    c.def(
        "apply",
        [](type& self, const SF& source, V& range, const XT::Common::Parameter& param) {
          self.apply(source, range, param);
        },
        "source"_a,
        "range"_a,
        "param"_a = XT::Common::Parameter(),
        py::call_guard<py::gil_scoped_release>());
    c.def(
        "apply",
        [](type& self, const SF& source, const XT::Common::Parameter& param) { return self.apply(source, param); },
        "source"_a,
        "param"_a = XT::Common::Parameter(),
        py::call_guard<py::gil_scoped_release>());
    // our additional methods: appending local element/intersection operators (e.g. the
    // a-posteriori indicator operators) via `+=`, which has no BilinearForm-based replacement.
    // NOTE: GDT::Operator only exposes `operator+=` (no `append(local_op, filter)`), and the
    // overloads taking a (operator, filter) tuple bind against `operator+=(const std::pair<...>&)`,
    // so the function-pointer cast must use std::pair (a Python tuple converts to std::pair via
    // pybind11/stl.h).
    c.def("__iadd__", // function ptr signature required for the right return type
          (type & (type::*)(const Eop&)) & type::operator+=,
          "local_element_operator"_a,
          py::is_operator());
    c.def("__iadd__", // function ptr signature required for the right return type
          (type & (type::*)(const std::pair<const Eop&, const XT::Grid::ElementFilter<GV>&>&)) & type::operator+=,
          "tuple_of_localelementop_elementfilter"_a,
          py::is_operator());
    c.def("__iadd__", // function ptr signature required for the right return type
          (type & (type::*)(const Iop&)) & type::operator+=,
          "local_intersection_operator"_a,
          py::is_operator());
    c.def("__iadd__", // function ptr signature required for the right return type
          (type & (type::*)(const std::pair<const Iop&, const XT::Grid::IntersectionFilter<GV>&>&)) & type::operator+=,
          "tuple_of_localintersectionop_intersectionfilter"_a,
          py::is_operator());

    // factories
    const auto FactoryName = XT::Common::to_camel_case(class_id);
    if (std::is_same<MT, XT::LA::bindings::Istl>::value)
      m.def(
          FactoryName.c_str(),
          [](const GP& grid [[maybe_unused]],
             const SS& source_space,
             const RS& range_space,
             const bool parallel,
             const MT&) {
            // NOTE: GDT::Operator stores the assembly grid view BY REFERENCE, so it must outlive
            // the operator. grid.leaf_view() returns a temporary (-> dangling ref -> segfault on
            // apply); use the source space's grid view instead (the space is kept alive below).
            return std::make_unique<type>(source_space.grid_view(), source_space, range_space, parallel);
          },
          "grid"_a,
          "source_space"_a,
          "range_space"_a,
          "parallel"_a = false,
          "la_backend"_a = MT(),
          py::keep_alive<0, 1>(),
          py::keep_alive<0, 2>(),
          py::keep_alive<0, 3>());
    else
      m.def(
          FactoryName.c_str(),
          [](const GP& grid [[maybe_unused]],
             const SS& source_space,
             const RS& range_space,
             const bool parallel,
             const MT&) {
            // NOTE: GDT::Operator stores the assembly grid view BY REFERENCE, so it must outlive
            // the operator. grid.leaf_view() returns a temporary (-> dangling ref -> segfault on
            // apply); use the source space's grid view instead (the space is kept alive below).
            return std::make_unique<type>(source_space.grid_view(), source_space, range_space, parallel);
          },
          "grid"_a,
          "source_space"_a,
          "range_space"_a,
          "parallel"_a = false,
          "la_backend"_a,
          py::keep_alive<0, 1>(),
          py::keep_alive<0, 2>(),
          py::keep_alive<0, 3>());

    return c;
  } // ... bind(...)
}; // class Operator


} // namespace bindings
} // namespace GDT
} // namespace Dune


template <class M, class MT, class GridTypes = Dune::XT::Grid::bindings::AvailableGridTypes>
struct Operator_for_all_grids
{
  using G = Dune::XT::Common::tuple_head_t<GridTypes>;
  using GV = typename G::LeafGridView;
  static const constexpr size_t d = G::dimension;

  static void bind(pybind11::module& m, const std::string& matrix_id)
  {
    using Dune::GDT::bindings::Operator;
    using Dune::XT::Grid::bindings::grid_name;

    Operator<M, MT, GV>::bind(m, matrix_id, grid_name<G>::value());
    if (d > 1) {
      Operator<M, MT, GV, d, 1>::bind(m, matrix_id, grid_name<G>::value());
      Operator<M, MT, GV, 1, d>::bind(m, matrix_id, grid_name<G>::value());
      Operator<M, MT, GV, d, d>::bind(m, matrix_id, grid_name<G>::value());
    }
    // add your extra dimensions here
    // ...
    Operator_for_all_grids<M, MT, Dune::XT::Common::tuple_tail_t<GridTypes>>::bind(m, matrix_id);
  }
};

template <class M, class MT>
struct Operator_for_all_grids<M, MT, Dune::XT::Common::tuple_null_type>
{
  static void bind(pybind11::module& /*m*/, const std::string& /*matrix_id*/)
  {
    // recursion base case: nothing left to bind
  }
};


// Shared by operator_1d.cc/_2d.cc/_3d.cc: the only per-dimension difference is which
// Available<dim>dGridTypes tuple gets instantiated, so the whole PYBIND11_MODULE body lives
// here once (rather than 3x, which trips SonarCloud's copy-paste detector).
#define DUNE_GDT_BIND_OPERATOR_MODULE(dim)                                                                             \
  namespace py = pybind11;                                                                                             \
  using namespace Dune;                                                                                                \
  using namespace Dune::XT;                                                                                            \
  using namespace Dune::GDT;                                                                                           \
                                                                                                                       \
  py::module::import("dune.xt.common");                                                                                \
  py::module::import("dune.xt.la");                                                                                    \
  py::module::import("dune.xt.grid");                                                                                  \
  py::module::import("dune.xt.functions");                                                                             \
                                                                                                                       \
  py::module::import("dune.gdt._local_operators_element_interface");                                                   \
  py::module::import("dune.gdt._local_operators_intersection_interface");                                              \
  py::module::import("dune.gdt._operators_interfaces_common");                                                         \
  py::module::import("dune.gdt._operators_interfaces_eigen");                                                          \
  py::module::import("dune.gdt._operators_interfaces_istl_1d");                                                        \
  py::module::import("dune.gdt._operators_interfaces_istl_2d");                                                        \
  py::module::import("dune.gdt._operators_interfaces_istl_3d");                                                        \
                                                                                                                       \
  /* \todo Add other la backends if required */                                                                        \
  Operator_for_all_grids<LA::IstlRowMajorSparseMatrix<double>,                                                         \
                         LA::bindings::Istl,                                                                           \
                         XT::Grid::bindings::Available##dim##dGridTypes>::bind(m, "istl_sparse");                      \
  m.attr("__all__") = py::make_tuple()


#endif // PYTHON_DUNE_GDT_OPERATORS_OPERATOR_FOR_ALL_GRIDS_HH
