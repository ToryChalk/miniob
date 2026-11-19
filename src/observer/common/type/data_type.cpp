/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
*/

#include "common/type/data_type.h"
#include "common/type/char_type.h"
#include "common/type/date_type.h"
#include "common/type/float_type.h"
#include "common/type/integer_type.h"
#include "common/type/vector_type.h"

// This array is indexed by AttrType; keep it in exactly the same order.
array<unique_ptr<DataType>, static_cast<int>(AttrType::MAXTYPE)> DataType::type_instances_ = {
    make_unique<DataType>(AttrType::UNDEFINED),
    make_unique<CharType>(),
    make_unique<IntegerType>(),
    make_unique<FloatType>(),
    make_unique<VectorType>(),
    make_unique<DataType>(AttrType::BOOLEANS),
    make_unique<DateType>(),
};
