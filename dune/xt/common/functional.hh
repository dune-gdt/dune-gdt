// This file is part of the dune-gdt project:
//   https://github.com/dune-gdt/dune-gdt
// Copyright 2009-2021 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   René Fritze (2026)

#ifndef DUNE_XT_COMMON_FUNCTIONAL_HH
#define DUNE_XT_COMMON_FUNCTIONAL_HH

namespace Dune::XT::Common {


/**
 * \brief Callable that accepts any arguments, does nothing and returns void.
 *
 * Use this for mandatory callbacks that have nothing to do, e.g. the prepare and finalize arguments of
 * Grid::Walker::append() or the post_bind argument of the generic functions and integrands.
 */
inline constexpr auto do_nothing = [](auto&&...) { /* intentionally empty */ };


} // namespace Dune::XT::Common

#endif // DUNE_XT_COMMON_FUNCTIONAL_HH
