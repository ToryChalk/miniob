/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "sql/stmt/update_stmt.h"

#include "common/log/log.h"
#include "sql/stmt/filter_stmt.h"
#include "storage/db/db.h"
#include "storage/table/table.h"

UpdateStmt::UpdateStmt(Table *table, const FieldMeta *field, const Value &value, FilterStmt *filter)
    : table_(table), field_(field), value_(value), filter_stmt_(filter)
{}

UpdateStmt::~UpdateStmt() { delete filter_stmt_; }

RC UpdateStmt::create(Db *db, const UpdateSqlNode &update, Stmt *&stmt)
{
  if (db == nullptr || update.relation_name.empty() || update.attribute_name.empty()) {
    return RC::INVALID_ARGUMENT;
  }

  Table *table = db->find_table(update.relation_name.c_str());
  if (table == nullptr) {
    LOG_WARN("no such table. db=%s, table=%s", db->name(), update.relation_name.c_str());
    return RC::SCHEMA_TABLE_NOT_EXIST;
  }

  const FieldMeta *field = table->table_meta().field(update.attribute_name.c_str());
  if (field == nullptr) {
    LOG_WARN("no such field. table=%s, field=%s", update.relation_name.c_str(), update.attribute_name.c_str());
    return RC::SCHEMA_FIELD_NOT_EXIST;
  }

  Value value = update.value;
  if (value.attr_type() != field->type()) {
    Value cast_value;
    RC rc = Value::cast_to(value, field->type(), cast_value);
    if (OB_FAIL(rc)) {
      LOG_WARN("cannot cast update value to field type. field=%s, from=%d, to=%d",
          field->name(), value.attr_type(), field->type());
      return RC::SCHEMA_FIELD_TYPE_MISMATCH;
    }
    value = cast_value;
  }

  if (field->type() == AttrType::CHARS && value.length() >= field->len()) {
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }
  if (field->type() == AttrType::VECTORS && value.length() > field->len()) {
    return RC::SCHEMA_FIELD_TYPE_MISMATCH;
  }

  FilterStmt *filter = nullptr;
  RC rc = FilterStmt::create(db, table, nullptr, update.conditions.data(),
      static_cast<int>(update.conditions.size()), filter);
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to create update filter. rc=%s", strrc(rc));
    delete filter;
    return rc;
  }

  stmt = new UpdateStmt(table, field, value, filter);
  return RC::SUCCESS;
}
