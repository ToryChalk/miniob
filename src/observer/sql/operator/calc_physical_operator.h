/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

//
// Created by WangYunlai on 2022/07/01.
//

#pragma once

#include "sql/expr/expression_tuple.h"
#include "sql/operator/physical_operator.h"

class CalcPhysicalOperator : public PhysicalOperator
{
public:
  CalcPhysicalOperator(vector<unique_ptr<Expression>> &&expressions)
      : expressions_(std::move(expressions))
  {}

  virtual ~CalcPhysicalOperator() = default;

  PhysicalOperatorType type() const override { return PhysicalOperatorType::CALC; }
  OpType               get_op_type() const override { return OpType::CALCULATE; }

  string name() const override { return "CALC"; }
  string param() const override { return ""; }

  RC open(Trx *trx) override
  {
    emitted_ = false;
    tuple_ = ValueListTuple{};
    // Evaluate the single result row before the communicator sends result metadata.
    ExpressionTuple<unique_ptr<Expression>> expressions(expressions_);
    return ValueListTuple::make(expressions, tuple_);
  }

  RC next() override
  {
    if (emitted_) {
      return RC::RECORD_EOF;
    }
    emitted_ = true;
    return RC::SUCCESS;
  }
  RC close() override { return RC::SUCCESS; }

  int cell_num() const { return tuple_.cell_num(); }

  Tuple *current_tuple() override { return &tuple_; }

  const vector<unique_ptr<Expression>> &expressions() const { return expressions_; }

  RC tuple_schema(TupleSchema &schema) const override
  {
    for (const unique_ptr<Expression> &expression : expressions_) {
      schema.append_cell(expression->name());
    }
    return RC::SUCCESS;
  }

private:
  vector<unique_ptr<Expression>> expressions_;
  ValueListTuple                 tuple_;
  bool                           emitted_ = false;
};
