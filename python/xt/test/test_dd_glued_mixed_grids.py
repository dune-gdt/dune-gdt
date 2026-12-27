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

# DD grids with a macro grid of cubes and local grids of simplices

import gc

import pytest

from dune.xt.grid import (
    AllDirichletBoundaryInfo,
    Cube,
    Dim,
    Simplex,
    make_cube_dd_grid,
    make_cube_grid,
)


@pytest.fixture
def macro_grid():
    return make_cube_grid(
        Dim(2), Cube(), lower_left=[0, 0], upper_right=[2, 1], num_elements=[2, 1]
    )


def test_subdomains_are_triangulated(macro_grid):
    dd_grid = make_cube_dd_grid(macro_grid, Simplex(), num_refinements=1)
    assert dd_grid.dimension == 2
    assert dd_grid.num_subdomains == 2
    assert sorted(dd_grid.boundary_subdomains) == [0, 1]
    assert dd_grid.neighbors(0) == [1]

    cubes = make_cube_dd_grid(macro_grid, Cube(), num_refinements=1)
    for ss in range(dd_grid.num_subdomains):
        simplicial_grid = dd_grid.local_grid(ss)
        assert type(simplicial_grid) is not type(cubes.local_grid(ss))
        # triangles have the additional diagonals as edges
        num_vertices, num_edges, num_elements = (
            simplicial_grid.size(codim) for codim in (2, 1, 0)
        )
        assert num_vertices - num_edges + num_elements == 1
        assert num_elements >= 2


def test_coupling_grid(macro_grid):
    coupling_grid = make_cube_dd_grid(macro_grid, Simplex(), 1).coupling_grid(0, 1)
    gc.collect()  # the coupling grid keeps the temporary DD grid alive
    assert coupling_grid.dimension == 2


def test_macro_based_boundary_info(macro_grid):
    dd_grid = make_cube_dd_grid(macro_grid, Simplex())
    boundary_info = dd_grid.macro_based_boundary_info(
        0, AllDirichletBoundaryInfo(macro_grid)
    )
    assert boundary_info is not None


if __name__ == "__main__":
    from dune.xt.test.base import runmodule

    runmodule(__file__)
