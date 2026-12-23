// levelfile.lfc: a stage's list of resources, each a type and some fields.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "types.h"

// A field: its string (lower case, a string field with a non-zero offset) or
// its number. An empty string field is 0, as the game reads it: stages differ
// in the kind they give an empty field.
struct Field {
    bool isString = false;
    std::string text;
    s32 value = 0;
};

struct Record {
    int type;
    std::vector<Field> fields;
};

bool ReadLfc(const std::vector<uint8_t>& lfc, std::vector<Record>& out);

std::string Lower(std::string s);
