#include "ipc.h"
#include "launch_kind.h"
#include "test.h"

TEST(Classify_AgentMarkerIsAutomatic) {
    CHECK(IsAutomatic({.agentMarker = true, .parentAlive = true, .foregroundRights = true}));
}

TEST(Classify_ParentGoneIgnoresRights) {
    CHECK(IsAutomatic({.parentAlive = false, .foregroundRights = true}));
}

TEST(Classify_NoRightsIsAutomatic) {
    CHECK(IsAutomatic({.parentAlive = true, .foregroundRights = false}));
}

TEST(Classify_IdleGuardIsAutomatic) {
    CHECK(IsAutomatic({.parentAlive = true, .foregroundRights = true, .idleGuard = true}));
}

TEST(Classify_LiveParentWithRightsIsClicked) {
    CHECK(!IsAutomatic({.parentAlive = true, .foregroundRights = true}));
}

TEST(Classify_ShiftIgnoredWhenAutomatic) {
    CHECK_EQ(LaunchFlags({.shift = true, .parentAlive = true}), kIpcFlagAutomatic);
}

TEST(Classify_ShiftKeptWhenClicked) {
    CHECK_EQ(LaunchFlags({.shift = true, .parentAlive = true, .foregroundRights = true}), kIpcFlagShift);
}

TEST(Source_ClaudeImageMatch) {
    CHECK(IsClaudeImage(L"claude.exe"));
    CHECK(IsClaudeImage(L"CLAUDE.EXE"));
    CHECK(IsClaudeImage(L"C:\\Users\\x\\.local\\bin\\claude.exe"));
    CHECK(!IsClaudeImage(L"claude.exe.bak"));
    CHECK(!IsClaudeImage(L"node.exe"));
    CHECK(!IsClaudeImage(L"C:\\claude.exe\\node.exe"));
}

TEST(Idle_Guard) {
    CHECK(IdleGuardFrom(true, 5000, true, 5000));
    CHECK(IdleGuardFrom(true, 9000, true, 5000));
    CHECK(!IdleGuardFrom(true, 4999, true, 5000));
    CHECK(!IdleGuardFrom(true, 9000, true, 0));
    CHECK(!IdleGuardFrom(true, 9000, false, 5000));
    CHECK(!IdleGuardFrom(false, 9000, true, 5000));
}

TEST(Alive_Process) {
    CHECK(ProcessAliveFrom(WAIT_TIMEOUT, true));
    CHECK(!ProcessAliveFrom(WAIT_OBJECT_0, true));
    CHECK(!ProcessAliveFrom(WAIT_FAILED, true));
    CHECK(!ProcessAliveFrom(WAIT_TIMEOUT, false));
}

TEST(Source_ClaudeFallback) {
    CHECK(ClaudeFallbackOk(WAIT_TIMEOUT, L"C:\\x\\claude.exe", true));
    CHECK(!ClaudeFallbackOk(WAIT_OBJECT_0, L"C:\\x\\claude.exe", true));
    CHECK(!ClaudeFallbackOk(WAIT_FAILED, L"C:\\x\\claude.exe", true));
    CHECK(!ClaudeFallbackOk(WAIT_TIMEOUT, L"C:\\x\\node.exe", true));
    CHECK(!ClaudeFallbackOk(WAIT_TIMEOUT, L"C:\\x\\claude.exe", false));
}
