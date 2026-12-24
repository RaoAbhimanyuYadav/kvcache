#pragma once

#include <utility>
#include <string>

#include "flat_hash_map.hpp"
#include "global.hpp"

class Store{
    public:
    bool set_key_value(std::string_view key, std::string_view val);

    const std::string* get_value(std::string_view key) const;

    bool del_key_val(std::string_view key);
    
    bool exists_key(std::string_view key);

    Store(){
        store = FlatHashMap(kKeys);
    }

    private:
    FlatHashMap store;
};
