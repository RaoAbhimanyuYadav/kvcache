#pragma once

#include <cstdint>

#define KEY_MAX_SIZE 64
#define VALUE_MAX_SIZE 64
#define VALUE_MAX_SIZE_DIGITS 2

constexpr int MAX_EVENTS = 64;
constexpr int BUFFER_SIZE = 4096;

constexpr std::size_t kKeys = static_cast<std::size_t>(1) << 20; // 1 million keys
constexpr std::size_t kMaxKeySize = 64;
constexpr std::size_t kMaxValueSize = 64;

constexpr std::size_t kParserCompactionThreshold = 1024;
constexpr std::size_t kMaxRespLineLength = 64;
constexpr std::int64_t kMaxBulkStringLength = 64;
constexpr std::int64_t kMaxArrayLength = 4;
constexpr std::size_t kMaxNestingDepth = 1;

constexpr std::string_view kPongReply = "+PONG\r\n";
constexpr std::string_view kNullBulk  = "$-1\r\n";