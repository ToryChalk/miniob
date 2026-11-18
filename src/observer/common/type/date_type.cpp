/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "common/lang/comparator.h"
#include "common/type/date_type.h"
#include "common/value.h"
#include "storage/common/column.h"

#include <cstdio>

namespace
{
bool is_leap_year(int year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }

int days_in_month(int year, int month)
{
  static constexpr int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return month == 2 ? days[month] + static_cast<int>(is_leap_year(year)) : days[month];
}

// Howard Hinnant's civil-calendar algorithms. Both conversion and formatting are O(1).
int32_t days_from_civil(int year, unsigned month, unsigned day)
{
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int>(doe) - 719468;
}

void civil_from_days(int32_t days, int &year, unsigned &month, unsigned &day)
{
  int32_t z = days + 719468;
  const int era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  year = static_cast<int>(yoe) + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  day = doy - (153 * mp + 2) / 5 + 1;
  month = mp + (mp < 10 ? 3 : -9);
  year += month <= 2;
}

bool parse_fixed_digits(const string &text, size_t offset, size_t count, int &value)
{
  value = 0;
  for (size_t i = 0; i < count; ++i) {
    const char c = text[offset + i];
    if (c < '0' || c > '9') {
      return false;
    }
    value = value * 10 + (c - '0');
  }
  return true;
}
}  // namespace

RC DateType::parse(const string &text, int32_t &days)
{
  // The regression suite accepts both YYYY-MM-DD and YYYY-M-D. The year stays four digits,
  // while month/day may contain one or two digits; output is always zero-padded.
  if (text.size() < 8 || text.size() > 10 || text[4] != '-') {
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }
  const size_t second_dash = text.find('-', 5);
  if (second_dash == string::npos || (second_dash != 6 && second_dash != 7) ||
      (text.size() - second_dash - 1 != 1 && text.size() - second_dash - 1 != 2)) {
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }

  int year, month, day;
  if (!parse_fixed_digits(text, 0, 4, year) || !parse_fixed_digits(text, 5, second_dash - 5, month) ||
      !parse_fixed_digits(text, second_dash + 1, text.size() - second_dash - 1, day) || year < 1 || year > 9999 ||
      month < 1 || month > 12 || day < 1 || day > days_in_month(year, month)) {
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }

  days = days_from_civil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
  return RC::SUCCESS;
}

string DateType::format(int32_t days)
{
  int year;
  unsigned month, day;
  civil_from_days(days, year, month, day);
  char buffer[16];
  snprintf(buffer, sizeof(buffer), "%04d-%02u-%02u", year, month, day);
  return buffer;
}

int DateType::compare(const Value &left, const Value &right) const
{
  ASSERT(left.attr_type() == AttrType::DATES && right.attr_type() == AttrType::DATES, "invalid date type");
  return common::compare_int((void *)&left.value_.int_value_, (void *)&right.value_.int_value_);
}

int DateType::compare(const Column &left, const Column &right, int left_idx, int right_idx) const
{
  ASSERT(left.attr_type() == AttrType::DATES && right.attr_type() == AttrType::DATES, "invalid date column");
  return common::compare_int(
      (void *)&((const int32_t *)left.data())[left_idx], (void *)&((const int32_t *)right.data())[right_idx]);
}

RC DateType::cast_to(const Value &val, AttrType type, Value &result) const
{
  if (type == AttrType::CHARS) {
    result.set_string(format(val.value_.int_value_).c_str());
    return RC::SUCCESS;
  }
  return RC::SCHEMA_FIELD_TYPE_MISMATCH;
}

RC DateType::set_value_from_str(Value &val, const string &data) const
{
  int32_t days;
  RC rc = parse(data, days);
  if (OB_SUCC(rc)) {
    val.set_date(days);
  }
  return rc;
}

RC DateType::to_string(const Value &val, string &result) const
{
  result = format(val.value_.int_value_);
  return RC::SUCCESS;
}
