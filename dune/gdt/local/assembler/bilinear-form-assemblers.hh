// This file is part of the dune-gdt project:
//   https://github.com/dune-community/dune-gdt
// Copyright 2010-2018 dune-gdt developers and contributors. All rights reserved.
// License: Dual licensed as BSD 2-Clause License (http://opensource.org/licenses/BSD-2-Clause)
//      or  GPL-2.0+ (http://opensource.org/licenses/gpl-license)
//          with "runtime exception" (http://www.dune-project.org/license.html)
// Authors:
//   Felix Schindler (2018)
//   René Fritze     (2018)

/**
 * \file  bilinear-form-assemblers.hh
 * \brief Grid functors assembling local bilinear forms into a global matrix.
 **/
#ifndef DUNE_GDT_LOCAL_ASSEMBLER_TWO_FORM_ASSEMBLERS_HH
#define DUNE_GDT_LOCAL_ASSEMBLER_TWO_FORM_ASSEMBLERS_HH

#include <iterator>
#include <tuple>
#include <vector>

#include <dune/xt/grid/functors/interfaces.hh>
#include <dune/xt/la/container/matrix-interface.hh>

#include <dune/gdt/local/bilinear-forms/interfaces.hh>
#include <dune/gdt/spaces/interface.hh>
#include <dune/gdt/print.hh>

namespace Dune {
namespace GDT {
namespace internal {


/**
 * \brief COO staging buffer for the matrix assemblers below.
 *
 * Each assembler functor (and thus each thread, since the grid walker copies functors per thread) stages its
 * contributions here instead of scattering scalars into the global matrix under its entry locks (review A2/D2). The
 * walker calls finalize() on every functor copy sequentially after the walk, so the bulk of the scatter is merged
 * lock-free; buffers overflowing the size cap are flushed during the walk, where thread safety rests on the internal
 * locking of Matrix::add_to_entry.
 *
 * \attention The global matrix is only complete after finalize() has been called on every copy of the assembler
 * functor. Walker::walk() (and thus MatrixOperator::assemble()) takes care of that. If you use Walker::walk_range()
 *            directly, you have to call Walker::prepare() before and Walker::finalize() afterwards, contributions are
 *            silently lost otherwise. In particular, do not append further functors to the walker in between (this
 *            replaces the functor copies), and do not read the matrix in the finalize() of another functor (the order
 * in which a walker finalizes its functors does not have to match the order they were appended in).
 */
template <class Matrix>
class MatrixScatterBuffer
{
  static_assert(XT::LA::is_matrix<Matrix>::value);
  using FieldType = typename Matrix::ScalarType;

public:
  void stage(const size_t ii, const size_t jj, const FieldType& value, Matrix& matrix)
  {
    entries_.emplace_back(ii, jj, value);
    if (entries_.size() >= max_pending_entries)
      this->flush(matrix);
  }

  void flush(Matrix& matrix)
  {
    size_t num_applied = 0;
    try {
      for (const auto& [ii, jj, value] : entries_) {
        matrix.add_to_entry(ii, jj, value);
        ++num_applied;
      }
    } catch (...) {
      // e.g. due to an entry missing in the pattern: a repeated flush must not add the first ones again
      entries_.erase(entries_.begin(), std::next(entries_.begin(), num_applied));
      throw;
    }
    entries_.clear();
  }

private:
  //! bounds the memory held between flushes (~6 MiB at 24 bytes/entry)
  static constexpr size_t max_pending_entries = 1 << 18;

  std::vector<std::tuple<size_t, size_t, FieldType>> entries_;
}; // class MatrixScatterBuffer


} // namespace internal


template <class Matrix,
          class GridView,
          size_t t_r = 1,
          size_t t_rC = 1,
          class TR = double,
          class TGV = GridView,
          class AGV = GridView,
          size_t a_r = t_r,
          size_t a_rC = t_rC,
          class AR = TR>
/**
 * \brief Assembles a local element bilinear form into a global matrix while iterating over the grid elements.
 */
class LocalElementBilinearFormAssembler : public XT::Grid::ElementFunctor<GridView>
{
  static_assert(XT::LA::is_matrix<Matrix>::value, "");
  static_assert(XT::Grid::is_view<GridView>::value, "");

