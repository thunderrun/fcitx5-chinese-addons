/*
 * SPDX-FileCopyrightText: 2026 Fcitx contributors
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */

#include "../modules/cloudpinyin/cloudpinyinparser.h"
#include <cassert>
#include <string>
#include <vector>

int main() {
    const std::string baiduResult =
        R"JSON({"status":"T","errno":"0","errmsg":"","result":[[["开下",6,{"pinyin":"kai'xia","type":"IMEDICT"}],["铠侠",6,{"pinyin":"kai'xia","type":"IMEDICT"}],["凯霞",6,{"pinyin":"kai'xia","type":"IMEDICT"}],["开心",6,{"pinyin":"kai'xin","type":"IMEDICT"}]]]})JSON";
    const std::vector<std::string> expected = {"开下", "铠侠", "凯霞", "开心"};
    assert(parseBaiduCloudPinyinResult(baiduResult) == expected);

    const std::string whitespace =
        R"JSON({"result" : [ [ [ "晶合集成", 13, {} ], [ "长鑫科技", 12, {} ] ] ]})JSON";
    const std::vector<std::string> whitespaceExpected = {"晶合集成",
                                                         "长鑫科技"};
    assert(parseBaiduCloudPinyinResult(whitespace) == whitespaceExpected);

    const std::string sixCandidates =
        R"JSON({"result":[[["一",1,{}],["二",1,{}],["三",1,{}],["四",1,{}],["五",1,{}],["六",1,{}]]]})JSON";
    const std::vector<std::string> limitedExpected = {"一", "二", "三", "四",
                                                      "五"};
    assert(parseBaiduCloudPinyinResult(sixCandidates) == limitedExpected);
    assert(parseBaiduCloudPinyinResult(sixCandidates, 2) ==
           std::vector<std::string>({"一", "二"}));

    assert(parseBaiduCloudPinyinResult("{}").empty());
    assert(parseBaiduCloudPinyinResult(R"JSON({"result":[[["broken"]})JSON")
               .empty());
    return 0;
}
