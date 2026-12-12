#ifndef EXPORT_JSON_STRING_HPP
#define EXPORT_JSON_STRING_HPP

/*

Osmium -- OpenStreetMap data manipulation command line tool
https://osmcode.org/osmium-tool/

Copyright (C) 2013-2026  Jochen Topf <jochen@topf.org>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.

*/

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstring>
#include <string>

namespace detail {

    // The length of the UTF-8 sequence starting at s[i] (of len bytes), or
    // 0 if it isn't valid UTF-8: no overlong forms, surrogates or code
    // points past U+10FFFF, as nlohmann::json requires.
    inline std::size_t utf8_sequence_length(const unsigned char* s, std::size_t i, std::size_t len) noexcept {
        const unsigned char c = s[i];
        const auto cont = [&](std::size_t k, unsigned char lo = 0x80, unsigned char hi = 0xBF) {
            return i + k < len && s[i + k] >= lo && s[i + k] <= hi;
        };
        if (c >= 0xC2 && c <= 0xDF) {
            return cont(1) ? 2 : 0;
        }
        if (c == 0xE0) {
            return cont(1, 0xA0) && cont(2) ? 3 : 0;
        }
        if ((c >= 0xE1 && c <= 0xEC) || c == 0xEE || c == 0xEF) {
            return cont(1) && cont(2) ? 3 : 0;
        }
        if (c == 0xED) {
            return cont(1, 0x80, 0x9F) && cont(2) ? 3 : 0;
        }
        if (c == 0xF0) {
            return cont(1, 0x90) && cont(2) && cont(3) ? 4 : 0;
        }
        if (c >= 0xF1 && c <= 0xF3) {
            return cont(1) && cont(2) && cont(3) ? 4 : 0;
        }
        if (c == 0xF4) {
            return cont(1, 0x80, 0x8F) && cont(2) && cont(3) ? 4 : 0;
        }
        return 0;
    }

} // namespace detail

/**
 * Append s (len bytes) to out as a JSON string, in quotes: the same text as
 * nlohmann::json's dump() of it, without building a json value. Quotes,
 * backslashes and control characters are escaped as nlohmann does ("\n",
 * "\u001f"); everything else, UTF-8 included, is copied. A string that isn't
 * valid UTF-8 is handed to nlohmann, which throws its usual type_error.
 */
inline void append_json_string(std::string& out, const char* s, std::size_t len) {
    static constexpr const char* hex = "0123456789abcdef";
    const auto* u = reinterpret_cast<const unsigned char*>(s);
    const std::size_t start = out.size();
    out += '"';
    std::size_t run = 0; // start of the bytes not yet copied
    std::size_t i = 0;
    while (i < len) {
        const unsigned char c = u[i];
        if (c >= 0x80) {
            const std::size_t n = detail::utf8_sequence_length(u, i, len);
            if (n == 0) {
                out.resize(start);
                out += nlohmann::json(std::string(s, len)).dump(); // throws
                return;
            }
            i += n;
            continue;
        }
        if (c >= 0x20 && c != '"' && c != '\\') {
            ++i;
            continue;
        }
        out.append(s + run, i - run);
        out += '\\';
        switch (c) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '\b': out += 'b'; break;
            case '\t': out += 't'; break;
            case '\n': out += 'n'; break;
            case '\f': out += 'f'; break;
            case '\r': out += 'r'; break;
            default:
                out += "u00";
                out += hex[c >> 4U];
                out += hex[c & 0xFU];
        }
        run = ++i;
    }
    out.append(s + run, len - run);
    out += '"';
}

inline void append_json_string(std::string& out, const char* s) {
    append_json_string(out, s, std::strlen(s));
}

inline void append_json_string(std::string& out, const std::string& s) {
    append_json_string(out, s.data(), s.size());
}

#endif // EXPORT_JSON_STRING_HPP
