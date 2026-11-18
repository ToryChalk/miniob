/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#pragma once

#include "common/type/vector_type.h"
#include "sql/expr/expression.h"

enum class VectorFunctionKind
{
  STRING_TO_VECTOR,
  VECTOR_TO_STRING,
  DISTANCE,
};

class VectorFunctionExpr : public Expression
{
public:
  VectorFunctionExpr(VectorFunctionKind kind, string name, vector<unique_ptr<Expression>> &&children);
  ~VectorFunctionExpr() override = default;

  static Expression *create(const string &name, vector<unique_ptr<Expression>> &&children);

  ExprType type() const override { return ExprType::FUNCTION; }
  AttrType value_type() const override;
  const char *name() const override { return name_.c_str(); }
  void set_name(string name) override { name_ = std::move(name); }

  unique_ptr<Expression> copy() const override;
  RC get_value(const Tuple &tuple, Value &value) const override;
  RC try_get_value(Value &value) const override;
  bool equal(const Expression &other) const override;

  VectorFunctionKind kind() const { return kind_; }
  vector<unique_ptr<Expression>> &children() { return children_; }
  const vector<unique_ptr<Expression>> &children() const { return children_; }

  RC validate_types() const;

private:
  RC evaluate(const Value &first, const Value &second, const Value &metric, Value &value) const;

  VectorFunctionKind kind_;
  string name_;
  vector<unique_ptr<Expression>> children_;
};
