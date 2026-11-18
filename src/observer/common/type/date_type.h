/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#pragma once

#include "common/type/data_type.h"

/** DATE is stored as days since 1970-01-01, so its range does not depend on time_t. */
class DateType : public DataType
{
public:
  DateType() : DataType(AttrType::DATES) {}
  ~DateType() override = default;

  int compare(const Value &left, const Value &right) const override;
  int compare(const Column &left, const Column &right, int left_idx, int right_idx) const override;

  RC cast_to(const Value &val, AttrType type, Value &result) const override;
  int cast_cost(AttrType type) override
  {
    if (type == AttrType::DATES) {
      return 0;
    }
    if (type == AttrType::CHARS) {
      return 2;
    }
    return INT32_MAX;
  }
  RC set_value_from_str(Value &val, const string &data) const override;
  RC to_string(const Value &val, string &result) const override;

  static RC parse(const string &text, int32_t &days);
  static string format(int32_t days);
};
