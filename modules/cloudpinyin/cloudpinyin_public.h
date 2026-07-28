/*
 * SPDX-FileCopyrightText: 2017-2017 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */
#ifndef _CLOUDPINYIN_CLOUDPINYIN_PUBLIC_H_
#define _CLOUDPINYIN_CLOUDPINYIN_PUBLIC_H_

#include <chrono>
#include <fcitx-utils/key.h>
#include <fcitx-utils/macros.h>
#include <fcitx-utils/trackableobject.h>
#include <fcitx/addoninstance.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

using CloudPinyinCallback =
    std::function<void(const std::string &pinyin, const std::string &hanzi)>;

using CloudPinyinCandidates = std::vector<std::string>;
using CloudPinyinCandidatesCallback = std::function<void(
    const std::string &pinyin, const CloudPinyinCandidates &candidates)>;

using CloudPinyinSelectedCallback =
    std::function<void(fcitx::InputContext *inputContext,
                       const std::string &selected, const std::string &word)>;

FCITX_ADDON_DECLARE_FUNCTION(CloudPinyin, request,
                             void(const std::string &pinyin,
                                  CloudPinyinCallback));
FCITX_ADDON_DECLARE_FUNCTION(CloudPinyin, requestCandidates,
                             void(const std::string &pinyin,
                                  CloudPinyinCandidatesCallback));
FCITX_ADDON_DECLARE_FUNCTION(CloudPinyin, toggleKey, const fcitx::KeyList &());
FCITX_ADDON_DECLARE_FUNCTION(CloudPinyin, resetError, void());

class CloudPinyinExtraCandidateWord : public fcitx::CandidateWord {
public:
    CloudPinyinExtraCandidateWord(std::string word,
                                  std::string selectedSentence,
                                  CloudPinyinSelectedCallback callback)
        : word_(std::move(word)),
          selectedSentence_(std::move(selectedSentence)),
          callback_(std::move(callback)) {
        setText(fcitx::Text(word_));
    }

    void select(fcitx::InputContext *inputContext) const override {
        callback_(inputContext, selectedSentence_, word_);
    }

private:
    std::string word_;
    std::string selectedSentence_;
    CloudPinyinSelectedCallback callback_;
};

class CloudPinyinCandidateWord
    : virtual public fcitx::CandidateWord,
      public fcitx::TrackableObject<CloudPinyinCandidateWord> {
public:
    CloudPinyinCandidateWord(fcitx::AddonInstance *cloudpinyin_,
                             const std::string &pinyin,
                             std::string selectedSentence, bool keep,
                             fcitx::InputContext *inputContext,
                             CloudPinyinSelectedCallback callback)
        : selectedSentence_(std::move(selectedSentence)),
          inputContext_(inputContext), callback_(std::move(callback)),
          keep_(keep) {
        // use cloud unicode char
        setText(fcitx::Text("\xe2\x98\x81"));
        cloudpinyin_->call<fcitx::ICloudPinyin::requestCandidates>(
            pinyin, [ref = watch()](const std::string &pinyin,
                                    const CloudPinyinCandidates &candidates) {
                FCITX_UNUSED(pinyin);
                auto *self = ref.get();
                if (self) {
                    self->fill(candidates);
                }
            });
        constructor_ = false;
    }

    void select(fcitx::InputContext *inputContext) const override {
        if (!filled_ || word_.empty()) {
            // not filled, do nothing
            return;
        }
        callback_(inputContext, selectedSentence_, word_);
    }

    bool filled() const { return filled_; }
    const std::string &word() const { return word_; }
    fcitx::InputContext *inputContext() { return inputContext_; }

private:
    static constexpr long int LOADING_TIME_QUICK_THRESHOLD = 1000;

    void fill(const CloudPinyinCandidates &candidates) {
        candidates_ = candidates;
        if (!candidates_.empty()) {
            word_ = candidates_.front();
            setText(fcitx::Text(word_));
        }
        filled_ = true;
        if (!constructor_) {
            update();
        }
    }

    void update() {
        auto *inputContext = inputContext_;
        auto candidateList = inputContext_->inputPanel().candidateList();
        if (!candidateList) {
            return;
        }
        auto *modifiable = candidateList->toModifiable();
        if (!modifiable) {
            return;
        }

        int idx = -1;
        std::optional<int> dupIndex;
        std::unordered_set<std::string> existingCandidates;
        for (auto i = 0, e = modifiable->totalSize(); i < e; i++) {
            const auto &candidate = modifiable->candidateFromAll(i);
            if (static_cast<CandidateWord *>(this) == &candidate) {
                idx = i;
            } else {
                existingCandidates.insert(candidate.text().toString());
                if (!dupIndex && word_ == candidate.text().toString()) {
                    dupIndex = i;
                }
            }
        }

        std::vector<std::string> uniqueCandidates;
        std::unordered_set<std::string> seenCloudCandidates;
        for (const auto &candidate : candidates_) {
            if (!candidate.empty() &&
                seenCloudCandidates.insert(candidate).second &&
                !existingCandidates.contains(candidate)) {
                uniqueCandidates.push_back(candidate);
            }
        }

        if (idx >= 0 && !uniqueCandidates.empty()) {
            word_ = uniqueCandidates.front();
            setText(fcitx::Text(word_));
            int insertIndex = idx + 1;
            for (size_t i = 1; i < uniqueCandidates.size(); i++) {
                modifiable->insert(
                    insertIndex++,
                    std::make_unique<CloudPinyinExtraCandidateWord>(
                        uniqueCandidates[i], selectedSentence_, callback_));
            }
            inputContext->updateUserInterface(
                fcitx::UserInterfaceComponent::InputPanel);
            return;
        }

        if (idx >= 0 && (dupIndex || word_.empty())) {
            auto ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::high_resolution_clock::now() - timestamp_)
                    .count();
            // If user make cloudpinyin to be the default one, we should prefer
            // to move the dup to current.
            if (idx == 0) {
                if (dupIndex) {
                    modifiable->remove(0);
                    modifiable->move(*dupIndex - 1, 0);
                } else {
                    // result is empty.
                    // Remove empty.
                    modifiable->remove(0);
                }

            } else {
                if (!keep_ && ms <= LOADING_TIME_QUICK_THRESHOLD) {
                    modifiable->remove(idx);
                } else {
                    setText(fcitx::Text("\xe2\x98\x81"));
                    word_ = std::string();
                    setPlaceHolder(!keep_);
                }
            }
        }
        // use stack variable inputContext, because it may be removed already
        inputContext->updateUserInterface(
            fcitx::UserInterfaceComponent::InputPanel);
    }

    std::chrono::high_resolution_clock::time_point timestamp_ =
        std::chrono::high_resolution_clock::now();
    bool filled_ = false;
    std::string word_;
    CloudPinyinCandidates candidates_;
    std::string selectedSentence_;
    fcitx::InputContext *inputContext_;
    bool constructor_ = true;
    CloudPinyinSelectedCallback callback_;
    bool keep_;
};

#endif // _CLOUDPINYIN_CLOUDPINYIN_PUBLIC_H_
