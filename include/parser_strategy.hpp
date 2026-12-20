#pragma once

#include <iostream>
#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include "global.hpp"

struct RESPObj;
using RESPArray = std::vector<RESPObj>;

struct RESPObj{
    std::variant<std::string, RESPArray, int64_t, std::nullptr_t> value;
};

// Helper utility to match types in std::visit
template<class... Ts> struct overloaded : Ts... { using Ts::operator()...; };
template<class... Ts> overloaded(Ts...) -> overloaded<Ts...>;

enum class ParseResult {
    Success,
    Failure,
    Rejection
};


class ParserStrategy{
    public:
    ParserStrategy():pos(0){}
    virtual void feed(const char* chunk, std::size_t size) = 0;
    virtual ParseResult try_parse_command(std::vector<std::string_view>& out_args, std::string_view& err_out) = 0;
    virtual ParseResult try_parse(RESPObj &out_obj) = 0;
    virtual void  extract_resp_obj(const RESPObj &obj, int depth=0) const = 0;
    virtual std::vector<std::string> get_command_array(const RESPObj &obj) const = 0;
    void clear(){
        data.clear();
        pos = 0;
    }
    protected:
    std::string data;
    size_t pos;

};
