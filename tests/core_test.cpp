#include "core/event.h"

#include <gtest/gtest.h>

namespace aum::test {
namespace {

TEST(Catalog, KeysAreUniqueAndResolveToTheirAgent) {
    for (const auto& agent : agentCatalog) {
        EXPECT_EQ(findAgent(agent.key), agent.id);
        EXPECT_FALSE(agent.name.empty());
    }
}

TEST(Catalog, UnknownKeysAndValuesAreNotGuessed) {
    for (const auto key : {"", "Claude", "claude ", "claude.exe", "cursors"}) {
        EXPECT_FALSE(findAgent(key)) << key;
    }
    EXPECT_EQ(agentInfo(static_cast<AgentId>(200)).id, AgentId::other);
}

TEST(Events, KeysRoundTripAndUnknownValuesAreRejected) {
    for (std::size_t i = 0; i < eventKeys.size(); ++i) {
        const auto kind = static_cast<EventKind>(i);
        EXPECT_EQ(findEvent(eventKey(kind)), kind);
    }
    EXPECT_FALSE(findEvent(""));
    EXPECT_FALSE(findEvent("Stop"));
    EXPECT_TRUE(eventKey(static_cast<EventKind>(99)).empty());
}

TEST(Events, ReusedProcessIdentifiersAreDifferentProcesses) {
    EXPECT_NE((ProcessKey{42, 1000}), (ProcessKey{42, 2000}));
    EXPECT_EQ((ProcessKey{42, 1000}), (ProcessKey{42, 1000}));
}

} // namespace
} // namespace aum::test
