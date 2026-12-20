#pragma once
#include <cstdio>
#include <fcntl.h>
#include <io.h>

// 把日志流切到 UTF-8 文本模式：宽字符输出经 CRT 转为 UTF-8 写入，
// 避免 C locale 下中文被替换成 '?'（更新日志的可读性是排障证据）。
inline bool initUtf8Log(FILE* stream)
{
    if (!stream) return false;
    return _setmode(_fileno(stream), _O_U8TEXT) != -1;
}
