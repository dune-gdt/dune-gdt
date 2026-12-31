// This file is part of the dune-xt project:
//   https://zivgitlab.uni-muenster.de/ag-ohlberger/dune-community/dune-xt
// Copyright 2009-2021 dune-xt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2014 - 2018, 2020)
//   René Fritze     (2012 - 2020)
//   Tobias Leibner  (2016, 2018 - 2020)

/// \file
/// \brief Type traits and type-introspection helpers (type names, smart-pointer/matrix/vector detection, field traits).

#ifndef DUNE_XT_COMMON_TYPE_TRAITS_HH
#define DUNE_XT_COMMON_TYPE_TRAITS_HH

#ifdef __GNUC__
#  include <cxxabi.h>
#endif

#include <complex>
#include <cstdlib>
#include <memory>
#include <string>
#include <type_traits>
#include <iostream>

#include <dune/common/bigunsignedint.hh>
#include <dune/common/typetraits.hh>

#include <dune/xt/common/exceptions.hh>

/** use this to define Typename specializations in the GLOBAL namespace ONLY **/
#define DUNE_XT_COMMON_TYPENAME(NAME)                                                                                  \
  namespace Dune {                                                                                                     \
  namespace XT {                                                                                                       \
  namespace Common {                                                                                                   \
  template <>                                                                                                          \
  struct Typename<NAME>                                                                                                \
  {                                                                                                                    \
    static std::string value(bool /*fail_wo_typeid*/ = false)                                                          \
    {                                                                                                                  \
      return #NAME;                                                                                                    \
    }                                                                                                                  \
  };                                                                                                                   \
  }                                                                                                                    \
  }                                                                                                                    \
  }

/**
 * \brief Helper macro to be used before DXTC_has_typedef.
 * \see   DXTC_has_typedef
 *
 *        Taken from
 *        http://stackoverflow.com/questions/7834226/detecting-typedef-at-compile-time-template-metaprogramming
 */
#define DXTC_has_typedef_initialize_once(tpdef)                                                                        \
  template <typename T_local>                                                                                          \
  struct DXTC_has_typedef_helper_##tpdef                                                                               \
  {                                                                                                                    \
    template <typename TT_local>                                                                                       \
    struct void_                                                                                                       \
    {                                                                                                                  \
      using type = void;                                                                                               \
    };                                                                                                                 \
                                                                                                                       \
    template <typename TT_local, typename = void>                                                                      \
    struct helper                                                                                                      \
    {                                                                                                                  \
      static constexpr bool value = false;                                                                             \
    };                                                                                                                 \
                                                                                                                       \
    template <typename TT_local>                                                                                       \
    struct helper<TT_local, typename void_<typename TT_local::tpdef>::type>                                            \
    {                                                                                                                  \
      static constexpr bool value = true;                                                                              \
    };                                                                                                                 \
                                                                                                                       \
    static constexpr bool value = helper<T_local>::value;                                                              \
  }

/**
  * \brief Macro to statically check a type for a typedef.
  *
  *        To check if a type Foo defines a typedef Bar, put this code somewhere, where a generated helper struct
  *        may be defined (obviously only once for each using ` = name!, note the trailing;`!):
\code
DXTC_has_typedef_initialize_once(Bar);
\endcode
  *        You can then check for Bar (this will give you a static constexpr bool):
\code
DXTC_has_typedef(Bar)< Foo >::value
\endcode
  */
#define DXTC_has_typedef(tpdf) DXTC_has_typedef_helper_##tpdf

/**
 * \brief Helper macro to be used before DXTC_has_static_member.
 *
 *        Taken from http://stackoverflow.com/questions/11927032/sfinae-check-for-static-member-using-decltype
 */
