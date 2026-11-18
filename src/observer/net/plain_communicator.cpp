/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

//
// Created by Wangyunlai on 2023/06/25.
//

#include "net/plain_communicator.h"
#include "common/io/io.h"
#include "common/log/log.h"
#include "event/session_event.h"
#include "net/buffered_writer.h"
#include "session/session.h"
#include "sql/expr/tuple.h"

#include <algorithm>
#include <cstring>

PlainCommunicator::PlainCommunicator()
{
  send_message_delimiter_.assign(1, '\0');
  debug_message_prefix_.resize(2);
  debug_message_prefix_[0] = '#';
  debug_message_prefix_[1] = ' ';
}

RC PlainCommunicator::read_event(SessionEvent *&event)
{
  event = nullptr;

  // Keep small requests cheap while allowing SQL containing large vector literals.
  constexpr size_t max_packet_size = 1024 * 1024;
  vector<char> buf(8192);
  size_t data_len = 0;

  // 持续接收消息，直到遇到'\0'。将'\0'遇到的后续数据直接丢弃没有处理，因为目前仅支持一收一发的模式
  while (data_len < max_packet_size) {
    if (data_len == buf.size()) {
      buf.resize(std::min(buf.size() * 2, max_packet_size));
    }
    char *read_start = buf.data() + data_len;
    const ssize_t read_len = ::read(fd_, read_start, buf.size() - data_len);
    if (read_len < 0) {
      if (errno == EAGAIN || errno == EINTR) {
        continue;
      }
      LOG_ERROR("Failed to read socket of %s, %s", addr(), strerror(errno));
      return RC::IOERR_READ;
    }
    if (read_len == 0) {
      LOG_INFO("The peer has been closed %s", addr());
      return RC::IOERR_CLOSE;
    }

    const auto *terminator = static_cast<const char *>(memchr(read_start, '\0', read_len));
    if (terminator != nullptr) {
      const size_t query_len = terminator - buf.data();
      LOG_INFO("receive command(size=%zu): %s", query_len + 1, buf.data());
      event = new SessionEvent(this);
      event->set_query(string(buf.data(), query_len));
      return RC::SUCCESS;
    }

    data_len += read_len;
  }

  LOG_WARN("SQL packet has no terminator within %zu bytes", max_packet_size);
  return RC::IOERR_TOO_LONG;
}

RC PlainCommunicator::write_state(SessionEvent *event, bool &need_disconnect)
{
  SqlResult    *sql_result   = event->sql_result();
  const int     buf_size     = 2048;
  char         *buf          = new char[buf_size];
  const string &state_string = sql_result->state_string();
  if (state_string.empty()) {
    const char *result = RC::SUCCESS == sql_result->return_code() ? "SUCCESS" : "FAILURE";
    snprintf(buf, buf_size, "%s\n", result);
  } else {
    snprintf(buf, buf_size, "%s > %s\n", strrc(sql_result->return_code()), state_string.c_str());
  }

  RC rc = writer_->writen(buf, strlen(buf));
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to send data to client. err=%s", strerror(errno));
    need_disconnect = true;
    delete[] buf;
    return RC::IOERR_WRITE;
  }

  need_disconnect = false;
  delete[] buf;

  return RC::SUCCESS;
}

RC PlainCommunicator::write_debug(SessionEvent *request, bool &need_disconnect)
{
  if (!session_->sql_debug_on()) {
    return RC::SUCCESS;
  }

  SqlDebug &sql_debug = request->sql_debug();

  const list<string> &debug_infos = sql_debug.get_debug_infos();
  for (auto &debug_info : debug_infos) {
    RC rc = writer_->writen(debug_message_prefix_.data(), debug_message_prefix_.size());
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to send data to client. err=%s", strerror(errno));
      need_disconnect = true;
      return RC::IOERR_WRITE;
    }

    rc = writer_->writen(debug_info.data(), debug_info.size());
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to send data to client. err=%s", strerror(errno));
      need_disconnect = true;
      return RC::IOERR_WRITE;
    }

    char newline = '\n';

    rc = writer_->writen(&newline, 1);
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to send new line to client. err=%s", strerror(errno));
      need_disconnect = true;
      return RC::IOERR_WRITE;
    }
  }

  need_disconnect = false;
  return RC::SUCCESS;
}

