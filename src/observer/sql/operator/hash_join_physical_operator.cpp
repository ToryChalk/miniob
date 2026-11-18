/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "sql/operator/hash_join_physical_operator.h"

#include "common/log/log.h"

namespace
{
template <typename T>
void append_binary(string &key, const T &value)
{
  key.append(reinterpret_cast<const char *>(&value), sizeof(value));
}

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

HashJoinPhysicalOperator::HashJoinPhysicalOperator(
    vector<pair<unique_ptr<Expression>, unique_ptr<Expression>>> &&join_keys,
    vector<unique_ptr<Expression>> &&predicates)
    : join_keys_(std::move(join_keys)), predicates_(std::move(predicates))
{}

RC HashJoinPhysicalOperator::make_key(const Tuple &tuple, bool right_side, string &key) const
{
  key.clear();
  for (const auto &key_pair : join_keys_) {
    const Expression *expression = right_side ? key_pair.second.get() : key_pair.first.get();
    Value value;
    RC rc = expression->get_value(tuple, value);
    if (OB_FAIL(rc)) {
      return rc;
    }

    // Normalize numeric keys so INTEGER 1 and FLOAT 1.0 probe the same bucket.
    if (value.attr_type() == AttrType::INTS || value.attr_type() == AttrType::FLOATS ||
        value.attr_type() == AttrType::BOOLEANS) {
      key.push_back('N');
      const double number = value.attr_type() == AttrType::INTS   ? static_cast<double>(value.get_int())
                            : value.attr_type() == AttrType::FLOATS ? static_cast<double>(value.get_float())
                                                                    : static_cast<double>(value.get_boolean());
      append_binary(key, number);
      continue;
    }

    key.push_back(static_cast<char>(value.attr_type()));
    if (value.attr_type() == AttrType::DATES) {
      const int32_t days = value.get_int();
      append_binary(key, days);
    } else {
      const int32_t length = value.length();
      append_binary(key, length);
      if (length > 0) {
        key.append(value.data(), length);
      }
    }
  }
  return RC::SUCCESS;
}

RC HashJoinPhysicalOperator::open(Trx *trx)
{
  if (children_.size() != 2 || join_keys_.empty()) {
    LOG_WARN("hash join requires two children and at least one equality key");
    return RC::INTERNAL;
  }

  trx_ = trx;
  hash_table_.clear();
  hash_table_.reserve(1024);
  current_bucket_ = nullptr;
  current_index_ = 0;
  left_tuple_.reset();

  PhysicalOperator *right = children_[1].get();
  RC rc = right->open(trx);
  if (OB_FAIL(rc)) {
    return rc;
  }

  while (OB_SUCC(rc = right->next())) {
    Tuple *tuple = right->current_tuple();
    if (tuple == nullptr) {
      right->close();
      return RC::INTERNAL;
    }

    auto materialized_tuple = make_unique<ValueListTuple>();
    rc = ValueListTuple::make(*tuple, *materialized_tuple);
    if (OB_FAIL(rc)) {
      right->close();
      return rc;
    }

    string key;
    rc = make_key(*materialized_tuple, true, key);
    if (OB_FAIL(rc)) {
      right->close();
      return rc;
    }
    hash_table_[std::move(key)].emplace_back(std::move(materialized_tuple));
  }
  if (rc != RC::RECORD_EOF) {
    right->close();
    return rc;
  }
  rc = right->close();
  if (OB_FAIL(rc)) {
    return rc;
  }

  PhysicalOperator *left = children_[0].get();
  return left->open(trx);
}

RC HashJoinPhysicalOperator::matches(bool &result)
{
  result = true;
  for (const auto &predicate : predicates_) {
    bool matched = false;
    RC rc = evaluate_join_predicate(*predicate, joined_tuple_, matched);
    if (OB_FAIL(rc)) {
      return rc;
    }
    if (!matched) {
      result = false;
      break;
    }
  }
  return RC::SUCCESS;
}

RC HashJoinPhysicalOperator::next()
{
  PhysicalOperator *left = children_[0].get();
  while (true) {
    if (current_bucket_ != nullptr && current_index_ < current_bucket_->size()) {
      joined_tuple_.set_left(left_tuple_.get());
      joined_tuple_.set_right((*current_bucket_)[current_index_++].get());

      bool matched = false;
      RC rc = matches(matched);
      if (OB_FAIL(rc)) {
        return rc;
      }
      if (matched) {
        return RC::SUCCESS;
      }
      continue;
    }

    current_bucket_ = nullptr;
    current_index_ = 0;
    RC rc = left->next();
    if (OB_FAIL(rc)) {
      return rc;
    }

    Tuple *tuple = left->current_tuple();
    if (tuple == nullptr) {
      return RC::INTERNAL;
    }
    left_tuple_ = make_unique<ValueListTuple>();
    rc = ValueListTuple::make(*tuple, *left_tuple_);
    if (OB_FAIL(rc)) {
      return rc;
    }

    string key;
    rc = make_key(*left_tuple_, false, key);
    if (OB_FAIL(rc)) {
      return rc;
    }
    auto iter = hash_table_.find(key);
    if (iter == hash_table_.end()) {
      continue;
    }
    current_bucket_ = &iter->second;
  }
}

RC HashJoinPhysicalOperator::close()
{
  RC rc = RC::SUCCESS;
  if (!children_.empty()) {
    rc = children_[0]->close();
  }
  current_bucket_ = nullptr;
  current_index_ = 0;
  left_tuple_.reset();
  joined_tuple_.set_left(nullptr);
  joined_tuple_.set_right(nullptr);
  hash_table_.clear();
  return rc;
}
