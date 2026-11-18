/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#pragma once

#include "sql/expr/tuple.h"
#include "sql/operator/physical_operator.h"

class HashJoinPhysicalOperator : public PhysicalOperator
{
public:
  HashJoinPhysicalOperator(
      vector<pair<unique_ptr<Expression>, unique_ptr<Expression>>> &&join_keys,
      vector<unique_ptr<Expression>> &&predicates);
  ~HashJoinPhysicalOperator() override = default;

  PhysicalOperatorType type() const override { return PhysicalOperatorType::HASH_JOIN; }
  OpType get_op_type() const override { return OpType::INNERHASHJOIN; }

  RC open(Trx *trx) override;
  RC next() override;
  RC close() override;
  Tuple *current_tuple() override { return &joined_tuple_; }

private:
  using RightTuple = unique_ptr<ValueListTuple>;
  using Bucket = vector<RightTuple>;

  RC make_key(const Tuple &tuple, bool right_side, string &key) const;
  RC matches(bool &result);

private:
  vector<pair<unique_ptr<Expression>, unique_ptr<Expression>>> join_keys_;
  vector<unique_ptr<Expression>> predicates_;

  unordered_map<string, Bucket> hash_table_;
  unique_ptr<ValueListTuple> left_tuple_;
  const Bucket *current_bucket_ = nullptr;
  size_t current_index_ = 0;
  JoinedTuple joined_tuple_;
  Trx *trx_ = nullptr;
};
