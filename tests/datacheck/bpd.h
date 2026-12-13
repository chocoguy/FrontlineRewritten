#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct BpdStats {
    long files = 0, records = 0, scripts = 0, groups = 0;
    long mostRecords = 0;
    std::string mostRecordsIn;
    std::map<int, long> types;  // record type -> count
};

bool CheckBPD(const std::string& name, const std::vector<uint8_t>& file, BpdStats& stats);
