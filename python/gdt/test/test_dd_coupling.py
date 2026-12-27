# ~~~
# This file is part of the dune-gdt project:
#   https://github.com/dune-gdt/dune-gdt
# Copyright 2010-2026 dune-gdt developers and contributors. All rights reserved.
# License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
#      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
#          with "runtime exception" (http://www.dune-project.org/license.html)
# Authors:
#   René Fritze (2026)
# ~~~

# Assembles IPDG coupling contributions between the subdomains of a DD grid, selecting the individual
# contributions of one bilinear form, and restricts the macro basis to the subdomains.

import gc
import os
import weakref

import numpy as np
import pytest

from dune.xt.functions import GridFunction as GF
from dune.xt.grid import (
    AllDirichletBoundaryInfo,
    ApplyOnCustomBoundaryIntersections,
    CouplingIntersection,
    Cube,
    Dim,
    DirichletBoundary,
    LeafIntersection,
    Simplex,
    Walker,
    make_cube_dd_grid,
    make_cube_grid,
)
from dune.xt.la import IstlVector

# position of the contributions of a coupling intersection in the list expected by MatrixOperator.append
INSIDE_INSIDE, INSIDE_OUTSIDE, OUTSIDE_INSIDE, OUTSIDE_OUTSIDE = range(1, 5)
NUM_CONTRIBUTIONS = 6


def _make_dd_grid():
    # two subdomains: the unit squares left and right of x = 1, with 4 x 4 elements each
    macro_grid = make_cube_grid(
        Dim(2), Cube(), lower_left=[0, 0], upper_right=[2, 1], num_elements=[2, 1]
    )
    return make_cube_dd_grid(macro_grid, Cube(), num_refinements=2)


def _identity(grid):
    return GF(grid, 1, dim_range=(Dim(2), Dim(2)))


def _to_dense(operator, num_cols):
    columns = []
    for jj in range(num_cols):
        unit = IstlVector(num_cols, 0.0)
        unit[jj] = 1.0
        columns.append(np.array(operator.apply(unit)))
    return np.array(columns).T


class _Coupling:
    def __init__(self):
        from dune.gdt import (
            BilinearForm,
            DiscontinuousLagrangeSpace,
            LocalCouplingIntersectionIntegralBilinearForm,
            LocalIPDGInnerPenaltyIntegrand,
            LocalLaplaceIPDGInnerCouplingIntegrand,
            make_coupling_sparsity_pattern,
        )

        self.dd_grid = _make_dd_grid()
        self.grids = [self.dd_grid.local_grid(ss) for ss in (0, 1)]
        self.spaces = [DiscontinuousLagrangeSpace(gg, order=1) for gg in self.grids]
        self.grid = self.dd_grid.coupling_grid(0, 1)
        self.pattern = make_coupling_sparsity_pattern(*self.spaces, self.grid)
        weights = [_identity(gg) for gg in self.grids]
        intersection_type = CouplingIntersection(self.dd_grid)
        self.form = BilinearForm(self.grid)
        self.form += LocalCouplingIntersectionIntegralBilinearForm(
            LocalLaplaceIPDGInnerCouplingIntegrand(
                1.0, *weights, *weights, intersection_type
            )
            + LocalIPDGInnerPenaltyIntegrand(16.0, *weights, intersection_type)
        )

    def assemble(self, append, row_subdomain=0, col_subdomain=0):
        from dune.gdt import MatrixOperator

        operator = MatrixOperator(
            self.grid,
            source_space=self.spaces[col_subdomain],
            range_space=self.spaces[row_subdomain],
            sparsity_pattern=self.pattern,
        )
        operator = append(operator)
        walker = Walker(self.grid)
        walker.append(operator)
        walker.walk()
        return _to_dense(operator, self.spaces[col_subdomain].num_DoFs)

    def block(self, contribution, row_subdomain, col_subdomain):
        def append(operator):
            operator.append(
                self.form,
                contributions=[ii == contribution for ii in range(NUM_CONTRIBUTIONS)],
            )
            return operator

        return self.assemble(append, row_subdomain, col_subdomain)


