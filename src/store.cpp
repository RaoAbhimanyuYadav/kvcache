#include "store.hpp"

bool Store::set_key_value(std::string_view key, std::string_view val){
    if(key.size() > KEY_MAX_SIZE || val.size() > VALUE_MAX_SIZE) return false;
    lookup_key_.assign(key.data(), key.size());
    store[lookup_key_] = val;
    return true;
}

const std::string* Store::get_value(std::string_view key) const {
    lookup_key_.assign(key.data(), key.size()); /* reuses capacity, no malloc */
    auto it = store.find(lookup_key_);
    if (it == store.end()) return nullptr;
    return &it->second;
}

bool Store::del_key_val(std::string_view key){
    lookup_key_.assign(key.data(), key.size());
    return store.erase(lookup_key_);
}

bool Store::exists_key(std::string_view key){
    lookup_key_.assign(key.data(), key.size());
    if(store.find(lookup_key_) == store.end()) return false;
    return true;
}