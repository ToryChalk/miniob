/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#pragma once

#include "common/type/data_type.h"

enum class VectorDistanceMetric
{
  COSINE,
  EUCLIDEAN,
  DOT,
};

/** Binary vector layout: int32 dimension followed by dimension float values. */
class VectorType : public DataType
{
public:
  static constexpr int32_t HEADER_SIZE = sizeof(int32_t);
  static constexpr int32_t DEFAULT_DIMENSION = 2048;
  static constexpr int32_t MAX_DIMENSION = 16383;

  VectorType() : DataType(AttrType::VECTORS) {}
  ~VectorType() override = default;

  static constexpr int32_t storage_size(int32_t dimension)
  {
    return HEADER_SIZE + dimension * static_cast<int32_t>(sizeof(float));
  }

  int compare(const Value &left, const Value &right) const override;
  RC cast_to(const Value &val, AttrType type, Value &result) const override;
  int cast_cost(AttrType type) override
  {
    if (type == AttrType::VECTORS) {
      return 0;
    }
    if (type == AttrType::CHARS) {
      return 2;
    }
    return INT32_MAX;
  }
  RC set_value_from_str(Value &val, const string &data) const override;
  RC to_string(const Value &val, string &result) const override;

  static RC string_to_vector(const string &text, Value &result);
  static RC vector_to_string(const Value &value, string &result);
  static RC distance(const Value &left, const Value &right, VectorDistanceMetric metric, float &result);
  static RC parse_metric(const string &name, VectorDistanceMetric &metric);
};
