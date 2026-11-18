/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#pragma once

#include "sql/stmt/stmt.h"
#include "storage/field/field_meta.h"

class FilterStmt;
class Table;

class UpdateStmt : public Stmt
{
public:
  UpdateStmt(Table *table, const FieldMeta *field, const Value &value, FilterStmt *filter);
  ~UpdateStmt() override;

  StmtType type() const override { return StmtType::UPDATE; }

  static RC create(Db *db, const UpdateSqlNode &update_sql, Stmt *&stmt);

  Table *table() const { return table_; }
  const FieldMeta *field() const { return field_; }
  const Value &value() const { return value_; }
  FilterStmt *filter_stmt() const { return filter_stmt_; }

private:
  Table *table_ = nullptr;
  const FieldMeta *field_ = nullptr;
  Value value_;
  FilterStmt *filter_stmt_ = nullptr;
};
