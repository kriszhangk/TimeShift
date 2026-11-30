// TimeShift - target time parsing / formatting helpers.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <stdint.h>
#include <string>

// Parses YYYY-MM-DD[ HH:MM[:SS[.fff]]] (local time by default). Also accepts
// a T separator and trailing UTC / Z / LOCAL; fractions use 1-3 decimal digits.
// Returns a 100ns FILETIME value and rejects trailing text / invalid dates.
bool TsParseTargetTime(const std::wstring& text, int64_t* utc100ns, std::wstring* error);

// Converts a SYSTEMTIME expressed in local time into a UTC 100ns timestamp.
bool TsLocalSystemTimeToUtc(const SYSTEMTIME& local, SYSTEMTIME& utc, std::wstring* error);
bool TsLocalSystemTimeToUtc100ns(const SYSTEMTIME& local, int64_t* utc100ns, std::wstring* error);

std::wstring TsFormatUtc(int64_t utc100ns, int fracDigits = 3);
std::wstring TsFormatLocal(int64_t utc100ns, int fracDigits = 3);
std::wstring TsFormatUtcIso(int64_t utc100ns);          // 2020-05-01T04:00:00 (no fraction)
int64_t      TsNowUtc100ns();
int64_t      TsUtc100nsToUnixSeconds(int64_t utc100ns);
bool         TsUtcToLocalSystemTime(int64_t utc100ns, SYSTEMTIME& out);
