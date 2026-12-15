/**
 * @file SmokeTestHeartbeat.cpp
 * @brief 動き続けていることを起動役へ知らせる処理の実装
 */
#include "SmokeTestHeartbeat.h"
#include "Logger.h"
#include <Windows.h>
#include <algorithm>
#include <cstring>

namespace engine {
namespace {
constexpr unsigned char kUtf8ContinuationMask = 0xC0; // UTF-8の2バイト目以降かを見るビット
constexpr unsigned char kUtf8Continuation = 0x80; // UTF-8の2バイト目以降を表す値
} // namespace

/** @brief 共有メモリを手放す */
SmokeTestHeartbeat::~SmokeTestHeartbeat() {
    Close();
}

/** @brief プロセスの番号を名前に入れた共有メモリを作る */
void SmokeTestHeartbeat::Start() {
    Close();
    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(sizeof(SmokeTestHeartbeatBlock)),
        SmokeTestHeartbeatName(GetCurrentProcessId()).c_str());
    if (mapping_ == nullptr) {
        Logger::LogWarning("[SmokeTest] 動いている知らせの置き場を作れませんでした");
        return;
    }
    block_ = static_cast<SmokeTestHeartbeatBlock*>(MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SmokeTestHeartbeatBlock)));
    if (block_ == nullptr) {
        Close();
    }
}

/** @brief 場所が変わった時だけ写し進んだ回数を増やす */
void SmokeTestHeartbeat::Beat(uint64_t frame, const std::string& place) {
    if (block_ == nullptr) {
        return;
    }
    block_->frame = frame;
    if (place != lastPlace_) {
        lastPlace_ = place;
        size_t length = (std::min)(place.size(), SmokeTestHeartbeatBlock::kPlaceCapacity - 1);
        // 収まらない時は文字の途中で切らないよう文字の頭まで戻る
        while (length > 0 && length < place.size()
            && (static_cast<unsigned char>(place[length]) & kUtf8ContinuationMask) == kUtf8Continuation) {
            --length;
        }
        std::memcpy(block_->place, place.data(), length);
        block_->place[length] = '\0';
    }
    Beat();
}

/** @brief 進んだ回数だけを増やす */
void SmokeTestHeartbeat::Beat() {
    if (block_ != nullptr) {
        block_->beat = block_->beat + 1;
    }
}

/** @brief 書き込む場所とハンドルを閉じる */
void SmokeTestHeartbeat::Close() {
    if (block_ != nullptr) {
        UnmapViewOfFile(block_);
        block_ = nullptr;
    }
    if (mapping_ != nullptr) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
    }
    lastPlace_.clear();
}

} // namespace engine