#define DXTC_has_static_member_initialize_once(mmbr)                                                                   \
  template <class T_local>                                                                                             \
  struct DXTC_has_static_member_helper_##mmbr                                                                          \
  {                                                                                                                    \
    template <class TT_local,                                                                                          \
              class = typename std::enable_if<!std::is_member_pointer<decltype(&TT_local::mmbr)>::value>::type>        \
    static std::true_type helper(int);                                                                                 \
                                                                                                                       \
    template <class>                                                                                                   \
    static std::false_type helper(...);                                                                                \
                                                                                                                       \
    static constexpr bool value = decltype(helper<T_local>(0))::value;                                                 \
  }

/**
  * \brief Macro to statically check a class or struct for a static member.
  *
  *        To check if a class or struct Foo has a static member bar, put this code somewhere, where a generated helper
  *        struct may be defined (obviously only once for each member name!, note the trailing `;`!):
\code
DXTC_has_static_member_initialize_once(bar);
\endcode
  *        You can then check for bar (this will give you a static constexpr bool):
\code
DXTC_has_static_member(bar)< Foo >::value
\endcode
  */
#define DXTC_has_static_member(mmbr) DXTC_has_static_member_helper_##mmbr


/**
 * \brief Helper macro to be used before DXTC_has_method.
 *
 *        Inspired by https://stackoverflow.com/questions/40329684/sfinae-c-method-check
 */
#define DXTC_has_method_initialize_once(mthd_nm)                                                                       \
  template <class T_local>                                                                                             \
  struct DXTC_has_method_helper_##mthd_nm                                                                              \
  {                                                                                                                    \
    template <class TT_local>                                                                                          \
    static std::true_type helper(decltype(&TT_local::mthd_nm));                                                        \
                                                                                                                       \
    template <class>                                                                                                   \
    static std::false_type helper(...);                                                                                \
                                                                                                                       \
    static constexpr bool value = decltype(helper<T_local>(0))::value;                                                 \
  }


/**
  * \brief Macro to statically check a class or struct for a method.
  *
  *        To check if a class or struct Foo has a method bar, put this code somewhere, where a generated helper
  *        struct may be defined (obviously only once for each method name!, note the trailing `;`!):
\code
DXTC_has_method_initialize_once(bar);
\endcode
  *        You can then check for bar (this will give you a static constexpr bool):
\code
DXTC_has_method(bar)< Foo >::value
\endcode
  */
#define DXTC_has_method(mthd_nm) DXTC_has_method_helper_##mthd_nm