  using ThisType = LocalElementBilinearFormAssembler;
  using BaseType = XT::Grid::ElementFunctor<GridView>;

public:
  using typename BaseType::ElementType;
  using MatrixType = Matrix;
  using FieldType = typename MatrixType::ScalarType;
  using TestSpaceType = SpaceInterface<TGV, t_r, t_rC, TR>;
  using AnsatzSpaceType = SpaceInterface<AGV, a_r, a_rC, AR>;
  using LocalBilinearFormType = LocalElementBilinearFormInterface<ElementType, t_r, t_rC, TR, FieldType, a_r, a_rC, AR>;

  LocalElementBilinearFormAssembler(const TestSpaceType& test_space,
                                    const AnsatzSpaceType& ansatz_space,
                                    const LocalBilinearFormType& local_two_form,
                                    MatrixType& global_matrix,
                                    const XT::Common::Parameter& param = {},
                                    const std::string& logging_prefix = "",
                                    const std::array<bool, 3>& logging_state = XT::Common::default_logger_state())
    : BaseType(logging_prefix.empty() ? "ElementBilinearFormAssembler" : logging_prefix, logging_state)
    , test_space_(test_space.copy())
    , ansatz_space_(ansatz_space.copy())
    , local_bilinear_form_(local_two_form.copy())
    , global_matrix_(global_matrix)
    , param_(param)
    , scaling_(param_.has_key("matrixoperator.scaling") ? param_.get("matrixoperator.scaling").at(0) : 1.)
    , local_matrix_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , global_test_indices_(test_space_->mapper().max_local_size())
    , global_ansatz_indices_(ansatz_space_->mapper().max_local_size())
    , test_basis_(test_space_->basis().localize())
    , ansatz_basis_(ansatz_space_->basis().localize())
  {
    LOG_(info) << "ElementBilinearFormAssembler(test_space=" << &test_space << ", ansatz_space=" << &ansatz_space
               << ", local_two_form=" << &local_two_form
               << ",\n   global_matrix.sup_norm()=" << global_matrix.sup_norm() << ", param=" << print(param) << ")"
               << std::endl;
    DUNE_THROW_IF(global_matrix_.rows() != test_space_->mapper().size(),
                  XT::Common::Exceptions::shapes_do_not_match,
                  "global_matrix_.rows() = " << global_matrix_.rows() << "\n  "
                                             << "test_space_->mapper().size()" << test_space_->mapper().size());
    DUNE_THROW_IF(global_matrix_.cols() != ansatz_space_->mapper().size(),
                  XT::Common::Exceptions::shapes_do_not_match,
                  "global_matrix_.cols() = " << global_matrix_.cols() << "\n  "
                                             << "ansatz_space_->mapper().size()" << ansatz_space_->mapper().size());
    LOG_(debug) << "   scaling_ = " << scaling_ << "\n   {test|ansatz}_space.mapper().max_local_size() = {"
                << test_space_->mapper().max_local_size() << "|" << ansatz_space_->mapper().max_local_size() << "}"
                << std::endl;
  }

  LocalElementBilinearFormAssembler(const ThisType& other)
    : BaseType(other)
    , test_space_(other.test_space_->copy())
    , ansatz_space_(other.ansatz_space_->copy())
    , local_bilinear_form_(other.local_bilinear_form_->copy())
    , global_matrix_(other.global_matrix_)
    , param_(other.param_)
    , scaling_(other.scaling_)
    , local_matrix_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , global_test_indices_(test_space_->mapper().max_local_size())
    , global_ansatz_indices_(ansatz_space_->mapper().max_local_size())
    , test_basis_(test_space_->basis().localize())
    , ansatz_basis_(ansatz_space_->basis().localize())
  {
  }

  LocalElementBilinearFormAssembler(ThisType&& source) noexcept = default;

  BaseType* copy() override final
  {
    return new ThisType(*this);
  }

  void apply_local(const ElementType& element) override final
  {
    LOG_(info) << "apply_local(element=" << print(element) << ")" << std::endl;
    // apply bilinear form
    test_basis_->bind(element);
    ansatz_basis_->bind(element);
    local_bilinear_form_->apply2(*test_basis_, *ansatz_basis_, local_matrix_, param_);
    LOG_(debug) << "   scaling_ = " << scaling_ << ", param_ = " << param_
                << "\n   {test|ansatz}_basis_->size(param_) = {" << test_basis_->size(param_) << "|"
                << ansatz_basis_->size(param_) << "}"
                << "\n   local_matrix_ = " << print(local_matrix_, {{"oneline", "true"}}) << std::endl;
    // stage the local matrix in this functor's (hence this thread's) scatter buffer
    test_space_->mapper().global_indices(element, global_test_indices_);
    ansatz_space_->mapper().global_indices(element, global_ansatz_indices_);
    for (size_t ii = 0; ii < test_basis_->size(param_); ++ii)
      for (size_t jj = 0; jj < ansatz_basis_->size(param_); ++jj)
        scatter_.stage(
            global_test_indices_[ii], global_ansatz_indices_[jj], scaling_ * local_matrix_[ii][jj], global_matrix_);
  } // ... apply_local(...)

