#include <gtest/gtest.h>

#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>

#include "flat_hash_map.hpp"

TEST(FlatHashMapTest, BasicSetGetContainsErase) {
    FlatHashMap map(16);

    EXPECT_EQ(map.size(), 0u);
    EXPECT_FALSE(map.get("missing").has_value());
    EXPECT_FALSE(map.contains("missing"));
    EXPECT_FALSE(map.erase("missing"));

    EXPECT_TRUE(map.set("k1", "v1"));
    EXPECT_TRUE(map.set("k2", "v2"));
    EXPECT_EQ(map.size(), 2u);

    ASSERT_TRUE(map.get("k1").has_value());
    EXPECT_EQ(*map.get("k1"), "v1");
    EXPECT_TRUE(map.contains("k2"));

    EXPECT_TRUE(map.erase("k1"));
    EXPECT_EQ(map.size(), 1u);
    EXPECT_FALSE(map.get("k1").has_value());
    EXPECT_FALSE(map.contains("k1"));
    EXPECT_FALSE(map.erase("k1")); // second erase returns false

    ASSERT_TRUE(map.get("k2").has_value());
    EXPECT_EQ(*map.get("k2"), "v2");
}

TEST(FlatHashMapTest, UpdateExistingKeyInPlace) {
    FlatHashMap map(16);

    map.set("user:1", "short");
    map.set("user:1", "a_much_longer_value_that_exceeds_sso_buffer");
    EXPECT_EQ(map.size(), 1u);
    ASSERT_TRUE(map.get("user:1").has_value());
    EXPECT_EQ(*map.get("user:1"), "a_much_longer_value_that_exceeds_sso_buffer");

    map.set("user:1", "tiny");
    EXPECT_EQ(map.size(), 1u);
    ASSERT_TRUE(map.get("user:1").has_value());
    EXPECT_EQ(*map.get("user:1"), "tiny");

    map.set("user:1", "");
    EXPECT_EQ(map.size(), 1u);
    ASSERT_TRUE(map.get("user:1").has_value());
    EXPECT_EQ(*map.get("user:1"), "");
}

TEST(FlatHashMapTest, EmptyAndBinarySafeKeysAndValues) {
    FlatHashMap map(16);

    map.set("", "empty_key_val");
    ASSERT_TRUE(map.get("").has_value());
    EXPECT_EQ(*map.get(""), "empty_key_val");

    std::string bin_key("a\0b\0c", 5);
    std::string bin_val("x\0y\0z", 5);
    map.set(bin_key, bin_val);

    ASSERT_TRUE(map.get(bin_key).has_value());
    EXPECT_EQ(*map.get(bin_key), bin_val);
    EXPECT_FALSE(map.get("a").has_value()); // must not stop at embedded null
}

TEST(FlatHashMapTest, LargeInsertAndMultipleRehashes) {
    FlatHashMap map(16); // force many doublings
    constexpr int kCount = 20000;

    for (int i = 0; i < kCount; ++i) {
        std::string key = "key:" + std::to_string(i);
        std::string val = "val:" + std::to_string(i * 3);
        EXPECT_TRUE(map.set(key, val));
    }
    EXPECT_EQ(map.size(), static_cast<std::size_t>(kCount));

    for (int i = 0; i < kCount; ++i) {
        std::string key = "key:" + std::to_string(i);
        std::string expected = "val:" + std::to_string(i * 3);
        std::optional<std::string_view> actual = map.get(key);
        ASSERT_TRUE(actual.has_value()) << "Missing key: " << key;
        EXPECT_EQ(*actual, expected);
    }
}

TEST(FlatHashMapTest, TombstoneReuseAndNoDuplicates) {
    FlatHashMap map(16);

    // Fill close to load factor, delete most, then re-insert overlapping keys
    for (int i = 0; i < 100; ++i) {
        map.set("k" + std::to_string(i), "v" + std::to_string(i));
    }
    for (int i = 0; i < 90; ++i) {
        EXPECT_TRUE(map.erase("k" + std::to_string(i)));
    }
    EXPECT_EQ(map.size(), 10u);

    // Remaining 10 keys must still be reachable across tombstones
    for (int i = 90; i < 100; ++i) {
        auto val = map.get("k" + std::to_string(i));
        ASSERT_TRUE(val.has_value());
        EXPECT_EQ(*val, "v" + std::to_string(i));
    }

    // Updating a surviving key after tombstones must NOT create a duplicate
    for (int i = 90; i < 100; ++i) {
        map.set("k" + std::to_string(i), "updated_" + std::to_string(i));
    }
    EXPECT_EQ(map.size(), 10u);

    for (int i = 90; i < 100; ++i) {
        auto val = map.get("k" + std::to_string(i));
        ASSERT_TRUE(val.has_value());
        EXPECT_EQ(*val, "updated_" + std::to_string(i));
    }
}

TEST(FlatHashMapTest, HeavyTombstoneChurnTriggersRehash) {
    FlatHashMap map(16);

    // Repeatedly insert and delete unique keys while keeping live size == 1.
    // Without tombstone-aware rehashing, this would fill the table and infinite-loop.
    for (int i = 0; i < 5000; ++i) {
        std::string key = "ephemeral_" + std::to_string(i);
        map.set(key, "payload");
        ASSERT_TRUE(map.get(key).has_value());
        EXPECT_TRUE(map.erase(key));
        EXPECT_EQ(map.size(), 0u);
    }
}

TEST(FlatHashMapTest, RandomizedDifferentialAgainstStdUnorderedMap) {
    FlatHashMap flat(16);
    std::unordered_map<std::string, std::string> ref;

    std::mt19937 rng(42); // fixed seed for reproducibility
    std::uniform_int_distribution<int> op_dist(0, 99);
    std::uniform_int_distribution<int> key_dist(0, 500);
    std::uniform_int_distribution<int> val_dist(0, 100000);

    for (int step = 0; step < 50000; ++step) {
        std::string key = "key:" + std::to_string(key_dist(rng));
        int op = op_dist(rng);

        if (op < 45) {
            // SET
            std::string val = "val_" + std::to_string(val_dist(rng));
            flat.set(key, val);
            ref[key] = val;
        } else if (op < 75) {
            // GET
            std::optional<std::string_view> got = flat.get(key);
            auto it = ref.find(key);
            if (it == ref.end()) {
                EXPECT_FALSE(got.has_value()) << "step=" << step << " key=" << key;
            } else {
                ASSERT_TRUE(got.has_value()) << "step=" << step << " key=" << key;
                EXPECT_EQ(*got, it->second) << "step=" << step << " key=" << key;
            }
        } else {
            // ERASE
            bool flat_erased = flat.erase(key);
            bool ref_erased = (ref.erase(key) > 0);
            EXPECT_EQ(flat_erased, ref_erased) << "step=" << step << " key=" << key;
        }

        ASSERT_EQ(flat.size(), ref.size()) << "step=" << step;
    }
}