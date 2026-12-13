"""Builds app/source/msg.c: Chinese text for every message the UI can show.

The error strings in gvas.c / net.c / nxsave.c / ps5.c / sync.c are plain English
literals (fine for the log). The UI displays some of them, so they are translated
at display time by exact match. This script extracts the literals from the sources
so the table always matches what the code produces, and reports anything that has
no translation yet.
"""
import io
import os
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "source")
FILES = ["gvas.c", "net.c", "nxsave.c", "ps5.c", "sync.c"]

# English literal -> Chinese. Keys must match the literal exactly (after joining
# the C concatenation).
TRANSLATIONS = {
    # gvas.c
    "not an Unreal GVAS save": "不是 Unreal GVAS 存档",
    "source is not an Unreal GVAS save": "源文件不是 Unreal GVAS 存档",
    "target is not an Unreal GVAS save": "目标文件不是 Unreal GVAS 存档",
    "save-game class name not found": "找不到存档类名",
    "marker not found in source save": "源存档里找不到类名标记",
    "marker not found in target save": "目标存档里找不到类名标记",
    "marker at an impossible offset": "类名标记偏移异常",
    "custom-version list does not reach the class name": "custom-version 列表没有覆盖到类名",
    "out of memory": "内存不足",
    # net.c
    "bad address": "地址无效",
    "bad status line": "响应状态行无效",
    "connect failed": "连接失败",
    "no IPv4 address yet (connect Wi-Fi and retry)": "还没有 IPv4 地址（请先连 Wi-Fi 再试）",
    "no local IPv4 address": "没有本机 IPv4 地址",
    "no response head": "没有收到响应头",
    "request too long": "请求内容过长",
    "send failed": "发送失败",
    "truncated body": "响应体被截断",
    "truncated chunked body": "分块响应体被截断",
    # nxsave.c
    "no user account on this console": "这台主机上没有用户账户",
    "this account has no game saves yet": "这个账户还没有游戏存档",
    # ps5.c
    "not Garlic SaveMgr": "对方不是 Garlic 存档服务",
    "unexpected /api/files response": "/api/files 响应格式异常",
    "unexpected /api/saves response": "/api/saves 响应格式异常",
    # sync.c
    "cannot copy the current save for backup": "无法复制当前存档用于备份",
    "cannot read a file from the backup": "无法读取备份中的文件",
    "cannot read the downloaded file back": "无法回读刚下载的文件",
    "cannot write the work file": "无法写入临时文件",
    "invalid Switch 2 title id": "Switch 2 标题 ID 无效",
    "marker missing from the PS5 save": "PS5 存档里缺少类名标记",
    "no backup of this save exists yet": "这个存档还没有任何备份",
    "these two saves have no matching file (add a profile for this game)":
        "两个存档没有可匹配的文件（需要为这个游戏添加档案）",
    "this account has no Switch 2 save yet, so there is nothing to upload":
        "这个账户还没有 Switch 2 存档，没有可上传的内容",
    "this game encrypts its Switch 2 save (DSSS flags != 0), so the PS5 file cannot be "
    "read back by the game - nothing was changed":
        "这个游戏的 Switch 2 存档是加密的（DSSS flags != 0），PS5 文件写进去游戏也读不出来，未做任何修改",
    "this game has no Switch 2 save of that class yet": "这个游戏的 Switch 2 存档里还没有这类文件",
    "this game stores an encrypted DSSS (RE Engine) save on Switch 2; copying the PS5 "
    "file into it cannot work, so nothing was written":
        "这个游戏在 Switch 2 上用的是加密的 DSSS(RE Engine) 存档，无法把 PS5 文件写进去，未写入任何内容",
    "uploaded, but the PS5 refused to unmount": "已上传，但 PS5 拒绝卸载存档",
    "no matching save class found between these two games": "这两个游戏的存档没有可匹配的类",
    # sync.c: profile converter rules
    "no file of this profile matched the two saves (check its file rules)":
        "这个档案里没有任何文件规则与两个存档匹配（请检查文件规则和占位符）",
    "this rule asks for a GVAS splice but sets no marker":
        "这条规则要按 GVAS 拼接，但没有填写类名标记（marker）",
    "this rule merges JSON, but the Switch 2 file does not exist yet":
        "这条规则按 JSON 合并，但 Switch 2 上还没有这个文件（先让游戏在 Switch 2 上存一次档）",
    "this rule merges JSON, but the PS5 file is not JSON":
        "这条规则按 JSON 合并，但 PS5 的文件不是 JSON 文档",
    "this rule merges JSON, but one side is not JSON":
        "这条规则按 JSON 合并，但有一边不是 JSON 文档",
}

CALL = re.compile(r"set_error\s*\(", re.S)
STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')


def literals_in_call(text, start):
    """Collects the string literals of the set_error(...) call starting at `start`."""
    depth = 0
    index = start
    while index < len(text):
        char = text[index]
        if char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0:
                break
        index += 1
    body = text[start:index]
    return "".join(STRING.findall(body))


def main():
    found = []
    for name in FILES:
        path = os.path.join(ROOT, name)
        with io.open(path, "r", encoding="utf-8", newline="") as handle:
            text = handle.read()
        for match in CALL.finditer(text):
            literal = literals_in_call(text, match.start())
            if not literal or len(literal) < 6:
                continue
            if literal not in found:
                found.append(literal)

    missing = [item for item in found if item not in TRANSLATIONS]
    known = [item for item in found if item in TRANSLATIONS]

    print(f"{len(found)} distinct messages, {len(known)} translated")
    for item in missing:
        print(f"  MISS  {item}")

    rows = []
    for english in known:
        chinese = TRANSLATIONS[english]
        rows.append(f'    {{"{english}", "{chinese}"}},')
    table = "\n".join(rows)

    header = """/* Chinese text for the messages the UI can show.
 *
 * The sources build their errors in English (that is what the log keeps); this
 * table translates them by exact match when they reach the screen, so a Chinese
 * system never shows an English sentence. Generated by tools/make_messages.py.
 */
#pragma once

/* Returns the Chinese text for a known message, or the input unchanged. */
const char *tr_message(const char *english);
"""
    with io.open(os.path.join(ROOT, "msg.h"), "w", encoding="utf-8", newline="\n") as handle:
        handle.write(header)

    body = """#include "msg.h"

#include <string.h>

static const struct {
    const char *english;
    const char *chinese;
} MESSAGES[] = {
%s
};

const char *tr_message(const char *english)
{
    if (!english || !english[0])
        return english;
    for (unsigned i = 0; i < sizeof(MESSAGES) / sizeof(MESSAGES[0]); ++i) {
        if (strcmp(MESSAGES[i].english, english) == 0)
            return MESSAGES[i].chinese;
    }
    return english;
}
""" % (table,)
    with io.open(os.path.join(ROOT, "msg.c"), "w", encoding="utf-8", newline="\n") as handle:
        handle.write(body)
    print(f"wrote msg.c with {len(known)} entries")


if __name__ == "__main__":
    main()
