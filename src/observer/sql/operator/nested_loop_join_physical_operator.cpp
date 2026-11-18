/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "sql/operator/nested_loop_join_physical_operator.h"

namespace
{
RC evaluate_join_predicate(Expression &predicate, const Tuple &tuple, bool &result)
{
  if (predicate.type() == ExprType::COMPARISON) {
    auto &comparison = static_cast<ComparisonExpr &>(predicate);
    Expression *left = comparison.left().get();
    Expression *right = comparison.right().get();
    const bool char_left = left->value_type() == AttrType::CHARS;
    const bool char_right = right->value_type() == AttrType::CHARS;
    const bool numeric_left = left->value_type() == AttrType::INTS || left->value_type() == AttrType::FLOATS;
    const bool numeric_right = right->value_type() == AttrType::INTS || right->value_type() == AttrType::FLOATS;
    if ((char_left && numeric_right) || (char_right && numeric_left)) {
      Value left_value;
      Value right_value;
      RC rc = left->get_value(tuple, left_value);
      if (OB_FAIL(rc)) {
        return rc;
      }
      rc = right->get_value(tuple, right_value);
      if (OB_FAIL(rc)) {
        return rc;
      }
      Value left_number;
      Value right_number;
      left_number.set_float(left_value.get_float());
      right_number.set_float(right_value.get_float());
      return comparison.compare_value(left_number, right_number, result);
    }
  }

  Value value;
  RC rc = predicate.get_value(tuple, value);
  if (OB_SUCC(rc)) {
    result = value.get_boolean();
  }
  return rc;
}
}  // namespace

NestedLoopJoinPhysicalOperator::NestedLoopJoinPhysicalOperator(vector<unique_ptr<Expression>> &&predicates)
    : predicates_(std::move(predicates))
{}

RC NestedLoopJoinPhysicalOperator::open(Trx *trx)
{
  if (children_.size() != 2) {
    LOG_WARN("nested loop join must have two children");
    return RC::INTERNAL;
  }

  trx_ = trx;
  left_ = children_[0].get();
  right_ = children_[1].get();
  right_tuple_ = nullptr;
  joined_tuple_.set_left(nullptr);
  joined_tuple_.set_right(nullptr);

  RC rc = left_->open(trx);
  if (OB_FAIL(rc)) {
    return rc;
  }

  rc = right_->open(trx);
  if (OB_FAIL(rc)) {
    left_->close();
    left_ = nullptr;
    return rc;
  }

  rc = left_->next();
  if (rc == RC::RECORD_EOF) {
    // An empty left input is a valid empty join, not an operator-open failure.
    left_tuple_ = nullptr;
    return RC::SUCCESS;
  }
  if (OB_FAIL(rc)) {
    left_->close();
    right_->close();
    left_ = right_ = nullptr;
    return rc;
  }
  left_tuple_ = left_->current_tuple();
  joined_tuple_.set_left(left_tuple_);
  return RC::SUCCESS;
}

RC NestedLoopJoinPhysicalOperator::next()
{
  if (left_tuple_ == nullptr) {
    return RC::RECORD_EOF;
  }

  while (true) {
    RC rc = right_->next();
    if (OB_SUCC(rc)) {
      right_tuple_ = right_->current_tuple();
      joined_tuple_.set_right(right_tuple_);

      bool matched = true;
      for (const auto &predicate : predicates_) {
        rc = evaluate_join_predicate(*predicate, joined_tuple_, matched);
        if (OB_FAIL(rc)) {
          return rc;
        }
        if (!matched) {
          break;
        }
      }
      if (matched) {
        return RC::SUCCESS;
      }
      continue;
    }

    if (rc != RC::RECORD_EOF) {
      return rc;
    }

    rc = right_->close();
    if (OB_FAIL(rc)) {
      return rc;
    }
    rc = left_->next();
    if (OB_FAIL(rc)) {
      return rc;
    }
    left_tuple_ = left_->current_tuple();
    joined_tuple_.set_left(left_tuple_);

    rc = right_->open(trx_);
    if (OB_FAIL(rc)) {
      return rc;
    }
  }
}

RC NestedLoopJoinPhysicalOperator::close()
{
  RC left_rc = RC::SUCCESS;
  RC right_rc = RC::SUCCESS;
  if (left_ != nullptr) {
    left_rc = left_->close();
    left_ = nullptr;
  }
  if (right_ != nullptr) {
    right_rc = right_->close();
    right_ = nullptr;
  }
  left_tuple_ = right_tuple_ = nullptr;
  return OB_SUCC(left_rc) ? right_rc : left_rc;
}