namespace Dune {


// forward

template <class K, int SIZE>
class FieldVector;

template <class K, int ROWS, int COLS>
class FieldMatrix;


namespace XT::Common {


// forward

template <class K, int SIZE>
class FieldVector;

template <class K, int ROWS, int COLS>
class FieldMatrix;

template <class VecType>
struct VectorAbstraction;

template <class MatType>
struct MatrixAbstraction;


//! turns a compiler-mangled type name into a human-readable one (where supported by the compiler), returns the given
//! name if that fails
inline std::string demangle_typename(const std::string& mangled_name)
{
#ifdef __GNUC__
  // the returned buffer is allocated with malloc
  const auto free_buffer = [](char* buffer) { std::free(buffer); };
  const std::unique_ptr<char, decltype(free_buffer)> demangled_name(
      abi::__cxa_demangle(mangled_name.c_str(), nullptr, nullptr, nullptr), free_buffer);
  return demangled_name ? std::string(demangled_name.get()) : mangled_name;
#else // ifdef __GNUC__
  return mangled_name;
#endif // ifdef __GNUC__
}


//! demangles typeid
template <class T>
std::string demangled_type_id(T& obj)
{
  return demangle_typename(typeid(obj).name());
} // demangled_type_id

constexpr size_t default_max_highlight_level{1000};
//! create output for demangled typeid
template <class T>
void real_type_id(T& obj, const std::string& name = "", size_t maxlevel = default_max_highlight_level)
{
  std::cout << name << (name.empty() ? "" : "'s type is ") << highlight_template(demangled_type_id(obj), maxlevel)
            << std::endl;
}


//! an extensible mechanism to assign "cleartext" names to types
template <typename T>
struct Typename
{
  static std::string value([[maybe_unused]] bool fail_wo_typeid = false)
  {
#if defined(__GNUC__) && defined(__GXX_RTTI)
    return demangle_typename(typeid(T).name());
#else
    if (fail_wo_typeid)
      DUNE_THROW(InvalidStateException, "typeid translation requested to fail with missing rtti");
    return "unknown";
#endif
  }
};

//! returns the cleartext name (via Typename) of the type of the given object
template <class T>
std::string get_typename(const T&)
{
  return Typename<T>::value();
}

//! returns the cleartext type name of the given object with any template arguments stripped off
template <class T>
std::string get_template_basename(const T&)
{
  const auto str = Typename<T>::value();
  const auto r = str.find("<");
  return str.substr(0, r);
}

//! trait whose value is true iff T is a std::unique_ptr, std::shared_ptr or std::weak_ptr
template <class T>
struct is_smart_ptr
{
  static constexpr bool value = std::is_same<std::unique_ptr<typename T::element_type>, T>::value
                                || std::is_same<std::shared_ptr<typename T::element_type>, T>::value
                                || std::is_same<std::weak_ptr<typename T::element_type>, T>::value;
  using type = T;
};


//! dereferences smart pointers and raw pointers to their pointee, and returns other types unchanged
template <class T, class = void>
struct PtrCaller
{
  static T& call(T& ptr)
  {
    return ptr;
  }
};

template <class T>
struct PtrCaller<T, typename std::enable_if<is_smart_ptr<T>::value || std::is_pointer<T>::value>::type>
{
  static typename T::element_type& call(T& ptr)
  {
    return *ptr;
  }
};


//! gcc < 4.8 fires a static-assert if std::hash< T > () isn't implemented
#if __GNUC__ == 4 && (__GNUC_MINOR__ < 8)
template <typename>
struct is_hashable : std::false_type
{};
#else
//! implementation from https://gcc.gnu.org/ml/libstdc++/2013-03/msg00027.html
template <typename, typename = void>
struct is_hashable : std::false_type
{};

template <typename T>
struct is_hashable<T, typename std::enable_if<!!sizeof(std::declval<std::hash<T>>()(std::declval<T>()))>::type>
  : std::true_type
{};
#endif


//! trait whose value is true iff objects of type _Tp can be streamed into a std::ostream
// from https://github.com/mnafees/cpp_utils/blob/master/is_printable/is_printable.hpp
template <typename _Tp, typename dummy = void>
struct is_printable : std::false_type
{};

template <typename _Tp>
struct is_printable<
    _Tp,
    typename std::enable_if_t<
        std::is_same<std::remove_reference_t<decltype(std::cout << std::declval<_Tp>())>, std::ostream>::value>>
  : std::true_type
{};


//! trait whose value is true iff T is a std::complex<...>
template <class T>
struct is_complex : public std::false_type
{};

template <class T>
struct is_complex<std::complex<T>> : public std::true_type
{};


/**
 * \brief Trait whose value is true iff \a Args is a single argument that, ignoring cv- and reference-qualifiers, is \a
 *        Self.
 *
 * This is used to constrain perfect-forwarding constructors of the form
 * \code
 *   template <class... Args>
 *   explicit C(Args&&... args);
 * \endcode
 * Such a constructor is a better match than the copy/move constructor for non-const lvalues of type \a C and would
 * therefore silently hijack copy construction. Guarding it with \ref require_not_self_t disables the forwarding
 * constructor exactly in the copy/move case (see there for the recommended spelling).
 */
template <class Self, class... Args>
struct is_self : std::false_type
{};

template <class Self, class Arg>
struct is_self<Self, Arg> : std::is_same<Self, std::decay_t<Arg>>
{};

template <class Self, class... Args>
inline constexpr bool is_self_v = is_self<Self, Args...>::value;

namespace internal {

// SFINAE helper: ::type only exists when \a condition is true. This is a hand-rolled, single-purpose substitute for
// std::enable_if used by require_t / require_not_self_t below. It exists so the constraints below read as an intent
// ("require ...") rather than as a generic std::enable_if expression (concepts would be the natural tool here, but the
// code base targets C++17).
template <bool condition>
struct require_impl
{};

template <>
struct require_impl<true>
{
  using type = void;
};

} // namespace internal

//! Alias that is well-formed (and equal to void) iff \a condition holds, and ill-formed (SFINAE) otherwise.
template <bool condition>
using require_t = typename internal::require_impl<condition>::type;

/**
 * \brief SFINAE alias to constrain a perfect-forwarding constructor of \a Self so that it does not hijack copy/move
 *        construction (see \ref is_self).
 *
 * Use it as the defaulted template argument of the constructor:
 * \code
 *   template <class... Args, typename = Common::require_not_self_t<C, Args...>>
 *   explicit C(Args&&... args);
 * \endcode
 * The alias is well-formed (and equal to void) unless \a Args is a single argument that, ignoring cv-ref qualifiers, is
 * \a Self, in which case substitution fails and the forwarding constructor is removed from overload resolution.
 */
template <class Self, class... Args>
using require_not_self_t = require_t<!is_self_v<Self, Args...>>;


//! like std::is_arithmetic, but additionally treats Dune::bigunsignedint as arithmetic
template <class T>
struct is_arithmetic : public std::is_arithmetic<T>
{};

template <int k>
struct is_arithmetic<Dune::bigunsignedint<k>> : public std::true_type
{};


//! trait whose value is true iff T is a Dune or dune-xt FieldVector
template <class T>
struct is_field_vector : std::false_type
{};

template <class K, int SIZE>
struct is_field_vector<Dune::FieldVector<K, SIZE>> : std::true_type
{};

template <class K, int SIZE>
struct is_field_vector<Dune::XT::Common::FieldVector<K, SIZE>> : std::true_type
{};


//! trait whose value is true iff T is a Dune or dune-xt FieldMatrix
template <class T>
struct is_field_matrix : std::false_type
{};

template <class K, int ROWS, int COLS>
struct is_field_matrix<Dune::FieldMatrix<K, ROWS, COLS>> : std::true_type
{};

template <class K, int ROWS, int COLS>
struct is_field_matrix<Dune::XT::Common::FieldMatrix<K, ROWS, COLS>> : std::true_type
{};


namespace internal {


template <class M>
struct is_matrix_helper
{
  DXTC_has_static_member_initialize_once(is_matrix);
  static constexpr bool is_candidate = DXTC_has_static_member(is_matrix)<MatrixAbstraction<M>>::value;
}; // struct is_matrix_helper


template <class V>
struct is_vector_helper
{
  DXTC_has_static_member_initialize_once(is_vector);
  static constexpr bool is_candidate = DXTC_has_static_member(is_vector)<VectorAbstraction<V>>::value;
}; // struct is_vector_helper


} // namespace internal


//! trait whose value is true iff T is a matrix type known to MatrixAbstraction
template <class T, bool candidate = internal::is_matrix_helper<T>::is_candidate>
struct is_matrix
{
  static constexpr bool value = MatrixAbstraction<T>::is_matrix;
};

template <class T>
struct is_matrix<T, false> : public std::false_type
{};


//! trait whose value is true iff T is a vector type known to VectorAbstraction
template <class T, bool candidate = internal::is_vector_helper<T>::is_candidate>
struct is_vector
{
  static constexpr bool value = VectorAbstraction<T>::is_vector;
};

template <class T>
struct is_vector<T, false> : public std::false_type
{};


//! provides the field, real and complex type associated with a (possibly complex) arithmetic type T
template <class T>
struct field_traits
{
  static_assert(is_arithmetic<T>::value, "If you think otherwise, specialize this class!");
  using field_type = T;
  using real_type = T;
  using complex_type = std::complex<T>;
};

template <class T>
struct field_traits<const T> : public field_traits<T>
{};

template <class T>
struct field_traits<T&> : public field_traits<T>
{};

template <class T>
struct field_traits<const T&> : public field_traits<T>
{};

template <class T>
struct field_traits<std::complex<T>>
{
  static_assert(is_arithmetic<T>::value, "If you think otherwise, specialize this class!");
  using field_type = std::complex<T>;
  using real_type = T;
  using complex_type = std::complex<T>;
};

template <class T>
using field_t = typename field_traits<T>::field_type;

template <class T>
using real_t = typename field_traits<T>::real_type;

template <class T>
using complex_t = typename field_traits<T>::complex_type;

//! creates a real number from real and imaginary parts, throwing if the imaginary part is non-zero
template <class T>
T create_real_or_complex_number(const std::enable_if_t<std::is_arithmetic<T>::value, real_t<T>> real_part,
                                const real_t<T> imag_part)
{
  const double minimal_imaginary_abs{1e-15};
  DUNE_THROW_IF(std::abs(imag_part) > minimal_imaginary_abs,
                Dune::MathError,
                "You are trying to create a real number with non-zero imaginary part!");
  return real_part;
}

//! creates a complex number from the given real and imaginary parts
template <class T>
T create_real_or_complex_number(const std::enable_if_t<is_complex<T>::value, real_t<T>> real_part,
                                const real_t<T> imag_part)
{
  return T(real_part, imag_part);
}

//! provides the result type of adding values of types L and R
template <class L, class R>
struct plus_promotion
{
  using type = decltype(std::declval<L>() + std::declval<R>());
};

//! provides the result type of multiplying values of types L and R
template <class L, class R>
struct multiplication_promotion
{
  using type = decltype(std::declval<L>() * std::declval<R>());
};

template <class L, class R>
using multiplication_promoted_t = typename multiplication_promotion<L, R>::type;


/**
 * To be used e.g. with AlwaysFalse:
\code
enum class Switch
{
case_1,
case_2,
};

template <Switch important_switch>
struct do_something
{
  static_assert(AlwaysFalse<typename dependent<Switch>::_typename<important_switch>::type>::value,
                "Not Implemented for this case!");
};

template <>
struct do_something<Switch::case_1>
{
  // ...
};
\endcode
 */
template <typename T>
struct dependent
{
  template <T S>
  struct _typename
  {
    using type = void;
  };
};


//! provides a sensible default value for K (0 for numbers, a default-constructed K otherwise)
template <class K, bool is_number = (is_arithmetic<K>::value || is_complex<K>::value)>
struct suitable_default
{
  static K value()
  {
    return 0;
  }
};

template <class K>
struct suitable_default<K, false>
{
  static K value()
  {
    return K();
  }
};


//! enums for matrix algorithms
enum class StorageLayout
{
  dense_row_major,
  dense_column_major,
  csr,
  csc,
  other
};

//! sparsity pattern of a matrix, used to select specialized matrix algorithms
enum class MatrixPattern
{
  dense,
  upper_triangular,
  lower_triangular,
  tridiagonal,
  diagonal
};

//! whether a matrix algorithm should operate on the matrix or its transpose
enum class Transpose
{
  no,
  yes
};


} // namespace XT::Common
} // namespace Dune


DUNE_XT_COMMON_TYPENAME(int)
DUNE_XT_COMMON_TYPENAME(double)
DUNE_XT_COMMON_TYPENAME(float)
DUNE_XT_COMMON_TYPENAME(long)
DUNE_XT_COMMON_TYPENAME(unsigned int)
DUNE_XT_COMMON_TYPENAME(unsigned long)
DUNE_XT_COMMON_TYPENAME(char)

#endif // DUNE_XT_COMMON_TYPE_TRAITS_HH
