#include "test.hpp" // IWYU pragma: keep

#include "export/json_string.hpp"

#include <nlohmann/json.hpp>

#include <random>
#include <string>

namespace {

// The result of append_json_string, or "throws".
std::string ours(const std::string& s) {
    std::string out{"x"};
    try {
        append_json_string(out, s);
    } catch (const nlohmann::json::type_error&) {
        return "throws";
    }
    REQUIRE(out[0] == 'x');
    return out.substr(1);
}

// What nlohmann::json writes, or "throws".
std::string theirs(const std::string& s) {
    try {
        return nlohmann::json(s).dump();
    } catch (const nlohmann::json::type_error&) {
        return "throws";
    }
}

} // anonymous namespace

TEST_CASE("JSON strings: escapes") {
    REQUIRE(ours("") == R"("")");
    REQUIRE(ours("abc") == R"("abc")");
    REQUIRE(ours("a\"b\\c") == R"("a\"b\\c")");
    REQUIRE(ours("\b\t\n\f\r") == R"("\b\t\n\f\r")");
    REQUIRE(ours(std::string{"\x00\x01\x1f\x7f", 4}) == "\"\\u0000\\u0001\\u001f\x7f\"");
    REQUIRE(ours("Gen\xc3\xa8ve \xe2\x82\xac \xf0\x9f\x8c\x8d") == "\"Gen\xc3\xa8ve \xe2\x82\xac \xf0\x9f\x8c\x8d\"");
}

TEST_CASE("JSON strings: invalid UTF-8 throws as nlohmann does") {
    for (const char* bad : {"\x80", "\xc0\xaf", "\xc1\xbf", "\xc3", "\xe0\x80\xaf", "\xed\xa0\x80",
                            "\xf0\x80\x80\xaf", "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xff", "a\xe2\x82"}) {
        REQUIRE(ours(bad) == "throws");
        REQUIRE(theirs(bad) == "throws");
    }
}

TEST_CASE("JSON strings: every one- and two-byte string matches nlohmann") {
    for (int a = 0; a < 256; ++a) {
        const std::string one(1, static_cast<char>(a));
        REQUIRE(ours(one) == theirs(one));
        for (int b = 0; b < 256; ++b) {
            const std::string two{static_cast<char>(a), static_cast<char>(b)};
            REQUIRE(ours(two) == theirs(two));
        }
    }
}

TEST_CASE("JSON strings: random strings match nlohmann") {
    std::mt19937 gen{42}; // NOLINT(cert-msc32-c,cert-msc51-cpp)
    // Bytes weighted towards ASCII, escapes and UTF-8 lead and
    // continuation bytes, so that both valid and invalid sequences occur.
    const std::string alphabet{"aZ \"\\\b\n\x01\x1f\x7f\x80\x8f\x90\x9f\xa0\xbf\xc2\xdf\xe0\xed\xef\xf0\xf4\xf5\xff"};
    std::uniform_int_distribution<std::size_t> pick{0, alphabet.size() - 1};
    std::uniform_int_distribution<int> length{0, 12};
    for (int n = 0; n < 200000; ++n) {
        std::string s;
        for (int k = length(gen); k > 0; --k) {
            s += alphabet[pick(gen)];
        }
        REQUIRE(ours(s) == theirs(s));
    }
}
