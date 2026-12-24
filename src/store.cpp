#include "store.hpp"

bool Store::set_key_value(std::string_view key, std::string_view val){
    if(key.size() > KEY_MAX_SIZE || val.size() > VALUE_MAX_SIZE) return false;
    return store.set(key, val);
}

const std::string* Store::get_value(std::string_view key) const {
    if(key.size() > KEY_MAX_SIZE ) return nullptr;
    return store.get(key);
}

bool Store::del_key_val(std::string_view key){
    return store.erase(key);
}

bool Store::exists_key(std::string_view key){
    return store.contains(key);
}