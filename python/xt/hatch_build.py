# ~~~
# This file is part of the dune-gdt project:
#   https://github.com/dune-community/dune-gdt
# Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
# License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
#      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
#          with "runtime exception" (http://www.dune-project.org/license.html)
# Authors:
#   Felix Schindler (2017)
#   Rene Fritze     (2016, 2018)
# ~~~

# Hatchling hooks that supply what cannot be expressed declaratively in pyproject.toml:
#
#   * CustomMetadataHook supplies the build-time-dynamic `dependencies`. mpi4py is required only when the C++ bindings
#     were built against MPI; this is recorded as __have_mpi__ in the CMake-generated dune/xt/_version.py. We read that
#     file directly instead of importing dune.xt, which would pull in metis and the compiled extension modules;
#     _version.py contains only literal assignments, so it is parsed rather than executed.
#   * CustomBuildHook forces a platform (non-pure) wheel. The package ships pre-built .so extensions and is passed
#     through `auditwheel repair`, which rejects pure py3-none-any wheels. hatchling exposes no declarative option for
#     this, so we set the build-data flags here: pure_python=False (Root-Is-Purelib: false) and infer_tag=True (stamp
#     the building interpreter's platform tag, e.g. cp313-cp313-linux_x86_64, instead of py3-none-any).

import ast
from pathlib import Path

from hatchling.builders.hooks.plugin.interface import BuildHookInterface
from hatchling.metadata.plugin.interface import MetadataHookInterface


def _read_constants(path):
    """Return the module-level `name = <literal>` assignments of a Python file without executing it."""
    return {
        node.targets[0].id: ast.literal_eval(node.value)
        for node in ast.parse(path.read_text(encoding="utf-8")).body
        if isinstance(node, ast.Assign)
    }


class CustomMetadataHook(MetadataHookInterface):
    def update(self, metadata):
        _version = _read_constants(Path(self.root) / "dune" / "xt" / "_version.py")

        dependencies = ["ipython", "numpy", "scipy"]
        if _version["__have_mpi__"]:
            dependencies.append("mpi4py")
        metadata["dependencies"] = dependencies


class CustomBuildHook(BuildHookInterface):
    def initialize(self, version, build_data):
        build_data["pure_python"] = False
        build_data["infer_tag"] = True