  //! merges this functor's pending contributions into the global matrix, \sa internal::MatrixScatterBuffer
  void finalize() final
  {
    scatter_.flush(global_matrix_);
  }

private:
  const std::unique_ptr<TestSpaceType> test_space_;
  const std::unique_ptr<AnsatzSpaceType> ansatz_space_;
  const std::unique_ptr<LocalBilinearFormType> local_bilinear_form_;
  MatrixType& global_matrix_;
  XT::Common::Parameter param_;
  const double scaling_;
  DynamicMatrix<FieldType> local_matrix_;
  DynamicVector<size_t> global_test_indices_;
  DynamicVector<size_t> global_ansatz_indices_;
  mutable std::unique_ptr<typename TestSpaceType::GlobalBasisType::LocalizedType> test_basis_;
  mutable std::unique_ptr<typename AnsatzSpaceType::GlobalBasisType::LocalizedType> ansatz_basis_;
  internal::MatrixScatterBuffer<MatrixType> scatter_;
}; // class LocalElementBilinearFormAssembler


template <class Matrix,
          class GridView,
          size_t t_r = 1,
          size_t t_rC = 1,
          class TR = double,
          class TGV = GridView,
          class AGV = GridView,
          size_t a_r = t_r,
          size_t a_rC = t_rC,
          class AR = TR>
/**
 * \brief Assembles a local coupling intersection bilinear form (coupling the inside and outside elements) into a global
 *        matrix while iterating over the grid intersections.
 */
class LocalCouplingIntersectionBilinearFormAssembler : public XT::Grid::IntersectionFunctor<GridView>
{
  static_assert(XT::LA::is_matrix<Matrix>::value, "");
  static_assert(XT::Grid::is_view<GridView>::value, "");

  using ThisType = LocalCouplingIntersectionBilinearFormAssembler;
  using BaseType = XT::Grid::IntersectionFunctor<GridView>;

public:
  using typename BaseType::ElementType;
  using typename BaseType::IntersectionType;
  using I = IntersectionType;
  using MatrixType = Matrix;
  using FieldType = typename MatrixType::ScalarType;
  using TestSpaceType = SpaceInterface<TGV, t_r, t_rC, TR>;
  using AnsatzSpaceType = SpaceInterface<AGV, a_r, a_rC, AR>;
  using LocalBilinearFormType =
      LocalCouplingIntersectionBilinearFormInterface<I, t_r, t_rC, TR, FieldType, a_r, a_rC, AR>;

  /// \param contributions Array indicating if the in/in, in/out, out/in or out/out contributions are to be assembled
  LocalCouplingIntersectionBilinearFormAssembler(const TestSpaceType& test_space,
                                                 const AnsatzSpaceType& ansatz_space,
                                                 const LocalBilinearFormType& local_two_form,
                                                 MatrixType& global_matrix,
                                                 const XT::Common::Parameter& param = {},
                                                 const std::array<bool, 4>& contributions = {true, true, true, true})
    : BaseType()
    , test_space_(test_space.copy())
    , ansatz_space_(ansatz_space.copy())
    , local_bilinear_form_(local_two_form.copy())
    , global_matrix_(global_matrix)
    , contributions_(contributions)
    , param_(param)
    , scaling_(param_.has_key("matrixoperator.scaling") ? param_.get("matrixoperator.scaling").at(0) : 1.)
    , local_matrix_in_in_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , local_matrix_in_out_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , local_matrix_out_in_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , local_matrix_out_out_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , global_test_indices_in_(test_space_->mapper().max_local_size())
    , global_test_indices_out_(test_space_->mapper().max_local_size())
    , global_ansatz_indices_in_(ansatz_space_->mapper().max_local_size())
    , global_ansatz_indices_out_(ansatz_space_->mapper().max_local_size())
    , test_basis_inside_(test_space_->basis().localize())
    , test_basis_outside_(test_space_->basis().localize())
    , ansatz_basis_inside_(ansatz_space_->basis().localize())
    , ansatz_basis_outside_(ansatz_space_->basis().localize())
  {
    DUNE_THROW_IF(global_matrix_.rows() != test_space_->mapper().size(),
                  XT::Common::Exceptions::shapes_do_not_match,
                  "global_matrix_.rows() = " << global_matrix_.rows() << "\n  "
                                             << "test_space_->mapper().size()" << test_space_->mapper().size());
    DUNE_THROW_IF(global_matrix_.cols() != ansatz_space_->mapper().size(),
                  XT::Common::Exceptions::shapes_do_not_match,
                  "global_matrix_.cols() = " << global_matrix_.cols() << "\n  "
                                             << "ansatz_space_->mapper().size()" << ansatz_space_->mapper().size());
  }

