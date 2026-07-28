/*
 * SPDX-FileCopyrightText: 2026 Fcitx contributors
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */

#include "cloudpinyinparser.h"
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

void skipWhitespace(std::string_view input, size_t &cursor) {
    while (cursor < input.size() &&
           std::isspace(static_cast<unsigned char>(input[cursor]))) {
        cursor++;
    }
}

bool consume(std::string_view input, size_t &cursor, char expected) {
    skipWhitespace(input, cursor);
    if (cursor >= input.size() || input[cursor] != expected) {
        return false;
    }
    cursor++;
    return true;
}

bool parseJsonString(std::string_view input, size_t &cursor,
                     std::string &output) {
    if (!consume(input, cursor, '"')) {
        return false;
    }

    output.clear();
    while (cursor < input.size()) {
        const char current = input[cursor++];
        if (current == '"') {
            return true;
        }
        if (current != '\\') {
            output.push_back(current);
            continue;
        }
        if (cursor >= input.size()) {
            return false;
        }
        const char escaped = input[cursor++];
        switch (escaped) {
        case '"':
        case '\\':
        case '/':
            output.push_back(escaped);
            break;
        case 'b':
            output.push_back('\b');
            break;
        case 'f':
            output.push_back('\f');
            break;
        case 'n':
            output.push_back('\n');
            break;
        case 'r':
            output.push_back('\r');
            break;
        case 't':
            output.push_back('\t');
            break;
        default:
            // Baidu returns candidate text as UTF-8. Reject unsupported JSON
            // escapes instead of producing a corrupted candidate.
            return false;
        }
    }
    return false;
}

bool skipCandidateRemainder(std::string_view input, size_t &cursor) {
    int arrayDepth = 1;
    bool inString = false;
    bool escaped = false;

    while (cursor < input.size()) {
        const char current = input[cursor++];
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (current == '\\') {
                escaped = true;
            } else if (current == '"') {
                inString = false;
            }
            continue;
        }

        if (current == '"') {
            inString = true;
        } else if (current == '[') {
            arrayDepth++;
        } else if (current == ']') {
            arrayDepth--;
            if (arrayDepth == 0) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

std::vector<std::string> parseBaiduCloudPinyinResult(std::string_view result,
                                                     size_t limit) {
    std::vector<std::string> candidates;
    if (limit == 0) {
        return candidates;
    }

    size_t cursor = result.find("\"result\"");
    if (cursor == std::string_view::npos) {
        return candidates;
    }
    cursor += std::string_view("\"result\"").size();
    if (!consume(result, cursor, ':') || !consume(result, cursor, '[') ||
        !consume(result, cursor, '[') || !consume(result, cursor, '[')) {
        return candidates;
    }

    while (true) {
        std::string candidate;
        if (!parseJsonString(result, cursor, candidate)) {
            return {};
        }
        if (!candidate.empty()) {
            candidates.push_back(std::move(candidate));
        }
        if (!skipCandidateRemainder(result, cursor)) {
            return {};
        }

        if (candidates.size() >= limit) {
            return candidates;
        }

        skipWhitespace(result, cursor);
        if (cursor >= result.size() || result[cursor] != ',') {
            if (!consume(result, cursor, ']') ||
                !consume(result, cursor, ']')) {
                return {};
            }
            return candidates;
        }
        cursor++;
        if (!consume(result, cursor, '[')) {
            return {};
        }
    }
}
