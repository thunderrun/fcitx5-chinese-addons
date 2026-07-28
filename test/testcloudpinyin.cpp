/*
 * SPDX-FileCopyrightText: 2017-2017 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */
#include "cloudpinyin_public.h"
#include "testdir.h"
#include <algorithm>
#include <cassert>
#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/macros.h>
#include <fcitx-utils/standardpaths.h>
#include <fcitx-utils/testing.h>
#include <fcitx/addonmanager.h>
#include <fcitx/instance.h>
#include <string>
#include <vector>

int main() {
    fcitx::setupTestingEnvironment(TESTING_BINARY_DIR, {"bin"},
                                   {"test", TESTING_SOURCE_DIR "/modules"});
    fcitx::Log::setLogRule("*=5");

    char arg0[] = "testcloudpinyin";
    char arg1[] = "--disable=all";
    char arg2[] = "--enable=cloudpinyin";
    char *argv[] = {arg0, arg1, arg2};
    fcitx::Instance instance(FCITX_ARRAY_SIZE(argv), argv);
    instance.addonManager().registerDefaultLoader(nullptr);
    fcitx::Log::setLogRule("cloudpinyin=5");

    instance.eventDispatcher().schedule([&instance]() {
        auto callback = [&instance](const std::string &pinyin,
                                    const CloudPinyinCandidates &candidates) {
            FCITX_INFO() << "Pinyin: " << pinyin;
            for (const auto &candidate : candidates) {
                FCITX_INFO() << "Candidate: " << candidate;
            }
            FCITX_ASSERT(std::ranges::find(candidates, "铠侠") !=
                         candidates.end());
            instance.exit();
        };
        auto *cloudpinyin = instance.addonManager().addon("cloudpinyin", true);
        fcitx::RawConfig config;
        config.setValueByPath("Backend", "Baidu");
        config.setValueByPath("MinimumPinyinLength", "1");
        cloudpinyin->setConfig(config);
        cloudpinyin->call<fcitx::ICloudPinyin::requestCandidates>("kaixia",
                                                                  callback);
    });
    instance.exec();

    return 0;
}
