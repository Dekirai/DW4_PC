#pragma once

// printf's e / E / f / g / G conversions of a double with the same text on
// every platform (Lua 4's string.format, src/engine/lua_host.cpp;
// docs/ANDROID.md "Determinism across platforms"). The digits come from
// std::to_chars with a precision, which the C++ standard defines as printf's
// conversion in the "C" locale and which MSVC's STL and libc++ compute with
// the same exact algorithm, never from the host's printf: Bionic's %g keeps
// a trailing zero after an exact tie (923259740348605 as %.14g:
// "9.2325974034860e+14", where UCRT and the C standard give
// "9.232597403486e+14"). A NaN prints as the canonical NaN ("nan"; UCRT
// printed x86's default NaN as "-nan(ind)"). The flags "-+ 0", the width and
// the precision behave as printf's; the '#' flag goes to snprintf (it keeps
// the trailing zeros, so the libraries agree).
#include "dw4/sim_math.hpp"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <system_error>

namespace dw4::sim {

// spec: the conversion as printf takes it, "%" and the flags, the width and
// the precision ("%-08.3"), without the conversion letter.
inline std::string format_number(std::string_view spec, char conversion, double value) {
    std::size_t at = spec.empty() || spec.front() != '%' ? 0 : 1;
    bool left = false, plus = false, space = false, alternate = false, zeros = false;
    for (; at < spec.size(); ++at) {
        const char c = spec[at];
        if (c == '-') left = true;
        else if (c == '+') plus = true;
        else if (c == ' ') space = true;
        else if (c == '#') alternate = true;
        else if (c == '0') zeros = true;
        else break;
    }
    std::size_t width = 0;
    for (; at < spec.size() && spec[at] >= '0' && spec[at] <= '9'; ++at) width = width * 10 + std::size_t(spec[at] - '0');
    int precision = 6;
    if (at < spec.size() && spec[at] == '.') {
        precision = 0;
        for (++at; at < spec.size() && spec[at] >= '0' && spec[at] <= '9'; ++at) precision = precision * 10 + (spec[at] - '0');
    }
    value = canonical(value);
    const bool upper = conversion == 'E' || conversion == 'G';
    if (alternate || at != spec.size() || (conversion != 'e' && conversion != 'E' && conversion != 'f' && conversion != 'g' && conversion != 'G')) {
        // (The '#' flag, or anything this does not parse: printf itself.)
        char buffer[512];
        std::snprintf(buffer, sizeof buffer, (std::string(spec) + conversion).c_str(), value);
        return buffer;
    }
    std::chars_format format = std::chars_format::general;
    if (conversion == 'e' || conversion == 'E') format = std::chars_format::scientific;
    if (conversion == 'f') format = std::chars_format::fixed;
    if (format == std::chars_format::general && precision == 0) precision = 1; // (printf's %.0g is %.1g)
    std::string body(std::size_t(precision) + 400, '\0'); // (%f of 1e308: 309 digits, the point, the precision)
    const auto [end, error] = std::to_chars(body.data(), body.data() + body.size(), value, format, precision);
    if (error != std::errc{}) return {};
    body.resize(std::size_t(end - body.data()));
    if (upper)
        for (char& c : body)
            if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    const bool negative = !body.empty() && body.front() == '-';
    if (!negative && (plus || space)) body.insert(body.begin(), plus ? '+' : ' ');
    if (body.size() < width) {
        const std::size_t pad = width - body.size();
        const bool finite = value - value == 0.0; // (not inf, not NaN: those pad with spaces)
        if (left)
            body.append(pad, ' ');
        else if (zeros && finite)
            body.insert(body.begin() + ((negative || plus || space) ? 1 : 0), pad, '0');
        else
            body.insert(body.begin(), pad, ' ');
    }
    if (body.size() > 511) body.resize(511); // (as the 512-byte buffer of printf's caller)
    return body;
}

// A Lua number as text where the port's host functions take a string
// (lua_host.cpp text_of): an integral value as its integer digits, any
// other as printf's "%f" (std::to_string's text). Integral values from
// 2^63 on (and the infinities) take "%f" too: the conversion to long long
// is undefined there (x86 made LLONG_MIN of them, AArch64 saturates).
inline std::string number_text(double n) {
    if (std::floor(n) == n && n > -0x1p63 && n < 0x1p63) return std::to_string(static_cast<long long>(n));
    return format_number("%", 'f', n);
}

// The engine's vector text "V<x,y,z>" (lua_host.cpp: MDLgetPosStr and its
// kin, PLAYERgetPosStr, PLAYERgetDataStr), printf's "%f" of each component
// through format_number: a NaN is "nan" on every platform (UCRT printed
// x86's default NaN "-nan(ind)", Bionic AArch64's "nan": strings of other
// lengths, so another Lua heap count and STATEHASH on the two platforms).
inline std::string vector_text(double x, double y, double z) {
    return "V<" + format_number("%", 'f', x) + "," + format_number("%", 'f', y) + "," + format_number("%", 'f', z) + ">";
}

// Its reading (engine.cpp, a packet text's 'V' piece without the 'V'): what
// sscanf(" < %f , %f , %f > ") took, the numbers through std::from_chars
// (correctly rounded to float on every platform, as the hosts' strtof, but
// never the host's library): white space anywhere around the marks, a '+'
// before a number; the components read before the first that does not parse
// are kept (the rest stay as they were), as sscanf's.
inline void parse_vector_text(std::string_view text, float& x, float& y, float& z) {
    std::size_t at = 0;
    const auto skip = [&] {
        while (at < text.size() && (text[at] == ' ' || (text[at] >= '\t' && text[at] <= '\r'))) ++at;
    };
    const auto mark = [&](char c) {
        skip();
        if (at >= text.size() || text[at] != c) return false;
        ++at;
        return true;
    };
    if (!mark('<')) return;
    float* const out[3] = {&x, &y, &z};
    for (int i = 0; i < 3; ++i) {
        if (i > 0 && !mark(',')) return;
        skip();
        if (at < text.size() && text[at] == '+' && at + 1 < text.size() && text[at + 1] != '-') ++at;
        float value = 0;
        const auto [end, error] = std::from_chars(text.data() + at, text.data() + text.size(), value);
        if (error == std::errc::invalid_argument) return;
        if (error == std::errc::result_out_of_range) {
            // (Beyond float's range: sscanf stored strtof's infinity or zero, from_chars leaves the value.)
            double wide = 0;
            std::from_chars(text.data() + at, text.data() + text.size(), wide);
            value = float(wide);
        }
        *out[i] = value;
        at = std::size_t(end - text.data());
    }
}

} // namespace dw4::sim
