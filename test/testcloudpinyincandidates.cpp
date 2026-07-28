/*
 * SPDX-FileCopyrightText: 2026 Fcitx contributors
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */

#include "testdir.h"
#include "testfrontend_public.h"
#include <cstdint>
#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/eventloopinterface.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/standardpaths.h>
#include <fcitx-utils/testing.h>
#include <fcitx/addoninstance.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputmethodgroup.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

using namespace fcitx;

namespace {

std::unique_ptr<EventSourceTime> pollEvent;

int findCandidate(InputContext *inputContext, std::string_view word) {
    auto candidateList = inputContext->inputPanel().candidateList();
    if (!candidateList || !candidateList->toBulk()) {
        return -1;
    }
    for (int i = 0; i < candidateList->toBulk()->totalSize(); i++) {
        const auto &candidate = candidateList->toBulk()->candidateFromAll(i);
        if (candidate.text().toString() == word) {
            return i;
        }
    }
    return -1;
}

} // namespace

int main() {
    setupTestingEnvironment(
        TESTING_BINARY_DIR, {"bin"},
        {TESTING_BINARY_DIR "/test", TESTING_BINARY_DIR "/im",
         TESTING_BINARY_DIR "/modules", TESTING_SOURCE_DIR "/modules",
         StandardPaths::fcitxPath("pkgdatadir")});

    char arg0[] = "testcloudpinyincandidates";
    char arg1[] = "--disable=all";
    char arg2[] = "--enable=testim,testfrontend,pinyin,punctuation,"
                  "pinyinhelper,spell,quickphrase,cloudpinyin";
    char *argv[] = {arg0, arg1, arg2};
    Log::setLogRule("default=5,pinyin=5,cloudpinyin=5");
    Instance instance(FCITX_ARRAY_SIZE(argv), argv);
    instance.addonManager().registerDefaultLoader(nullptr);

    instance.eventDispatcher().schedule([&instance]() {
        auto *pinyin = instance.addonManager().addon("pinyin", true);
        auto *cloudpinyin = instance.addonManager().addon("cloudpinyin", true);
        auto *testfrontend =
            instance.addonManager().addon("testfrontend", true);
        FCITX_ASSERT(pinyin);
        FCITX_ASSERT(cloudpinyin);
        FCITX_ASSERT(testfrontend);

        RawConfig pinyinConfig;
        pinyinConfig.setValueByPath("CloudPinyinEnabled", "True");
        pinyinConfig.setValueByPath("CloudPinyinIndex", "2");
        pinyin->setConfig(pinyinConfig);

        RawConfig cloudConfig;
        cloudConfig.setValueByPath("Backend", "Baidu");
        cloudConfig.setValueByPath("MinimumPinyinLength", "6");
        cloudpinyin->setConfig(cloudConfig);

        auto defaultGroup = instance.inputMethodManager().currentGroup();
        defaultGroup.inputMethodList().clear();
        defaultGroup.inputMethodList().push_back(
            InputMethodGroupItem("keyboard-us"));
        defaultGroup.inputMethodList().push_back(
            InputMethodGroupItem("pinyin"));
        defaultGroup.setDefaultInputMethod("");
        instance.inputMethodManager().setGroup(std::move(defaultGroup));

        const auto uuid =
            testfrontend->call<ITestFrontend::createInputContext>("testapp");
        auto *inputContext = instance.inputContextManager().findByUUID(uuid);
        FCITX_ASSERT(inputContext);
        instance.setCurrentInputMethod(inputContext, "pinyin", true);

        for (const char key : std::string("kaixia")) {
            testfrontend->call<ITestFrontend::keyEvent>(
                uuid, Key(std::string(1, key)), false);
        }

        const uint64_t deadline = now(CLOCK_MONOTONIC) + 12000000;
        pollEvent = instance.eventLoop().addTimeEvent(
            CLOCK_MONOTONIC, now(CLOCK_MONOTONIC) + 100000, 1000,
            [&instance, uuid, deadline](EventSourceTime *event, uint64_t) {
                auto *inputContext =
                    instance.inputContextManager().findByUUID(uuid);
                FCITX_ASSERT(inputContext);
                const int kaixia = findCandidate(inputContext, "铠侠");
                const int kaixiaAlternative =
                    findCandidate(inputContext, "凯霞");
                if (kaixia >= 0 && kaixiaAlternative >= 0) {
                    FCITX_INFO() << "铠侠 index: " << kaixia
                                 << ", 凯霞 index: " << kaixiaAlternative;
                    FCITX_ASSERT(kaixiaAlternative == kaixia + 1);
                    auto *testfrontend =
                        instance.addonManager().addon("testfrontend");
                    testfrontend->call<ITestFrontend::pushCommitExpectation>(
                        "凯霞");
                    inputContext->inputPanel()
                        .candidateList()
                        ->toBulk()
                        ->candidateFromAll(kaixiaAlternative)
                        .select(inputContext);
                    instance.exit();
                    return true;
                }
                FCITX_ASSERT(now(CLOCK_MONOTONIC) < deadline)
                    << "Timed out waiting for multiple Baidu candidates";
                event->setTime(now(CLOCK_MONOTONIC) + 100000);
                event->setOneShot();
                return true;
            });
        pollEvent->setOneShot();
    });

    instance.exec();
    pollEvent.reset();
    return 0;
}