RC PlainCommunicator::write_result(SessionEvent *event, bool &need_disconnect)
{
  RC rc = write_result_internal(event, need_disconnect);
  if (!need_disconnect) {
    RC rc1 = write_debug(event, need_disconnect);
    if (OB_FAIL(rc1)) {
      LOG_WARN("failed to send debug info to client. rc=%s, err=%s", strrc(rc), strerror(errno));
    }
  }
  if (!need_disconnect) {
    rc = writer_->writen(send_message_delimiter_.data(), send_message_delimiter_.size());
    if (OB_FAIL(rc)) {
      LOG_ERROR("Failed to send data back to client. ret=%s, error=%s", strrc(rc), strerror(errno));
      need_disconnect = true;
      return rc;
    }
  }
  RC flush_rc = writer_->flush();
  if (OB_FAIL(flush_rc)) {
    need_disconnect = true;
    return flush_rc;
  }
  return rc;
}

RC PlainCommunicator::write_result_internal(SessionEvent *event, bool &need_disconnect)
{
  RC rc = RC::SUCCESS;

  need_disconnect = true;

  SqlResult *sql_result = event->sql_result();

  if (RC::SUCCESS != sql_result->return_code() || !sql_result->has_operator()) {
    return write_state(event, need_disconnect);
  }

  rc = sql_result->open();
  if (OB_FAIL(rc)) {
    sql_result->close();
    sql_result->set_return_code(rc);
    return write_state(event, need_disconnect);
  }

  const TupleSchema &schema   = sql_result->tuple_schema();
  const int          cell_num = schema.cell_num();

  // Keep the header pending until the first row can be sent, or EOF confirms an empty result.
  string response;
  for (int i = 0; i < cell_num; i++) {
    if (i != 0) {
      response += " | ";
    }
    const char *alias = schema.cell_at(i).alias();
    if (alias != nullptr) {
      response += alias;
    }
  }
  if (cell_num > 0) {
    response += '\n';
  }

  need_disconnect = false;
  if (event->session()->get_execution_mode() == ExecutionMode::CHUNK_ITERATOR
      && event->session()->used_chunk_mode()) {
    rc = write_chunk_result(sql_result, response, need_disconnect);
  } else {
    rc = write_tuple_result(sql_result, response, need_disconnect);
  }

  const RC close_rc = sql_result->close();
  if (need_disconnect) {
    return rc;
  }
  if (OB_SUCC(rc)) {
    rc = close_rc;
  }
  if (OB_FAIL(rc) || cell_num == 0) {
    sql_result->set_return_code(rc);
    return write_state(event, need_disconnect);
  }

  if (!response.empty()) {
    return write_row(response, need_disconnect);
  }
  return rc;
}

RC PlainCommunicator::write_row(string &response, bool &need_disconnect)
{
  const RC rc = writer_->writen(response.data(), response.size());
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to send data to client. err=%s", strerror(errno));
    need_disconnect = true;
  }
  response.clear();
  return rc;
}

RC PlainCommunicator::write_tuple_result(SqlResult *sql_result, string &response, bool &need_disconnect)
{
  RC rc = RC::SUCCESS;
  Tuple *tuple = nullptr;
  while (RC::SUCCESS == (rc = sql_result->next_tuple(tuple))) {
    assert(tuple != nullptr);

    int cell_num = tuple->cell_num();
    for (int i = 0; i < cell_num; i++) {
      if (i != 0) {
        response += " | ";
      }

      Value value;
      rc = tuple->cell_at(i, value);
      if (rc != RC::SUCCESS) {
        LOG_WARN("failed to get tuple cell value. rc=%s", strrc(rc));
        return rc;
      }

      response += value.to_string();
    }

    response += '\n';
    rc = write_row(response, need_disconnect);
    if (OB_FAIL(rc)) {
      return rc;
    }
  }

  if (rc == RC::RECORD_EOF) {
    rc = RC::SUCCESS;
  }
  return rc;
}

RC PlainCommunicator::write_chunk_result(SqlResult *sql_result, string &response, bool &need_disconnect)
{
  RC rc = RC::SUCCESS;
  Chunk chunk;
  while (RC::SUCCESS == (rc = sql_result->next_chunk(chunk))) {
    int col_num = chunk.column_num();
    for (int row_idx = 0; row_idx < chunk.rows(); row_idx++) {
      for (int col_idx = 0; col_idx < col_num; col_idx++) {
        if (col_idx != 0) {
          response += " | ";
        }
        response += chunk.get_value(col_idx, row_idx).to_string();
      }
      response += '\n';
      rc = write_row(response, need_disconnect);
      if (OB_FAIL(rc)) {
        return rc;
      }
    }
    chunk.reset();
  }

  if (rc == RC::RECORD_EOF) {
    rc = RC::SUCCESS;
  }
  return rc;
}
