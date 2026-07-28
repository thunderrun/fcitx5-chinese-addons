/*
 * SPDX-FileCopyrightText: 2017-2017 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */

#include "cloudpinyin.h"
#include "cloudpinyin_public.h"
#include "cloudpinyinparser.h"
#include "fetch.h"
#include <cstdint>
#include <cstring>
#include <curl/curl.h>
#include <fcitx-config/iniparser.h>
#include <fcitx-utils/eventloopinterface.h>
#include <fcitx-utils/fs.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/misc.h>
#include <fcitx-utils/standardpaths.h>
#include <fcitx-utils/stringutils.h>
#include <fcitx-utils/unixfd.h>
#include <fcitx-utils/utf8.h>
#include <fcitx/addoninstance.h>
#include <fcitx/addonmanager.h>
#include <fcntl.h>
#include <memory>
#include <string>
#include <string_view>
#include <unistd.h>
#include <utility>

using namespace fcitx;

namespace {

#define CLOUDPINYIN_DEBUG() FCITX_LOGC(cloudpinyin, Debug)
FCITX_DEFINE_LOG_CATEGORY(cloudpinyin, "cloudpinyin");

class GoogleBackend : public Backend {
public:
    GoogleBackend(std::string url) : url_(std::move(url)) {}

    bool prepareRequest(CurlQueue *queue, const std::string &pinyin) override {
        const UniqueCPtr<char, curl_free> escaped(
            curl_escape(pinyin.c_str(), static_cast<int>(pinyin.size())));
        if (!escaped) {
            return false;
        }
        const std::string url = stringutils::concat(url_, escaped.get());
        CLOUDPINYIN_DEBUG() << "Request URL: " << url;
        return (curl_easy_setopt(queue->curl(), CURLOPT_URL, url.c_str()) ==
                CURLE_OK);
    }
    CloudPinyinCandidates parseResult(CurlQueue *queue) override {
        const std::string_view result(queue->result().data(),
                                      queue->result().size());
        CLOUDPINYIN_DEBUG() << "Request result: " << result;
        auto start = result.find("\",[\"");
        std::string hanzi;
        if (start != std::string_view::npos) {
            start += strlen("\",[\"");
            auto end = result.find('\"', start);
            if (end != std::string_view::npos && end > start) {
                hanzi = result.substr(start, end - start);
            }
        }
        if (hanzi.empty()) {
            return {};
        }
        return {std::move(hanzi)};
    }

private:
    const std::string url_;
};

class BaiduBackend : public Backend {
public:
    bool prepareRequest(CurlQueue *queue, const std::string &pinyin) override {
        const UniqueCPtr<char, &curl_free> escaped(
            curl_escape(pinyin.c_str(), static_cast<int>(pinyin.size())));
        if (!escaped) {
            return false;
        }
        const std::string url =
            std::format("https://olimenew.baidu.com/"
                        "py?input={}&inputtype=py&resultcoding=utf-8",
                        escaped.get());
        CLOUDPINYIN_DEBUG() << "Request URL: " << url;
        return (curl_easy_setopt(queue->curl(), CURLOPT_URL, url.c_str()) ==
                CURLE_OK);
    }

    CloudPinyinCandidates parseResult(CurlQueue *queue) override {
        const std::string_view result(queue->result().data(),
                                      queue->result().size());
        CLOUDPINYIN_DEBUG() << "Request result: " << result;
        return parseBaiduCloudPinyinResult(result);
    }
};

constexpr int MAX_ERROR = 10;
constexpr uint64_t minInUs = 60000000;

} // namespace

