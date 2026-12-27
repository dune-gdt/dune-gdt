// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2026 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze (2026)

#include "config.h"

#include <limits>

#include <pybind11/pybind11.h>

#include <dune/xt/common/exceptions.hh>
#include <dune/xt/common/parallel/threadmanager.hh>


PYBIND11_MODULE(_common_threadmanager, m)
{
  using namespace Dune;
  using pybind11::operator""_a;

  m.def(
      "max_threads",
      []() { return XT::Common::threadManager().max_threads(); },
      "The number of threads a parallel grid walk is distributed to (1 by default).");
  m.def(
      "set_max_threads",
      [](const size_t count) {
        DUNE_THROW_IF(count == 0 || count > static_cast<size_t>(std::numeric_limits<int>::max()),
                      XT::Common::Exceptions::wrong_input_given,
                      "count has to be at least 1 and to fit into an int, is " << count << "!");
        XT::Common::threadManager().set_max_threads(count);
      },
      "count"_a,
      "Sets the number of threads a parallel grid walk is distributed to. This applies to assemble(parallel=True) and "
      "walk(parallel=True), as well as to everything which always walks the grid in parallel, such as "
      "Operator.apply() or BilinearForm.apply2(). Not to be called while a grid walk is running.\n\n"
      "Python callbacks are then called from several threads: state which is shared between them, such as a value "
      "stored in post_bind and read in evaluate of a GenericGridFunction, has to be kept per thread, for instance in a "
      "dict with threading.get_ident() as key. threading.local() does not work.");
}
