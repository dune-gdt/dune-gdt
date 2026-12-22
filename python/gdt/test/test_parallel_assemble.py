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
"""assemble(parallel=True) uses the number of threads given by dune.xt.common.set_max_threads()."""

import threading
import time

import numpy as np
import pytest

from dune.xt.common import DuneError, max_threads, set_max_threads
from dune.xt.functions import GenericGridFunction
from dune.xt.functions import GridFunction as GF
from dune.xt.grid import Cube, Dim, make_cube_grid


@pytest.fixture
def four_threads():
    previous = max_threads()
    set_max_threads(4)
    yield
    set_max_threads(previous)


def _grid(num_elements):
    return make_cube_grid(
        Dim(1), Cube(), lower_left=[0], upper_right=[1], num_elements=[num_elements]
    )


def _laplace_operator(grid, space):
    from dune.gdt import (
        BilinearForm,
        LocalElementIntegralBilinearForm,
        LocalLaplaceIntegrand,
        MatrixOperator,
        make_element_sparsity_pattern,
    )

    form = BilinearForm(grid)
    form += LocalElementIntegralBilinearForm(
        LocalLaplaceIntegrand(GF(grid, 1, dim_range=(Dim(1), Dim(1))))
    )
    op = MatrixOperator(
        grid,
        source_space=space,
        range_space=space,
        sparsity_pattern=make_element_sparsity_pattern(space),
    )
    op.append(form)
    return op


def test_number_of_threads():
    previous = max_threads()
    assert previous >= 1
    try:
        set_max_threads(3)
        assert max_threads() == 3
        for wrong_count in (0, 2**31):
            with pytest.raises(DuneError):
                set_max_threads(wrong_count)
        assert max_threads() == 3
    finally:
        set_max_threads(previous)


def test_parallel_and_serial_assembly_agree(four_threads):
    from dune.gdt import ContinuousLagrangeSpace

    # neighboring elements share DoFs, so the threads write to the same rows at the partition boundaries
    grid = _grid(2000)
    space = ContinuousLagrangeSpace(grid, order=1)
    serial = _laplace_operator(grid, space)
    serial.assemble(parallel=False)
    for _ in range(10):
        parallel = _laplace_operator(grid, space)
        parallel.assemble(parallel=True)
        assert (parallel.matrix - serial.matrix).sup_norm() < 1e-8


def test_python_integrand_is_called_from_several_threads(four_threads):
    from dune.gdt import (
        DiscontinuousLagrangeSpace,
        VectorFunctional,
        VectorizedLocalElementIntegralFunctional,
    )

    thread_ids = set()

    def integrand(element, points, basis, mu):
        thread_ids.add(threading.get_ident())
        # releases the GIL, so the other threads get their share
        time.sleep(1e-3)
        return np.ones((len(points), 1))

    grid = _grid(200)
    space = DiscontinuousLagrangeSpace(grid, order=0)
    functional = VectorFunctional(grid, source_space=space)
    functional += VectorizedLocalElementIntegralFunctional(grid, integrand, 0)
    functional.assemble(parallel=True)
    assert np.allclose(np.array(functional.vector), 1 / 200)
    assert len(thread_ids) > 1


def test_state_per_thread_in_generic_grid_function(four_threads):
    from dune.gdt import (
        BilinearForm,
        LocalElementIntegralBilinearForm,
        LocalElementProductIntegrand,
    )

    # keeping a single value for all threads instead gives a wrong result
    centers = {}

    def post_bind(element):
        centers[threading.get_ident()] = np.array(element.center)[0]

    grid = _grid(400)
    weight = GenericGridFunction(
        grid,
        order=0,
        post_bind=post_bind,
        evaluate=lambda x, mu: [centers[threading.get_ident()]],
        dim_range=Dim(1),
    )
    form = BilinearForm(grid)
    form += LocalElementIntegralBilinearForm(
        LocalElementProductIntegrand(GF(grid, weight))
    )
    one = GF(grid, 1.0)
    for _ in range(10):
        assert abs(form.apply2(one, one) - 0.5) < 1e-10


if __name__ == "__main__":
    from dune.xt.test.base import runmodule

    runmodule(__file__)