  LocalCouplingIntersectionBilinearFormAssembler(const ThisType& other)
    : BaseType()
    , test_space_(other.test_space_->copy())
    , ansatz_space_(other.ansatz_space_->copy())
    , local_bilinear_form_(other.local_bilinear_form_->copy())
    , global_matrix_(other.global_matrix_)
    , contributions_(other.contributions_)
    , param_(other.param_)
    , scaling_(other.scaling_)
    , local_matrix_in_in_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , local_matrix_in_out_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , local_matrix_out_in_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , local_matrix_out_out_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , global_test_indices_in_(test_space_->mapper().max_local_size())
    , global_test_indices_out_(test_space_->mapper().max_local_size())
    , global_ansatz_indices_in_(ansatz_space_->mapper().max_local_size())
    , global_ansatz_indices_out_(ansatz_space_->mapper().max_local_size())
    , test_basis_inside_(test_space_->basis().localize())
    , test_basis_outside_(test_space_->basis().localize())
    , ansatz_basis_inside_(ansatz_space_->basis().localize())
    , ansatz_basis_outside_(ansatz_space_->basis().localize())
  {
  }

  LocalCouplingIntersectionBilinearFormAssembler(ThisType&& source) noexcept = default;

  BaseType* copy() override final
  {
    return new ThisType(*this);
  }

  void apply_local(const IntersectionType& intersection,
                   const ElementType& inside_element,
                   const ElementType& outside_element) override final
  {
    // apply bilinear form
    test_basis_inside_->bind(inside_element);
    ansatz_basis_inside_->bind(inside_element);
    test_basis_outside_->bind(outside_element);
    ansatz_basis_outside_->bind(outside_element);
    local_bilinear_form_->apply2(intersection,
                                 *test_basis_inside_,
                                 *ansatz_basis_inside_,
                                 *test_basis_outside_,
                                 *ansatz_basis_outside_,
                                 local_matrix_in_in_,
                                 local_matrix_in_out_,
                                 local_matrix_out_in_,
                                 local_matrix_out_out_,
                                 param_);
    // stage the local matrices in this functor's (hence this thread's) scatter buffer
    // only query the mappers for the selected contributions: in the context of domain decomposition the spaces may live
    // on different subdomains, and their mappers are only valid for elements of the respective subdomain
    if (contributions_[0] || contributions_[1])
      test_space_->mapper().global_indices(inside_element, global_test_indices_in_);
    if (contributions_[2] || contributions_[3])
      test_space_->mapper().global_indices(outside_element, global_test_indices_out_);
    if (contributions_[0] || contributions_[2])
      ansatz_space_->mapper().global_indices(inside_element, global_ansatz_indices_in_);
    if (contributions_[1] || contributions_[3])
      ansatz_space_->mapper().global_indices(outside_element, global_ansatz_indices_out_);
    for (size_t ii = 0; ii < test_basis_inside_->size(param_); ++ii) {
      if (contributions_[0])
        for (size_t jj = 0; jj < ansatz_basis_inside_->size(param_); ++jj)
          scatter_.stage(global_test_indices_in_[ii],
                         global_ansatz_indices_in_[jj],
                         scaling_ * local_matrix_in_in_[ii][jj],
                         global_matrix_);
      if (contributions_[1])
        for (size_t jj = 0; jj < ansatz_basis_outside_->size(param_); ++jj)
          scatter_.stage(global_test_indices_in_[ii],
                         global_ansatz_indices_out_[jj],
                         scaling_ * local_matrix_in_out_[ii][jj],
                         global_matrix_);
    }
    for (size_t ii = 0; ii < test_basis_outside_->size(param_); ++ii) {
      if (contributions_[2])
        for (size_t jj = 0; jj < ansatz_basis_inside_->size(param_); ++jj)
          scatter_.stage(global_test_indices_out_[ii],
                         global_ansatz_indices_in_[jj],
                         scaling_ * local_matrix_out_in_[ii][jj],
                         global_matrix_);
      if (contributions_[3])
        for (size_t jj = 0; jj < ansatz_basis_outside_->size(param_); ++jj)
          scatter_.stage(global_test_indices_out_[ii],
                         global_ansatz_indices_out_[jj],
                         scaling_ * local_matrix_out_out_[ii][jj],
                         global_matrix_);
    }
  } // ... apply_local(...)

