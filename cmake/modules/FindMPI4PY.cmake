# ~~~
# This file is part of the dune-xt project:
#   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
# Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
# License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
#      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
#          with "runtime exception" (http://www.dune-project.org/license.html)
# Authors:
#   René Fritze    (2018 - 2020)
#   Tobias Leibner (2018 - 2020)
#
# * FindMPI4PY Find the C headers of mpi4py. This module defines: MPI4PY_INCLUDE_DIR, where to find mpi4py/mpi4py.h, and
#   MPI4PY_FOUND
# ~~~

# Uses the mpi4py of the Python interpreter, if there is one. Otherwise, the headers of a copy in the build directory
# are used, which uv installs there. Only the headers: the mpi4py which the bindings import at runtime is the one in the
# environment they run in, see the `mpi` dependency groups in python/{xt,gdt}/pyproject.toml. Both have to have the same
# major version.
if(NOT MPI4PY_INCLUDE_DIR)
  set(_mpi4py_target_dir "${CMAKE_BINARY_DIR}/mpi4py")
  set(_mpi4py_include_command ${CMAKE_COMMAND} -E env --modify "PYTHONPATH=path_list_append:${_mpi4py_target_dir}"
                              ${Python_EXECUTABLE} -c "print(__import__('mpi4py').get_include())")
  execute_process(
    COMMAND ${_mpi4py_include_command}
    OUTPUT_VARIABLE _mpi4py_include_dir
    RESULT_VARIABLE _mpi4py_result
    ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT _mpi4py_result EQUAL 0)
    find_program(UV_EXECUTABLE uv)
    if(UV_EXECUTABLE)
      message(STATUS "Installing mpi4py into ${_mpi4py_target_dir}")
      execute_process(COMMAND ${UV_EXECUTABLE} pip install --python ${Python_EXECUTABLE} --target ${_mpi4py_target_dir}
                              "mpi4py>=4,<5")
      execute_process(
        COMMAND ${_mpi4py_include_command}
        OUTPUT_VARIABLE _mpi4py_include_dir
        RESULT_VARIABLE _mpi4py_result
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
  endif()
  if(_mpi4py_result EQUAL 0)
    set(MPI4PY_INCLUDE_DIR
        "${_mpi4py_include_dir}"
        CACHE PATH "Directory which contains mpi4py/mpi4py.h")
  endif()
  unset(_mpi4py_target_dir)
  unset(_mpi4py_include_command)
  unset(_mpi4py_include_dir)
  unset(_mpi4py_result)
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(MPI4PY DEFAULT_MSG MPI4PY_INCLUDE_DIR)
