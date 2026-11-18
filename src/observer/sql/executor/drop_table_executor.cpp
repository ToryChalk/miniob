/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "sql/executor/drop_table_executor.h"

#include "event/session_event.h"
#include "event/sql_event.h"
#include "session/session.h"
#include "sql/stmt/drop_table_stmt.h"
#include "storage/db/db.h"

RC DropTableExecutor::execute(SQLStageEvent *sql_event)
{
  Stmt *stmt = sql_event->stmt();
  if (stmt == nullptr || stmt->type() != StmtType::DROP_TABLE) {
    return RC::INVALID_ARGUMENT;
  }

  auto *drop_stmt = static_cast<DropTableStmt *>(stmt);
  Session *session = sql_event->session_event()->session();
  return session->get_current_db()->drop_table(drop_stmt->table_name().c_str());
}
