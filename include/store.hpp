#pragma once

#include <unordered_map>
#include <utility>
#include <string>

#include "global.hpp"

class Store{
    public:
    bool set_key_value(std::string_view key, std::string_view val);

    const std::string* get_value(std::string_view key) const;

    bool del_key_val(std::string_view key);
    
    bool exists_key(std::string_view key);

    Store(){
        lookup_key_.reserve(KEY_MAX_SIZE);
    }

    private:
    std::unordered_map<std::string, std::string> store;
    mutable std::string lookup_key_;
};