def test_coupling_grid_has_a_dimension():
    # used by the factories in dune.gdt to select the submodule of the correct dimension
    assert _make_dd_grid().coupling_grid(0, 1).dimension == 2


def test_contributions_can_be_assembled_separately():
    coupling = _Coupling()
    in_in = coupling.block(INSIDE_INSIDE, 0, 0)
    in_out = coupling.block(INSIDE_OUTSIDE, 0, 1)
    out_in = coupling.block(OUTSIDE_INSIDE, 1, 0)
    out_out = coupling.block(OUTSIDE_OUTSIDE, 1, 1)

    # we consider a symmetric interior penalty form
    assert np.allclose(in_in, in_in.T)
    assert np.allclose(out_out, out_out.T)
    assert np.allclose(in_out, out_in.T)
    # a globally constant function has neither jumps nor gradients, one which is constant only in one of the subdomains
    # is penalized
    assert np.allclose((in_in + in_out).sum(axis=1), 0)
    assert np.allclose((out_in + out_out).sum(axis=1), 0)
    assert in_in.sum() > 1


@pytest.mark.parametrize("in_place", (True, False))
def test_all_contributions_are_assembled_by_default(in_place):
    coupling = _Coupling()

    def append(operator):
        if in_place:
            original = operator
            operator += coupling.form
            assert operator is original
        else:
            operator.append(coupling.form)
        return operator

    # both spaces have the same number of DoFs, so everything ends up in the same matrix
    expected = sum(
        coupling.block(contribution, 0, 0)
        for contribution in (
            INSIDE_INSIDE,
            INSIDE_OUTSIDE,
            OUTSIDE_INSIDE,
            OUTSIDE_OUTSIDE,
        )
    )
    assert np.allclose(coupling.assemble(append), expected)


def test_macro_based_boundary_info():
    from dune.gdt import (
        BilinearForm,
        DiscontinuousLagrangeSpace,
        LocalIntersectionIntegralBilinearForm,
        LocalIPDGBoundaryPenaltyIntegrand,
        MatrixOperator,
        make_element_sparsity_pattern,
    )

    dd_grid = _make_dd_grid()
    grid = dd_grid.local_grid(0)
    space = DiscontinuousLagrangeSpace(grid, order=1)

    def penalty_of_constants(boundary_info):
        form = BilinearForm(grid)
        form += (
            LocalIntersectionIntegralBilinearForm(
                LocalIPDGBoundaryPenaltyIntegrand(16.0, _identity(grid))
            ),
            ApplyOnCustomBoundaryIntersections(
                grid, boundary_info, DirichletBoundary()
            ),
        )
        operator = MatrixOperator(
            grid,
            source_space=space,
            range_space=space,
            sparsity_pattern=make_element_sparsity_pattern(space),
        )
        operator.append(form)
        operator.assemble()
        return _to_dense(operator, space.num_DoFs).sum()

    all_sides = penalty_of_constants(AllDirichletBoundaryInfo(grid))
    # the side shared with the other subdomain is not part of the macro boundary
    # (the temporary boundary info of the macro grid has to be kept alive)
    physical_sides = penalty_of_constants(
        dd_grid.macro_based_boundary_info(0, AllDirichletBoundaryInfo(grid))
    )
    assert all_sides > 1
    assert np.isclose(physical_sides, 0.75 * all_sides)


@pytest.mark.parametrize("use_append", (True, False))
def test_boundary_info_is_kept_alive(use_append):
    from dune.gdt import (
        BilinearForm,
        DiscontinuousLagrangeSpace,
        LocalIntersectionIntegralBilinearForm,
        LocalIPDGBoundaryPenaltyIntegrand,
        MatrixOperator,
        make_element_sparsity_pattern,
    )

    dd_grid = _make_dd_grid()
    grid = dd_grid.local_grid(0)
    space = DiscontinuousLagrangeSpace(grid, order=1)
    boundary_info = dd_grid.macro_based_boundary_info(0, AllDirichletBoundaryInfo(grid))
    alive = weakref.ref(boundary_info)

    form = BilinearForm(grid)
    form += (
        LocalIntersectionIntegralBilinearForm(
            LocalIPDGBoundaryPenaltyIntegrand(16.0, _identity(grid))
        ),
        ApplyOnCustomBoundaryIntersections(grid, boundary_info, DirichletBoundary()),
    )
    del boundary_info
    gc.collect()
    assert alive() is not None

    operator = MatrixOperator(
        grid,
        source_space=space,
        range_space=space,
        sparsity_pattern=make_element_sparsity_pattern(space),
    )
    if use_append:
        operator.append(form)
    else:
        operator += form
    del form
    gc.collect()
    assert alive() is not None
    operator.assemble()


