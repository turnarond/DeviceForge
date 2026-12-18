#pragma once
#include <string>

// JSON 字符串反转义；未知转义原样保留。
inline std::string unescapeJsonString(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] != '\\' || i + 1 >= in.size()) {
            out += in[i];
            continue;
        }
        const char n = in[++i];
        switch (n) {
        case '\\': out += '\\'; break;
        case '"':  out += '"';  break;
        case 'n':  out += '\n'; break;
        case 'r':  out += '\r'; break;
        case 't':  out += '\t'; break;
        default:   out += '\\'; out += n; break;
        }
    }
    return out;
}
