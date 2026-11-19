/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "common/type/vector_type.h"

#include "common/lang/comparator.h"
#include "common/lang/string.h"
#include "common/value.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
float vector_element(const Value &value, int32_t index)
{
  // A VECTOR field may follow an odd-sized CHAR field in a packed row.
  float element;
  memcpy(&element, value.data() + VectorType::HEADER_SIZE + index * sizeof(float), sizeof(element));
  return element;
}
}  // namespace

RC VectorType::string_to_vector(const string &text, Value &result)
{
  const char *begin = text.c_str();
  while (isspace(static_cast<unsigned char>(*begin))) {
    ++begin;
  }
  if (*begin != '[') {
    return RC::INVALID_ARGUMENT;
  }
  ++begin;

  vector<float> values;
  const char *cursor = begin;
  while (true) {
    while (isspace(static_cast<unsigned char>(*cursor))) {
      ++cursor;
    }
    if (*cursor == '\0' || values.size() >= MAX_DIMENSION) {
      return RC::INVALID_ARGUMENT;
    }

    errno = 0;
    char *end = nullptr;
    const float value = strtof(cursor, &end);
    if (end == cursor || errno == ERANGE || !std::isfinite(value)) {
      return RC::INVALID_ARGUMENT;
    }
    values.push_back(value);
    cursor = end;

    while (isspace(static_cast<unsigned char>(*cursor))) {
      ++cursor;
    }
    if (*cursor == ',') {
      ++cursor;
      continue;
    }
    if (*cursor == ']') {
      ++cursor;
      break;
    }
    return RC::INVALID_ARGUMENT;
  }

  while (isspace(static_cast<unsigned char>(*cursor))) {
    ++cursor;
  }
  if (*cursor != '\0') {
    return RC::INVALID_ARGUMENT;
  }

  result.set_vector(values.data(), static_cast<int32_t>(values.size()));
  return RC::SUCCESS;
}

RC VectorType::vector_to_string(const Value &value, string &result)
{
  if (value.attr_type() != AttrType::VECTORS || value.vector_size() <= 0) {
    return RC::INVALID_ARGUMENT;
  }

  const int32_t dimension = value.vector_size();
  result.clear();
  // Each formatted float is at most 16 bytes, including punctuation allowance.
  result.reserve(static_cast<size_t>(dimension) * 16 + 2);
  char buffer[32];
  result.push_back('[');
  for (int32_t i = 0; i < dimension; ++i) {
    if (i != 0) {
      result.push_back(',');
    }
    snprintf(buffer, sizeof(buffer), "%.5e", vector_element(value, i));
    result += buffer;
  }
  result.push_back(']');
  return RC::SUCCESS;
}

RC VectorType::distance(const Value &left, const Value &right, VectorDistanceMetric metric, float &result)
{
  if (left.attr_type() != AttrType::VECTORS || right.attr_type() != AttrType::VECTORS) {
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }
  const int32_t dimension = left.vector_size();
  if (dimension <= 0 || dimension != right.vector_size()) {
    return RC::INVALID_ARGUMENT;
  }

  double dot = 0;
  double squared_distance = 0;
  double left_norm = 0;
  double right_norm = 0;
  for (int32_t i = 0; i < dimension; ++i) {
    const double l = vector_element(left, i);
    const double r = vector_element(right, i);
    const double delta = l - r;
    dot += l * r;
    if (metric == VectorDistanceMetric::EUCLIDEAN) {
      squared_distance += delta * delta;
    } else if (metric == VectorDistanceMetric::COSINE) {
      left_norm += l * l;
      right_norm += r * r;
    }
  }

  switch (metric) {
    case VectorDistanceMetric::DOT: {
      // MiniOB defines DOT distance as the raw dot product.
      result = static_cast<float>(dot);
    } break;
    case VectorDistanceMetric::EUCLIDEAN: {
      result = static_cast<float>(std::sqrt(squared_distance));
    } break;
    case VectorDistanceMetric::COSINE: {
      if (left_norm == 0 || right_norm == 0) {
        return RC::INVALID_ARGUMENT;
      }
      result = static_cast<float>(1.0 - dot / (std::sqrt(left_norm) * std::sqrt(right_norm)));
    } break;
    default: return RC::INVALID_ARGUMENT;
  }
  return std::isfinite(result) ? RC::SUCCESS : RC::INVALID_ARGUMENT;
}

RC VectorType::parse_metric(const string &name, VectorDistanceMetric &metric)
{
  if (strcasecmp(name.c_str(), "COSINE") == 0) {
    metric = VectorDistanceMetric::COSINE;
  } else if (strcasecmp(name.c_str(), "EUCLIDEAN") == 0) {
    metric = VectorDistanceMetric::EUCLIDEAN;
  } else if (strcasecmp(name.c_str(), "DOT") == 0) {
    metric = VectorDistanceMetric::DOT;
  } else {
    return RC::INVALID_ARGUMENT;
  }
  return RC::SUCCESS;
}

int VectorType::compare(const Value &left, const Value &right) const
{
  if (left.attr_type() != AttrType::VECTORS || right.attr_type() != AttrType::VECTORS) {
    return INT32_MAX;
  }
  const int32_t left_size = left.vector_size();
  const int32_t right_size = right.vector_size();
  if (left_size != right_size) {
    return left_size < right_size ? -1 : 1;
  }
  for (int32_t i = 0; i < left_size; ++i) {
    float left_element = vector_element(left, i);
    float right_element = vector_element(right, i);
    const int result = common::compare_float(&left_element, &right_element);
    if (result != 0) {
      return result;
    }
  }
  return 0;
}

RC VectorType::cast_to(const Value &val, AttrType type, Value &result) const
{
  if (type == AttrType::CHARS) {
    string text;
    RC rc = vector_to_string(val, text);
    if (OB_SUCC(rc)) {
      result.set_string(text.c_str());
    }
    return rc;
  }
  return RC::SCHEMA_FIELD_TYPE_MISMATCH;
}

RC VectorType::set_value_from_str(Value &val, const string &data) const { return string_to_vector(data, val); }

RC VectorType::to_string(const Value &val, string &result) const { return vector_to_string(val, result); }