@pytest.mark.parametrize("element_type", (Cube(), Simplex()))
def test_leaf_factories_accept_the_logging_prefix_by_position(element_type):
    from dune.gdt import (
        LocalIPDGBoundaryPenaltyIntegrand,
        LocalIPDGInnerPenaltyIntegrand,
        LocalLaplaceIPDGDirichletCouplingIntegrand,
        LocalLaplaceIPDGInnerCouplingIntegrand,
    )

    grid = make_cube_grid(Dim(2), element_type, [0, 0], [1, 1], [2, 2])
    weight = _identity(grid)
    for args in (("prefix",), (LeafIntersection(),), (LeafIntersection(), "prefix")):
        LocalIPDGBoundaryPenaltyIntegrand(16.0, weight, *args)
        LocalIPDGInnerPenaltyIntegrand(16.0, weight, *args)
        LocalLaplaceIPDGDirichletCouplingIntegrand(1.0, weight, *args)
        LocalLaplaceIPDGDirichletCouplingIntegrand(1.0, weight, GF(grid, 0.0), *args)
        LocalLaplaceIPDGInnerCouplingIntegrand(1.0, weight, weight, *args)


@pytest.mark.parametrize("subdomain", (0, 1))
def test_interpolate_coarse_basis(subdomain):
    from dune.gdt import ContinuousLagrangeSpace, interpolate_coarse_basis

    dd_grid = _make_dd_grid()
    basis = [np.array(v) for v in interpolate_coarse_basis(dd_grid, subdomain)]

    space = ContinuousLagrangeSpace(dd_grid.local_grid(subdomain), order=1)
    assert len(basis) == 4  # one for each vertex of the macro element
    assert all(len(v) == space.num_DoFs for v in basis)
    assert np.allclose(sum(basis), 1)
    assert all(np.isclose(v.min(), 0) and np.isclose(v.max(), 1) for v in basis)


@pytest.mark.parametrize("subdomains", (None, (1,), iter([1])))
def test_visualize_discrete_functions_on_dd_grid(monkeypatch, subdomains):
    dune_gdt = pytest.importorskip("dune.gdt", exc_type=ImportError)
    if not hasattr(dune_gdt, "visualize_discrete_functions_on_dd_grid"):
        pytest.skip("requires k3d")
    from dune.xt.common.vtk import plot

    plotted = {}

    def plot_all_subdomains(prefix, subdomains, color_attribute_name=None):
        plotted["files"] = [f"{prefix}_{ss}.vtu" for ss in subdomains]
        assert all(os.path.isfile(filename) for filename in plotted["files"])
        plotted["subdomains"] = list(subdomains)
        plotted["name"] = color_attribute_name

    monkeypatch.setattr(plot, "plot_all_subdomains", plot_all_subdomains)
    dd_grid = _make_dd_grid()
    spaces = [
        dune_gdt.ContinuousLagrangeSpace(dd_grid.local_grid(ss), order=1)
        for ss in (0, 1)
    ]
    functions = [dune_gdt.DiscreteFunction(space, name="u_h") for space in spaces]
    dune_gdt.visualize_discrete_functions_on_dd_grid(functions, dd_grid, subdomains)

    assert plotted["subdomains"] == ([0, 1] if subdomains is None else [1])
    assert plotted["name"] == "u_h"
    # the temporary files are removed afterwards
    assert not any(os.path.exists(filename) for filename in plotted["files"])


if __name__ == "__main__":
    from dune.xt.test.base import runmodule

    runmodule(__file__)
