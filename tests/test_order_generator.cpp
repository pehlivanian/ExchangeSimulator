#include <gtest/gtest.h>
#include <vector>

#include "order_generator.hpp"

using namespace Exchange;

// ============================================================================
// OrderGeneratorState Tests
// ============================================================================

class OrderGeneratorStateTest : public ::testing::Test {
 protected:
  void SetUp() override {
    state = std::make_unique<OrderGeneratorState>();
  }
  std::unique_ptr<OrderGeneratorState> state;
};

// --- Sequence Number Tests ---

TEST_F(OrderGeneratorStateTest, SeqNumStartsAtOne) {
  EXPECT_EQ(state->getNextSeqNum(), 1UL);
}

TEST_F(OrderGeneratorStateTest, SeqNumIncrementsSequentially) {
  EXPECT_EQ(state->getNextSeqNum(), 1UL);
  EXPECT_EQ(state->getNextSeqNum(), 2UL);
  EXPECT_EQ(state->getNextSeqNum(), 3UL);
}

// --- Order ID Tests ---

TEST_F(OrderGeneratorStateTest, OrderIdStartsAt1000) {
  EXPECT_EQ(state->getNextOrderId(), 1000UL);
}

TEST_F(OrderGeneratorStateTest, OrderIdIncrementsSequentially) {
  EXPECT_EQ(state->getNextOrderId(), 1000UL);
  EXPECT_EQ(state->getNextOrderId(), 1001UL);
  EXPECT_EQ(state->getNextOrderId(), 1002UL);
}

// --- User/Connection Tracking Tests ---

TEST_F(OrderGeneratorStateTest, RecordAndGetUser) {
  state->recordOrder(1000, "trader1");
  auto user = state->getUser(1000);
  ASSERT_TRUE(user.has_value());
  EXPECT_EQ(*user, "trader1");
}

TEST_F(OrderGeneratorStateTest, GetUserNotFound) {
  auto user = state->getUser(9999);
  EXPECT_FALSE(user.has_value());
}

TEST_F(OrderGeneratorStateTest, RecordAndGetConnection) {
  state->recordOrder(1000, "trader1", 42);
  auto conn = state->getConnection(1000);
  ASSERT_TRUE(conn.has_value());
  EXPECT_EQ(*conn, 42);
}

TEST_F(OrderGeneratorStateTest, GetConnectionNotFound) {
  auto conn = state->getConnection(9999);
  EXPECT_FALSE(conn.has_value());
}

TEST_F(OrderGeneratorStateTest, RemoveOrder) {
  state->recordOrder(1000, "trader1", 42);
  state->removeOrder(1000);

  EXPECT_FALSE(state->getUser(1000).has_value());
  EXPECT_FALSE(state->getConnection(1000).has_value());
}

TEST_F(OrderGeneratorStateTest, RemoveConnectionOrders) {
  state->recordOrder(1000, "trader1", 42);
  state->recordOrder(1001, "trader1", 42);
  state->recordOrder(1002, "trader2", 43);

  state->removeConnectionOrders(42);

  EXPECT_FALSE(state->getUser(1000).has_value());
  EXPECT_FALSE(state->getUser(1001).has_value());
  EXPECT_TRUE(state->getUser(1002).has_value());  // Different connection
}

// --- Event Creation Tests ---

TEST_F(OrderGeneratorStateTest, CreateInsertEvent) {
  auto event = createInsertEvent(1, 100.0, 1000, 100, 50000000, 'B');
  EXPECT_EQ(event.seqNum_, 1UL);
  EXPECT_DOUBLE_EQ(event.time_, 100.0);
  EXPECT_EQ(event.eventType_, 1);
  EXPECT_EQ(event.orderId_, 1000UL);
  EXPECT_EQ(event.size_, 100U);
  EXPECT_EQ(event.price_, 50000000L);
  EXPECT_EQ(event.direction_, 'B');
}

TEST_F(OrderGeneratorStateTest, CreateExecuteEvent) {
  auto event = createExecuteEvent(2, 100.1, 0, 50, 50000000, 'S');
  EXPECT_EQ(event.eventType_, 4);
  EXPECT_EQ(event.orderId_, 0UL);
  EXPECT_EQ(event.size_, 50U);
  EXPECT_EQ(event.direction_, 'S');
}

TEST_F(OrderGeneratorStateTest, CreateDeleteEvent) {
  auto event = createDeleteEvent(3, 100.2, 1000, 100, 50000000, 'B');
  EXPECT_EQ(event.eventType_, 3);
  EXPECT_EQ(event.orderId_, 1000UL);
}

TEST_F(OrderGeneratorStateTest, CreateCancelEvent) {
  auto event = createCancelEvent(4, 100.3, 1000, 50, 50000000, 'B');
  EXPECT_EQ(event.eventType_, 2);
  EXPECT_EQ(event.orderId_, 1000UL);
  EXPECT_EQ(event.size_, 50U);
}

// --- Timestamp Tests ---

TEST_F(OrderGeneratorStateTest, TimestampIncrement) {
  double t1 = state->getNextTimestamp();
  double t2 = state->getNextTimestamp();
  EXPECT_GT(t2, t1);
}

TEST_F(OrderGeneratorStateTest, CustomTimeIncrement) {
  state->setTimeIncrement(1.0);
  double t1 = state->getNextTimestamp();
  double t2 = state->getNextTimestamp();
  EXPECT_NEAR(t2 - t1, 1.0, 0.001);
}

TEST_F(OrderGeneratorStateTest, ResetTime) {
  state->getNextTimestamp();
  state->getNextTimestamp();
  state->resetTime();
  double t = state->getNextTimestamp();
  EXPECT_NEAR(t, state->getCurrentTime(), 0.001);
}

auto main(int argc, char** argv) -> int {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
