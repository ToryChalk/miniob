/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "storage/record/lob_handler.h"
#include <climits>

RC LobFileHandler::create_file(const char *file_name)
{
  return file_.create_file(file_name);
}

RC LobFileHandler::open_file(const char *file_name)
{
  std::ifstream file(file_name);
  if (file.good()) {
    return file_.open_file(file_name);
  } else {
    return RC::FILE_NOT_EXIST;
  }
  return RC::INTERNAL;
}

RC LobFileHandler::insert_data(int64_t &offset, int64_t length, const char *data)
{
  if (data == nullptr || length <= 0 || length > INT_MAX) {
    return RC::INVALID_ARGUMENT;
  }
  std::lock_guard<std::mutex> guard(mutex_);
  RC       rc         = RC::SUCCESS;
  int64_t  out_size   = 0;
  int64_t end_offset = 0;
  rc                  = file_.append(length, data, &out_size, &end_offset);
  if (OB_FAIL(rc)) {
    return rc;
  }
  if (out_size != length) {
    return RC::IOERR_WRITE;
  }
  // WAL contains the locator, so its immutable payload must be durable first.
  rc = file_.sync();
  if (OB_FAIL(rc)) {
    return rc;
  }
  offset = end_offset;

  return rc;
}

RC LobFileHandler::get_data(int64_t offset, int64_t length, char *data)
{
  if (offset < 0 || length <= 0 || length > INT_MAX || offset > INT64_MAX - length || data == nullptr) {
    return RC::INVALID_ARGUMENT;
  }
  std::lock_guard<std::mutex> guard(mutex_);
  int64_t total = 0;
  while (total < length) {
    int64_t bytes_read = 0;
    RC rc = file_.read_at(offset + total, static_cast<int>(length - total), data + total, &bytes_read);
    if (OB_FAIL(rc)) {
      return rc;
    }
    if (bytes_read <= 0) {
      return RC::IOERR_READ;
    }
    total += bytes_read;
  }
  return RC::SUCCESS;
}
