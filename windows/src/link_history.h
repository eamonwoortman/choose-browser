#pragma once
#include <windows.h>

#include <cstdint>
#include <deque>
#include <string>

struct HistoryEntry {
    uint64_t id = 0;
    SYSTEMTIME time{};
    std::wstring url, host, exe, title;
    bool automatic = false;
    std::wstring result = L"Waiting";
};

class LinkHistory {
public:
    static constexpr size_t kCapacity = 15;

    // Assigns ids from 1, keeps newest first and evicts the oldest beyond kCapacity.
    uint64_t Add(HistoryEntry entry);
    // False and unchanged when the entry was evicted.
    bool SetResult(uint64_t id, std::wstring result);
    const HistoryEntry* Find(uint64_t id) const;
    const std::deque<HistoryEntry>& Entries() const { return entries_; }

private:
    std::deque<HistoryEntry> entries_;
    uint64_t next_ = 1;
};
