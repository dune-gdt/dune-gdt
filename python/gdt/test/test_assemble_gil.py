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
"""#466: assemble() releases the GIL, so integrands which call back into Python have to reacquire it.

The vectorized local integrals create numpy arrays in C++ and are thus the sharpest check: without the GIL they crash,
and if assemble(parallel=True) held it, the worker threads would wait for it forever.
"""

import numpy as np
import pytest

from dune.xt.grid import Cube, Dim, make_cube_grid
from dune.xt.functions import GridFunction as GF

parallel_or_not = pytest.mark.parametrize("parallel", [False, True])


@pytest.fixture
def grid():
    return make_cube_grid(
        Dim(1), Cube(), lower_left=[0], upper_right=[1], num_elements=[16]
    )


@pytest.fixture
def space(grid):
    from dune.gdt import DiscontinuousLagrangeSpace

    return DiscontinuousLagrangeSpace(grid, order=0)


def _operator(grid, space, local_form):
    from dune.gdt import BilinearForm, MatrixOperator, make_element_sparsity_pattern

    form = BilinearForm(grid)
    form += local_form
    op = MatrixOperator(
        grid,
        source_space=space,
        range_space=space,
        sparsity_pattern=make_element_sparsity_pattern(space),
    )
    op.append(form)
    return op


def _mass_operator(grid, space):
    from dune.gdt import LocalElementIntegralBilinearForm, LocalElementProductIntegrand

    return _operator(
        grid,
        space,
        LocalElementIntegralBilinearForm(LocalElementProductIntegrand(GF(grid, 1))),
    )


@parallel_or_not
def test_operator_with_vectorized_python_integrand(grid, space, parallel):
    from dune.gdt import VectorizedLocalElementIntegralBilinearForm

    def integrand(element, points, test_basis, ansatz_basis, mu):
        return np.ones((len(points), 1, 1))

    op = _operator(
        grid, space, VectorizedLocalElementIntegralBilinearForm(grid, integrand, 0)
    )
    op.assemble(parallel=parallel)
    # the P0 basis is constant one, so this is the mass matrix: the element volumes on the diagonal
    assert np.allclose(
        [op.matrix.get_entry(ii, ii) for ii in range(space.num_DoFs)], 1 / 16
    )


@parallel_or_not
def test_functional_with_vectorized_python_integrand(grid, space, parallel):
    from dune.gdt import VectorFunctional, VectorizedLocalElementIntegralFunctional

    def integrand(element, points, basis, mu):
        return np.ones((len(points), 1))

    functional = VectorFunctional(grid, source_space=space)
    functional += VectorizedLocalElementIntegralFunctional(grid, integrand, 0)
    functional.assemble(parallel=parallel)
    assert np.allclose(np.array(functional.vector), 1 / 16)


def test_lincomb_operator_assembles_its_operators(grid, space):
    lhs, rhs = _mass_operator(grid, space), _mass_operator(grid, space)
    # assemble() used to be bound as if it returned a reference to an operator
    assert (lhs + rhs).assemble() is None
    for op in (lhs, rhs):
        assert op.matrix.get_entry(0, 0) == pytest.approx(1 / 16)


if __name__ == "__main__":
    from dune.xt.test.base import runmodule

    runmodule(__file__)
