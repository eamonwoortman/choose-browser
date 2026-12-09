#include "test.h"
#include "text.h"

TEST(Smoke_TrimWorks) {
    CHECK_EQ(Trim(L"  a "), std::wstring(L"a"));
}
