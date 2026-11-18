/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#pragma once

#include "sql/stmt/stmt.h"

class DropTableStmt : public Stmt
{
public:
  explicit DropTableStmt(const string &table_name) : table_name_(table_name) {}
  ~DropTableStmt() override = default;

  StmtType type() const override { return StmtType::DROP_TABLE; }
  const string &table_name() const { return table_name_; }

  static RC create(Db *db, const DropTableSqlNode &drop_table, Stmt *&stmt);

private:
  string table_name_;
};
