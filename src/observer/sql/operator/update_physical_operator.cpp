/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "sql/operator/update_physical_operator.h"

#include "common/log/log.h"
#include "sql/expr/tuple.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"

RC UpdatePhysicalOperator::open(Trx *trx)
{
  if (children_.size() != 1) {
    LOG_WARN("update operator must have exactly one child");
    return RC::INTERNAL;
  }

  matched_rids_.clear();
  PhysicalOperator *child = children_[0].get();
  RC rc = child->open(trx);
  if (OB_FAIL(rc)) {
    return rc;
  }

  // Do not update an index while it may still be used by the child scanner.
  // Keeping RIDs costs O(k) rather than O(k * record_size) for k matched rows.
  while (OB_SUCC(rc = child->next())) {
    Tuple *tuple = child->current_tuple();
    RowTuple *row_tuple = dynamic_cast<RowTuple *>(tuple);
    if (row_tuple == nullptr) {
      child->close();
      return RC::INTERNAL;
    }
    matched_rids_.push_back(row_tuple->record().rid());
  }
  if (rc != RC::RECORD_EOF) {
    child->close();
    return rc;
  }
  rc = child->close();
  if (OB_FAIL(rc)) {
    return rc;
  }

  for (const RID &rid : matched_rids_) {
    Record old_record;
    rc = table_->get_record(rid, old_record);
    if (OB_FAIL(rc)) {
      return rc;
    }

    Record new_record;
    rc = new_record.copy_data(old_record.data(), old_record.len());
    if (OB_FAIL(rc)) {
      return rc;
    }
    new_record.set_rid(old_record.rid());

    rc = table_->set_value_to_record(new_record.data(), value_, field_);
    if (OB_FAIL(rc)) {
      return rc;
    }

    const char *old_field = old_record.data() + field_->offset();
    const char *new_field = new_record.data() + field_->offset();
    if (memcmp(old_field, new_field, field_->len()) == 0) {
      continue;
    }

    rc = trx->update_record(table_, old_record, new_record);
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to update record. table=%s, rid=%s, rc=%s",
          table_->name(), rid.to_string().c_str(), strrc(rc));
      return rc;
    }
  }

  return RC::SUCCESS;
}