  //! merges this functor's pending contributions into the global matrix, \sa internal::MatrixScatterBuffer
  void finalize() final
  {
    scatter_.flush(global_matrix_);
  }

private:
  const std::unique_ptr<TestSpaceType> test_space_;
  const std::unique_ptr<AnsatzSpaceType> ansatz_space_;
  const std::unique_ptr<LocalBilinearFormType> local_bilinear_form_;
  MatrixType& global_matrix_;
  const std::array<bool, 4> contributions_;
  XT::Common::Parameter param_;
  const double scaling_;
  DynamicMatrix<FieldType> local_matrix_in_in_;
  DynamicMatrix<FieldType> local_matrix_in_out_;
  DynamicMatrix<FieldType> local_matrix_out_in_;
  DynamicMatrix<FieldType> local_matrix_out_out_;
  DynamicVector<size_t> global_test_indices_in_;
  DynamicVector<size_t> global_test_indices_out_;
  DynamicVector<size_t> global_ansatz_indices_in_;
  DynamicVector<size_t> global_ansatz_indices_out_;
  mutable std::unique_ptr<typename TestSpaceType::GlobalBasisType::LocalizedType> test_basis_inside_;
  mutable std::unique_ptr<typename TestSpaceType::GlobalBasisType::LocalizedType> test_basis_outside_;
  mutable std::unique_ptr<typename AnsatzSpaceType::GlobalBasisType::LocalizedType> ansatz_basis_inside_;
  mutable std::unique_ptr<typename AnsatzSpaceType::GlobalBasisType::LocalizedType> ansatz_basis_outside_;
  internal::MatrixScatterBuffer<MatrixType> scatter_;
}; // class LocalCouplingIntersectionBilinearFormAssembler


template <class Matrix,
          class GridView,
          size_t t_r = 1,
          size_t t_rC = 1,
          class TR = double,
          class TGV = GridView,
          class AGV = GridView,
          size_t a_r = t_r,
          size_t a_rC = t_rC,
          class AR = TR>
/**
 * \brief Assembles a local intersection bilinear form (on a single element adjacent to the intersection) into a global
 *        matrix while iterating over the grid intersections.
 */
class LocalIntersectionBilinearFormAssembler : public XT::Grid::IntersectionFunctor<GridView>
{
  static_assert(XT::LA::is_matrix<Matrix>::value, "");
  static_assert(XT::Grid::is_view<GridView>::value, "");

  using ThisType = LocalIntersectionBilinearFormAssembler;
  using BaseType = XT::Grid::IntersectionFunctor<GridView>;

public:
  using typename BaseType::ElementType;
  using typename BaseType::IntersectionType;
  using I = IntersectionType;
  using MatrixType = Matrix;
  using FieldType = typename MatrixType::ScalarType;
  using TestSpaceType = SpaceInterface<TGV, t_r, t_rC, TR>;
  using AnsatzSpaceType = SpaceInterface<AGV, a_r, a_rC, AR>;
  using LocalBilinearFormType = LocalIntersectionBilinearFormInterface<I, t_r, t_rC, TR, FieldType, a_r, a_rC, AR>;

