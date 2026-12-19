#include "store.hpp"

bool Store::set_key_value(const std::string& key, const std::string& val){
    if(key.size() > KEY_MAX_SIZE || val.size() > VALUE_MAX_SIZE) return false;
    store[key] = val;
    return true;
}

const std::string* Store::get_value(const std::string& key) const {
    auto it = store.find(key);
    if (it == store.end()) return nullptr;
    return &it->second;
}

bool Store::del_key_val(const std::string& key){
    return store.erase(key);
}

bool Store::exists_key(const std::string& key){
    if( store.find(key) == store.end()) return false;
    return true;
}