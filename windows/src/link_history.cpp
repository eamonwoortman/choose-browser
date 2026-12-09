#include "link_history.h"

#include <utility>

uint64_t LinkHistory::Add(HistoryEntry entry)
{
    entry.id = next_++;
    entries_.push_front(std::move(entry));
    if (entries_.size() > kCapacity) entries_.pop_back();
    return entries_.front().id;
}

bool LinkHistory::SetResult(uint64_t id, std::wstring result)
{
    for (HistoryEntry& e : entries_) {
        if (e.id == id) {
            e.result = std::move(result);
            return true;
        }
    }
    return false;
}

const HistoryEntry* LinkHistory::Find(uint64_t id) const
{
    for (const HistoryEntry& e : entries_)
        if (e.id == id) return &e;
    return nullptr;
}
