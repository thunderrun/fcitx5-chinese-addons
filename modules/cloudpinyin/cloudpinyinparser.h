/*
 * SPDX-FileCopyrightText: 2026 Fcitx contributors
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */
#ifndef _CLOUDPINYIN_CLOUDPINYINPARSER_H_
#define _CLOUDPINYIN_CLOUDPINYINPARSER_H_

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

std::vector<std::string> parseBaiduCloudPinyinResult(std::string_view result,
                                                     size_t limit = 5);

#endif // _CLOUDPINYIN_CLOUDPINYINPARSER_H_
