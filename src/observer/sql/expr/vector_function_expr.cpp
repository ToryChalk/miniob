/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "sql/expr/vector_function_expr.h"

VectorFunctionExpr::VectorFunctionExpr(VectorFunctionKind kind, string name, vector<unique_ptr<Expression>> &&children)
    : kind_(kind), name_(std::move(name)), children_(std::move(children))
{}

Expression *VectorFunctionExpr::create(const string &name, vector<unique_ptr<Expression>> &&children)
{
  VectorFunctionKind kind;
  string canonical_name;
  size_t expected_args = 0;
  if (name == "STRING_TO_VECTOR") {
    kind = VectorFunctionKind::STRING_TO_VECTOR;
    canonical_name = name;
    expected_args = 1;
  } else if (name == "VECTOR_TO_STRING") {
    kind = VectorFunctionKind::VECTOR_TO_STRING;
    canonical_name = name;
    expected_args = 1;
  } else {
    kind = VectorFunctionKind::DISTANCE;
    canonical_name = name;
    expected_args = 3;
  }

  if (children.size() == 2 && expected_args == 3) {
    const char *metric = nullptr;
    if (name == "COSINE_DISTANCE") {
      metric = "COSINE";
      canonical_name = "DISTANCE";
    } else if (name == "L2_DISTANCE") {
      metric = "EUCLIDEAN";
      canonical_name = "DISTANCE";
    } else if (name == "DOT_DISTANCE") {
      metric = "DOT";
      canonical_name = "DISTANCE";
    }
    if (metric == nullptr) {
      return nullptr;
    }
    Value metric_value(metric);
    children.emplace_back(new ValueExpr(metric_value));
  }

  if (children.size() != expected_args) {
    return nullptr;
  }
  return new VectorFunctionExpr(kind, canonical_name, std::move(children));
}

AttrType VectorFunctionExpr::value_type() const
{
  switch (kind_) {
    case VectorFunctionKind::STRING_TO_VECTOR: return AttrType::VECTORS;
    case VectorFunctionKind::VECTOR_TO_STRING: return AttrType::CHARS;
    case VectorFunctionKind::DISTANCE: return AttrType::FLOATS;
  }
  return AttrType::UNDEFINED;
}

RC VectorFunctionExpr::validate_types() const
{
  if (kind_ == VectorFunctionKind::STRING_TO_VECTOR) {
    return children_[0]->value_type() == AttrType::CHARS ? RC::SUCCESS : RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }
  if (kind_ == VectorFunctionKind::VECTOR_TO_STRING) {
    return children_[0]->value_type() == AttrType::VECTORS ? RC::SUCCESS : RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }
  return children_[0]->value_type() == AttrType::VECTORS && children_[1]->value_type() == AttrType::VECTORS &&
                 children_[2]->value_type() == AttrType::CHARS
             ? RC::SUCCESS
             : RC::SCHEMA_FIELD_TYPE_MISMATCH;
}

RC VectorFunctionExpr::get_value(const Tuple &tuple, Value &value) const
{
  Value first;
  Value second;
  Value metric;
  RC rc = children_[0]->get_value(tuple, first);
  if (OB_SUCC(rc) && kind_ == VectorFunctionKind::DISTANCE) {
    rc = children_[1]->get_value(tuple, second);
    if (OB_SUCC(rc)) {
      rc = children_[2]->get_value(tuple, metric);
    }
  }
  return OB_FAIL(rc) ? rc : evaluate(first, second, metric, value);
}

RC VectorFunctionExpr::try_get_value(Value &value) const
{
  Value first;
  Value second;
  Value metric;
  RC rc = children_[0]->try_get_value(first);
  if (OB_SUCC(rc) && kind_ == VectorFunctionKind::DISTANCE) {
    rc = children_[1]->try_get_value(second);
    if (OB_SUCC(rc)) {
      rc = children_[2]->try_get_value(metric);
    }
  }
  return OB_FAIL(rc) ? rc : evaluate(first, second, metric, value);
}

RC VectorFunctionExpr::evaluate(const Value &first, const Value &second, const Value &metric_value, Value &value) const
{
  if (kind_ == VectorFunctionKind::STRING_TO_VECTOR) {
    if (first.attr_type() != AttrType::CHARS) {
      return RC::SCHEMA_FIELD_TYPE_MISMATCH;
    }
    return VectorType::string_to_vector(first.get_string(), value);
  }
  if (kind_ == VectorFunctionKind::VECTOR_TO_STRING) {
    string text;
    RC rc = VectorType::vector_to_string(first, text);
    if (OB_SUCC(rc)) {
      value.set_string(text.c_str());
    }
    return rc;
  }

  if (metric_value.attr_type() != AttrType::CHARS) {
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }

  VectorDistanceMetric metric;
  RC rc = VectorType::parse_metric(metric_value.get_string(), metric);
  if (OB_FAIL(rc)) {
    return rc;
  }

  float distance = 0;
  rc = VectorType::distance(first, second, metric, distance);
  if (OB_SUCC(rc)) {
    value.set_float(distance);
  }
  return rc;
}

unique_ptr<Expression> VectorFunctionExpr::copy() const
{
  vector<unique_ptr<Expression>> copied_children;
  copied_children.reserve(children_.size());
  for (const auto &child : children_) {
    copied_children.emplace_back(child->copy());
  }
  auto result = make_unique<VectorFunctionExpr>(kind_, name_, std::move(copied_children));
  return result;
}

bool VectorFunctionExpr::equal(const Expression &other) const
{
  if (other.type() != ExprType::FUNCTION) {
    return false;
  }
  const auto &rhs = static_cast<const VectorFunctionExpr &>(other);
  if (kind_ != rhs.kind_ || children_.size() != rhs.children_.size()) {
    return false;
  }
  for (size_t i = 0; i < children_.size(); ++i) {
    if (!children_[i]->equal(*rhs.children_[i])) {
      return false;
    }
  }
  return true;
}
