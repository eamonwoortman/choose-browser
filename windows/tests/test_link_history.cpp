#include "link_history.h"
#include "test.h"

namespace {

LinkHistory Filled(int count)
{
    LinkHistory h;
    for (int i = 0; i < count; ++i) h.Add({});
    return h;
}

}  // namespace

TEST(History_AddAssignsIncreasingIds) {
    LinkHistory h;
    CHECK_EQ(h.Add({}), uint64_t{1});
    CHECK_EQ(h.Add({}), uint64_t{2});
    CHECK_EQ(h.Add({}), uint64_t{3});
    CHECK_EQ(h.Entries().front().id, uint64_t{3});
}

TEST(History_CapacityIs15) {
    LinkHistory h = Filled(16);
    CHECK_EQ(h.Entries().size(), size_t{15});
    CHECK(h.Find(1) == nullptr);
    CHECK_EQ(h.Entries().back().id, uint64_t{2});
}

TEST(History_SetResultById) {
    LinkHistory h = Filled(2);
    CHECK(h.SetResult(1, L"Dismissed"));
    CHECK(h.Find(1)->result == std::wstring(L"Dismissed"));
    CHECK(h.Find(2)->result == std::wstring(L"Waiting"));
}

TEST(History_SetResultAfterEvictionIsDropped) {
    LinkHistory h = Filled(16);
    CHECK(!h.SetResult(1, L"X"));
    for (const HistoryEntry& e : h.Entries()) CHECK(e.result == std::wstring(L"Waiting"));
}