CloudPinyin::CloudPinyin(fcitx::AddonManager *manager)
    : eventLoop_(manager->eventLoop()),
      dispatcher_(manager->instance()->eventDispatcher()) {
    curl_global_init(CURL_GLOBAL_ALL);

    backends_.emplace(
        CloudPinyinBackend::Google,
        std::make_unique<GoogleBackend>(
            "https://www.google.com/inputtools/request?ime=pinyin&text="));
    backends_.emplace(
        CloudPinyinBackend::GoogleCN,
        std::make_unique<GoogleBackend>(
            "https://www.google.cn/inputtools/request?ime=pinyin&text="));
    backends_.emplace(CloudPinyinBackend::Baidu,
                      std::make_unique<BaiduBackend>());

    resetError_ =
        eventLoop_->addTimeEvent(CLOCK_MONOTONIC, now(CLOCK_MONOTONIC), minInUs,
                                 [this](EventSourceTime *, uint64_t) {
                                     resetError();
                                     return true;
                                 });
    if (resetError_) {
        resetError_->setEnabled(false);
    }
    thread_ = std::make_unique<FetchThread>(this);

    reloadConfig();
}

CloudPinyin::~CloudPinyin() {}

void CloudPinyin::reloadConfig() {
    readAsIni(config_, "conf/cloudpinyin.conf");
}

void CloudPinyin::request(const std::string &pinyin,
                          CloudPinyinCallback callback) {
    requestCandidates(pinyin, [callback = std::move(callback)](
                                  const std::string &pinyin,
                                  const CloudPinyinCandidates &candidates) {
        callback(pinyin,
                 candidates.empty() ? std::string() : candidates.front());
    });
}

void CloudPinyin::requestCandidates(const std::string &pinyin,
                                    CloudPinyinCandidatesCallback callback) {
    if (static_cast<int>(pinyin.size()) < config_.minimumLength.value()) {
        callback(pinyin, {});
        return;
    }
    if (auto *value = cache_.find(pinyin)) {
        auto candidates = *value;
        dispatcher_.scheduleWithContext(watch(),
                                        [callback = std::move(callback), pinyin,
                                         candidates = std::move(candidates)]() {
                                            callback(pinyin, candidates);
                                            return true;
                                        });
    } else {
        auto backend = config_.backend.value();
        auto iter = backends_.find(backend);
        if (iter == backends_.end() || errorCount_ >= MAX_ERROR) {
            callback(pinyin, {});
            return;
        }
        auto *b = iter->second.get();
        if (!thread_->addRequest([proxy = *config_.proxy, b, &pinyin,
                                  &callback](CurlQueue *queue) {
                if (!b->prepareRequest(queue, pinyin)) {
                    return false;
                }
                if (curl_easy_setopt(
                        queue->curl(), CURLOPT_PROXY,
                        (proxy.empty() ? nullptr : proxy.data())) != CURLE_OK) {
                    return false;
                }
                queue->setPinyin(pinyin);
                queue->setBusy();
                queue->setCallback(callback);
                return true;
            })) {
            callback(pinyin, {});
        }
    }
}

void CloudPinyin::notifyFinished() {
    dispatcher_.scheduleWithContext(this->watch(), [this]() {
        CurlQueue *item;
        auto backend = config_.backend.value();
        auto iter = backends_.find(backend);
        Backend *b = nullptr;
        if (iter != backends_.end()) {
            b = iter->second.get();
        }

        while ((item = thread_->popFinished())) {
            if (item->httpCode() != 200) {
                errorCount_ += 1;

                if (errorCount_ == MAX_ERROR && resetError_) {
                    FCITX_ERROR() << "Cloud pinyin reaches max error. "
                                     "Retry in 5 minutes.";
                    resetError_->setNextInterval(minInUs * 5);
                    resetError_->setOneShot();
                }
            }

            CloudPinyinCandidates candidates;
            if (b) {
                candidates = b->parseResult(item);
            }
            item->callback()(item->pinyin(), candidates);
            if (!candidates.empty()) {
                cache_.insert(item->pinyin(), candidates);
            }
            item->release();
        }
        return true;
    });
}

FCITX_ADDON_FACTORY_V2(cloudpinyin, CloudPinyinFactory);