  LocalIntersectionBilinearFormAssembler(const TestSpaceType& test_space,
                                         const AnsatzSpaceType& ansatz_space,
                                         const LocalBilinearFormType& local_two_form,
                                         MatrixType& global_matrix,
                                         const XT::Common::Parameter& param = {})
    : BaseType()
    , test_space_(test_space.copy())
    , ansatz_space_(ansatz_space.copy())
    , local_bilinear_form_(local_two_form.copy())
    , global_matrix_(global_matrix)
    , param_(param)
    , scaling_(param_.has_key("matrixoperator.scaling") ? param_.get("matrixoperator.scaling").at(0) : 1.)
    , local_matrix_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , global_test_indices_(test_space_->mapper().max_local_size())
    , global_ansatz_indices_(ansatz_space_->mapper().max_local_size())
    , test_basis_(test_space_->basis().localize())
    , ansatz_basis_(ansatz_space_->basis().localize())
  {
    DUNE_THROW_IF(global_matrix_.rows() != test_space_->mapper().size(),
                  XT::Common::Exceptions::shapes_do_not_match,
                  "global_matrix_.rows() = " << global_matrix_.rows() << "\n  "
                                             << "test_space_->mapper().size()" << test_space_->mapper().size());
    DUNE_THROW_IF(global_matrix_.cols() != ansatz_space_->mapper().size(),
                  XT::Common::Exceptions::shapes_do_not_match,
                  "global_matrix_.cols() = " << global_matrix_.cols() << "\n  "
                                             << "ansatz_space_->mapper().size()" << ansatz_space_->mapper().size());
  }

  LocalIntersectionBilinearFormAssembler(const ThisType& other)
    : BaseType()
    , test_space_(other.test_space_->copy())
    , ansatz_space_(other.ansatz_space_->copy())
    , local_bilinear_form_(other.local_bilinear_form_->copy())
    , global_matrix_(other.global_matrix_)
    , param_(other.param_)
    , scaling_(other.scaling_)
    , local_matrix_(test_space_->mapper().max_local_size(), ansatz_space_->mapper().max_local_size())
    , global_test_indices_(test_space_->mapper().max_local_size())
    , global_ansatz_indices_(ansatz_space_->mapper().max_local_size())
    , test_basis_(test_space_->basis().localize())
    , ansatz_basis_(ansatz_space_->basis().localize())
  {
  }

  LocalIntersectionBilinearFormAssembler(ThisType&& source) noexcept = default;

  BaseType* copy() override final
  {
    return new ThisType(*this);
  }

  void apply_local(const IntersectionType& intersection,
                   const ElementType& inside_element,
                   const ElementType& outside_element) override final
  {
    const auto& element = local_bilinear_form_->inside() ? inside_element : outside_element;
    // apply bilinear form
    test_basis_->bind(element);
    ansatz_basis_->bind(element);
    local_bilinear_form_->apply2(intersection, *test_basis_, *ansatz_basis_, local_matrix_, param_);
    // stage the local matrix in this functor's (hence this thread's) scatter buffer
    test_space_->mapper().global_indices(element, global_test_indices_);
    ansatz_space_->mapper().global_indices(element, global_ansatz_indices_);
    for (size_t ii = 0; ii < test_basis_->size(param_); ++ii)
      for (size_t jj = 0; jj < ansatz_basis_->size(param_); ++jj)
        scatter_.stage(
            global_test_indices_[ii], global_ansatz_indices_[jj], scaling_ * local_matrix_[ii][jj], global_matrix_);
  } // ... apply_local(...)

  //! merges this functor's pending contributions into the global matrix, \sa internal::MatrixScatterBuffer
  void finalize() final
  {
    scatter_.flush(global_matrix_);
  }

private:
  const std::unique_ptr<TestSpaceType> test_space_;
  const std::unique_ptr<AnsatzSpaceType> ansatz_space_;
  const std::unique_ptr<LocalBilinearFormType> local_bilinear_form_;
  MatrixType& global_matrix_;
  XT::Common::Parameter param_;
  const double scaling_;
  DynamicMatrix<FieldType> local_matrix_;
  DynamicVector<size_t> global_test_indices_;
  DynamicVector<size_t> global_ansatz_indices_;
  mutable std::unique_ptr<typename TestSpaceType::GlobalBasisType::LocalizedType> test_basis_;
  mutable std::unique_ptr<typename AnsatzSpaceType::GlobalBasisType::LocalizedType> ansatz_basis_;
  internal::MatrixScatterBuffer<MatrixType> scatter_;
}; // class LocalIntersectionBilinearFormAssembler


} // namespace GDT
} // namespace Dune

#endif // DUNE_GDT_LOCAL_ASSEMBLER_TWO_FORM_ASSEMBLERS_HH
