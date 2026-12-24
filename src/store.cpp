#include "store.hpp"

bool Store::set_key_value(std::string_view key, std::string_view val){
    return store.set(key, val);
}

std::optional<std::string_view> Store::get_value(std::string_view key) const {
    return store.get(key);
}

bool Store::del_key_val(std::string_view key){
    return store.erase(key);
}

bool Store::exists_key(std::string_view key){
    return store.contains(key);
}