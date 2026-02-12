#include <gtest/gtest.h>
#include <chrono>
#include <sstream>
#include <thread>
#include <vector>

#include "exchange_simulator.hpp"
#include "forwardlistadaptor.hpp"

using namespace Exchange;

// ============================================================================
// ExchangeSimulator LIVE mode unit tests
// These test the exchange logic directly (no TCP networking)
// ============================================================================

class ExchangeServerTest : public ::testing::Test {
 protected:
  static constexpr int N = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;
  using SimType = ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE>;

  void SetUp() override {
    sim = std::make_unique<SimType>();
  }

  std::unique_ptr<SimType> sim;

  // Helper to process an order and get feeds
  ExchangeFeedMessages process(const std::string& order) {
    return sim->processLiveOrderWithFeeds(order);
  }

  // Helper to process an order with connection tracking
  ExchangeFeedMessages process(ConnectionId connId, const std::string& order) {
    return sim->processLiveOrderWithFeeds(connId, order);
  }

  // Helper to process a cancel
  ExchangeFeedMessages cancel(ConnectionId connId, const std::string& cancelStr) {
    return sim->processCancelRequest(connId, cancelStr);
  }

  // Helper to process a modify
  ExchangeFeedMessages modify(ConnectionId connId, const std::string& modifyStr) {
    return sim->processModifyRequest(connId, modifyStr);
  }
};

// ============================================================================
// Basic Tests
// ============================================================================

TEST_F(ExchangeServerTest, LimitOrderAck) {
  auto feeds = process("limit,100,50000000,B,trader1");
  ASSERT_EQ(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::ACK);
  EXPECT_EQ(feeds.orderHandlerMessages[0].size, 100UL);
  EXPECT_EQ(feeds.orderHandlerMessages[0].price, 50000000L);
}

TEST_F(ExchangeServerTest, SequentialOrderIds) {
  auto feeds1 = process("limit,100,50000000,B,trader1");
  auto feeds2 = process("limit,100,50100000,S,trader2");

  auto id1 = feeds1.orderHandlerMessages[0].orderId;
  auto id2 = feeds2.orderHandlerMessages[0].orderId;
  EXPECT_GT(id2, id1);
}

TEST_F(ExchangeServerTest, InvalidOrderRejected) {
  EXPECT_THROW(process("stop,100,50000000,B,trader1"), std::invalid_argument);
}

TEST_F(ExchangeServerTest, MarketOrderNoLiquidity) {
  auto feeds = process("market,100,0,B,trader1");
  ASSERT_EQ(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::REJECT);
}

// ============================================================================
// Trading Tests
// ============================================================================

TEST_F(ExchangeServerTest, MarketBuyFillsAgainstAsk) {
  // Place a sell limit order
  auto askFeeds = process("limit,100,50000000,S,seller");
  ASSERT_EQ(askFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(askFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::ACK);

  // Place a market buy
  auto buyFeeds = process("market,50,0,B,buyer");
  ASSERT_GE(buyFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(buyFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::FILL);
  EXPECT_EQ(buyFeeds.orderHandlerMessages[0].size, 50UL);
  EXPECT_EQ(buyFeeds.orderHandlerMessages[0].price, 50000000L);
}

TEST_F(ExchangeServerTest, MarketBuyMultipleFills) {
  // Place two sell limit orders at different prices
  process("limit,50,50000000,S,seller1");
  process("limit,75,50100000,S,seller2");

  // Place a market buy that sweeps both levels
  auto feeds = process("market,100,0,B,buyer");
  ASSERT_EQ(feeds.orderHandlerMessages.size(), 2);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::FILL);
  EXPECT_EQ(feeds.orderHandlerMessages[0].size, 50UL);
  EXPECT_EQ(feeds.orderHandlerMessages[0].price, 50000000L);
  EXPECT_EQ(feeds.orderHandlerMessages[1].type, OrderHandlerMessageType::FILL);
  EXPECT_EQ(feeds.orderHandlerMessages[1].size, 50UL);
  EXPECT_EQ(feeds.orderHandlerMessages[1].price, 50100000L);
}

TEST_F(ExchangeServerTest, LimitOrderCrossing) {
  // Place a buy limit order
  process("limit,100,50000000,B,buyer");

  // Place a sell limit order that crosses
  auto feeds = process("limit,100,50000000,S,seller");
  ASSERT_GE(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::FILL);
}

TEST_F(ExchangeServerTest, LimitOrderPartialCross) {
  // Place a sell limit order for 50 shares
  process("limit,50,50000000,S,seller");

  // Place a buy limit order for 200 shares that partially crosses
  auto feeds = process("limit,200,50000000,B,buyer");

  // Should have messages for the partial fill
  bool hasPartialFill = false;
  bool hasAck = false;
  for (const auto& msg : feeds.orderHandlerMessages) {
    if (msg.type == OrderHandlerMessageType::PARTIAL_FILL) hasPartialFill = true;
    if (msg.type == OrderHandlerMessageType::ACK) hasAck = true;
  }
  EXPECT_TRUE(hasPartialFill || hasAck);
}

// ============================================================================
// STP Feed Tests
// ============================================================================

TEST_F(ExchangeServerTest, STPTradeOnMarketFill) {
  process("limit,100,50000000,S,seller");
  auto feeds = process("market,50,0,B,buyer");

  ASSERT_EQ(feeds.stpMessages.size(), 1);
  EXPECT_EQ(feeds.stpMessages[0].size, 50UL);
  EXPECT_EQ(feeds.stpMessages[0].price, 50000000L);
  EXPECT_EQ(feeds.stpMessages[0].aggressor_side, 'B');
}

TEST_F(ExchangeServerTest, STPTradeOnCross) {
  process("limit,100,50000000,B,buyer");
  auto feeds = process("limit,100,50000000,S,seller");

  ASSERT_GE(feeds.stpMessages.size(), 1);
  EXPECT_EQ(feeds.stpMessages[0].aggressor_side, 'S');
}

// ============================================================================
// Passive Fill Tests
// ============================================================================

TEST_F(ExchangeServerTest, PassiveFillNotification) {
  // Track passive fill notifications
  std::vector<std::pair<ConnectionId, std::string>> asyncMessages;
  sim->setAsyncMessageCallback([&](ConnectionId connId, const std::string& msg) -> bool {
    asyncMessages.emplace_back(connId, msg);
    return true;
  });

  // Seller places limit order (connection 10)
  auto askFeeds = process(10, "limit,100,50000000,S,seller");
  auto sellOrderId = askFeeds.orderHandlerMessages[0].orderId;

  // Buyer places market order (connection 20)
  process(20, "market,50,0,B,buyer");

  // Seller should get passive fill notification
  ASSERT_GE(asyncMessages.size(), 1);
  EXPECT_EQ(asyncMessages[0].first, 10);  // seller's connection
  // Message should mention the sell order ID
  EXPECT_NE(asyncMessages[0].second.find(std::to_string(sellOrderId)), std::string::npos);
}

TEST_F(ExchangeServerTest, PassivePartialFillWithRemainder) {
  std::vector<std::pair<ConnectionId, std::string>> asyncMessages;
  sim->setAsyncMessageCallback([&](ConnectionId connId, const std::string& msg) -> bool {
    asyncMessages.emplace_back(connId, msg);
    return true;
  });

  // Seller places limit order for 100 shares (connection 10)
  process(10, "limit,100,50000000,S,seller");

  // Buyer buys only 40 shares (connection 20)
  process(20, "market,40,0,B,buyer");

  // Seller should get PARTIAL_FILL notification
  ASSERT_GE(asyncMessages.size(), 1);
  EXPECT_NE(asyncMessages[0].second.find("PARTIAL_FILL"), std::string::npos);
  // Remainder should be 60
  EXPECT_NE(asyncMessages[0].second.find("60"), std::string::npos);
}

// ============================================================================
// Cancel Tests
// ============================================================================

TEST_F(ExchangeServerTest, CancelOrder) {
  // Place an order
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto orderId = feeds.orderHandlerMessages[0].orderId;

  // Cancel it
  auto cancelFeeds = cancel(10, "cancel," + std::to_string(orderId) + ",trader1");
  ASSERT_EQ(cancelFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(cancelFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::CANCEL_ACK);
  EXPECT_EQ(cancelFeeds.orderHandlerMessages[0].orderId, orderId);
}

TEST_F(ExchangeServerTest, CancelNonexistentOrder) {
  auto feeds = cancel(10, "cancel,99999,trader1");
  ASSERT_EQ(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::REJECT);
}

TEST_F(ExchangeServerTest, CancelWrongUser) {
  auto orderFeeds = process(10, "limit,100,50000000,B,trader1");
  auto orderId = orderFeeds.orderHandlerMessages[0].orderId;

  // Try to cancel with wrong user
  auto feeds = cancel(10, "cancel," + std::to_string(orderId) + ",wronguser");
  ASSERT_EQ(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::REJECT);
}

TEST_F(ExchangeServerTest, CancelRemovesFromBook) {
  // Place a buy order
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto orderId = feeds.orderHandlerMessages[0].orderId;

  // Verify it's in the book
  auto bestBid = sim->getBestBidPrice();
  ASSERT_TRUE(bestBid.has_value());
  EXPECT_EQ(*bestBid, 50000000L);

  // Cancel it
  cancel(10, "cancel," + std::to_string(orderId) + ",trader1");

  // Verify it's gone from the book
  EXPECT_FALSE(sim->getBestBidPrice().has_value());
}

TEST_F(ExchangeServerTest, CancelPartiallyFilledOrder) {
  std::vector<std::pair<ConnectionId, std::string>> asyncMessages;
  sim->setAsyncMessageCallback([&](ConnectionId connId, const std::string& msg) -> bool {
    asyncMessages.emplace_back(connId, msg);
    return true;
  });

  // Place sell limit for 100 shares
  auto sellFeeds = process(10, "limit,100,50000000,S,seller");
  auto orderId = sellFeeds.orderHandlerMessages[0].orderId;

  // Buy 40 shares (partial fill)
  process(20, "market,40,0,B,buyer");

  // Cancel remainder
  auto cancelFeeds = cancel(10, "cancel," + std::to_string(orderId) + ",seller");
  ASSERT_EQ(cancelFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(cancelFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::CANCEL_ACK);
  EXPECT_EQ(cancelFeeds.orderHandlerMessages[0].size, 60UL);  // Remaining 60 shares
}

TEST_F(ExchangeServerTest, CancelAlreadyFilledOrder) {
  std::vector<std::pair<ConnectionId, std::string>> asyncMessages;
  sim->setAsyncMessageCallback([&](ConnectionId connId, const std::string& msg) -> bool {
    asyncMessages.emplace_back(connId, msg);
    return true;
  });

  // Place sell limit for 100 shares
  auto sellFeeds = process(10, "limit,100,50000000,S,seller");
  auto orderId = sellFeeds.orderHandlerMessages[0].orderId;

  // Buy all 100 shares (full fill)
  process(20, "market,100,0,B,buyer");

  // Try to cancel - should be rejected (order already fully filled and removed)
  auto cancelFeeds = cancel(10, "cancel," + std::to_string(orderId) + ",seller");
  ASSERT_EQ(cancelFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(cancelFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::REJECT);
}

// ============================================================================
// Modify Tests
// ============================================================================

TEST_F(ExchangeServerTest, ModifyOrderPrice) {
  // Place a buy limit order
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto orderId = feeds.orderHandlerMessages[0].orderId;

  // Modify to a new price
  auto modFeeds = modify(10, "modify," + std::to_string(orderId) + ",100,50100000,trader1");
  ASSERT_EQ(modFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(modFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::MODIFY_ACK);

  // Verify new price in book
  auto bestBid = sim->getBestBidPrice();
  ASSERT_TRUE(bestBid.has_value());
  EXPECT_EQ(*bestBid, 50100000L);
}

TEST_F(ExchangeServerTest, ModifyOrderSize) {
  // Place a buy limit order
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto orderId = feeds.orderHandlerMessages[0].orderId;

  // Modify to a new size
  auto modFeeds = modify(10, "modify," + std::to_string(orderId) + ",200,50000000,trader1");
  ASSERT_EQ(modFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(modFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::MODIFY_ACK);

  // Verify new size in book
  auto bestBidSize = sim->getBestBidSize();
  ASSERT_TRUE(bestBidSize.has_value());
  EXPECT_EQ(*bestBidSize, 200UL);
}

TEST_F(ExchangeServerTest, ModifyOrderBoth) {
  // Place a buy limit order
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto orderId = feeds.orderHandlerMessages[0].orderId;

  // Modify both price and size
  auto modFeeds = modify(10, "modify," + std::to_string(orderId) + ",200,50100000,trader1");
  ASSERT_EQ(modFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(modFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::MODIFY_ACK);

  auto bestBid = sim->getBestBidPrice();
  EXPECT_EQ(*bestBid, 50100000L);
  auto bestBidSize = sim->getBestBidSize();
  EXPECT_EQ(*bestBidSize, 200UL);
}

TEST_F(ExchangeServerTest, ModifyNonexistentOrder) {
  auto feeds = modify(10, "modify,99999,200,50000000,trader1");
  ASSERT_EQ(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::REJECT);
}

TEST_F(ExchangeServerTest, ModifyWrongUser) {
  auto orderFeeds = process(10, "limit,100,50000000,B,trader1");
  auto orderId = orderFeeds.orderHandlerMessages[0].orderId;

  auto feeds = modify(10, "modify," + std::to_string(orderId) + ",200,50000000,wronguser");
  ASSERT_EQ(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::REJECT);
}

TEST_F(ExchangeServerTest, ModifyAlreadyFilledOrder) {
  std::vector<std::pair<ConnectionId, std::string>> asyncMessages;
  sim->setAsyncMessageCallback([&](ConnectionId connId, const std::string& msg) -> bool {
    asyncMessages.emplace_back(connId, msg);
    return true;
  });

  // Place and fill a sell order
  auto sellFeeds = process(10, "limit,100,50000000,S,seller");
  auto orderId = sellFeeds.orderHandlerMessages[0].orderId;
  process(20, "market,100,0,B,buyer");

  // Try to modify
  auto feeds = modify(10, "modify," + std::to_string(orderId) + ",200,50100000,seller");
  ASSERT_EQ(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::REJECT);
}

TEST_F(ExchangeServerTest, ModifyGetsNewOrderId) {
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto oldId = feeds.orderHandlerMessages[0].orderId;

  auto modFeeds = modify(10, "modify," + std::to_string(oldId) + ",200,50000000,trader1");
  auto newId = modFeeds.orderHandlerMessages[0].remainderSize;  // new order ID

  EXPECT_NE(newId, oldId);
  EXPECT_GT(newId, oldId);
}

TEST_F(ExchangeServerTest, ModifyOldOrderIdNotCancellable) {
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto oldId = feeds.orderHandlerMessages[0].orderId;

  // Modify
  modify(10, "modify," + std::to_string(oldId) + ",200,50000000,trader1");

  // Try to cancel old ID - should fail
  auto cancelFeeds = cancel(10, "cancel," + std::to_string(oldId) + ",trader1");
  ASSERT_EQ(cancelFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(cancelFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::REJECT);
}

TEST_F(ExchangeServerTest, ModifyNewOrderIdCancellable) {
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto oldId = feeds.orderHandlerMessages[0].orderId;

  auto modFeeds = modify(10, "modify," + std::to_string(oldId) + ",200,50000000,trader1");
  auto newId = modFeeds.orderHandlerMessages[0].remainderSize;

  // Cancel new ID should work
  auto cancelFeeds = cancel(10, "cancel," + std::to_string(newId) + ",trader1");
  ASSERT_EQ(cancelFeeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(cancelFeeds.orderHandlerMessages[0].type, OrderHandlerMessageType::CANCEL_ACK);
}

TEST_F(ExchangeServerTest, ModifyUpdatesBook) {
  // Place bid at 50000000
  auto feeds = process(10, "limit,100,50000000,B,trader1");
  auto orderId = feeds.orderHandlerMessages[0].orderId;

  EXPECT_EQ(*sim->getBestBidPrice(), 50000000L);

  // Modify to 50100000
  modify(10, "modify," + std::to_string(orderId) + ",100,50100000,trader1");

  EXPECT_EQ(*sim->getBestBidPrice(), 50100000L);
}

TEST_F(ExchangeServerTest, ModifyCrossingPriceFills) {
  std::vector<std::pair<ConnectionId, std::string>> asyncMessages;
  sim->setAsyncMessageCallback([&](ConnectionId connId, const std::string& msg) -> bool {
    asyncMessages.emplace_back(connId, msg);
    return true;
  });

  // Place ask at 50000000
  process(10, "limit,100,50000000,S,seller");

  // Place bid at 49900000 (no cross)
  auto bidFeeds = process(20, "limit,100,49900000,B,buyer");
  auto bidId = bidFeeds.orderHandlerMessages[0].orderId;

  // Modify bid to cross: 50000000 (crosses with ask)
  auto modFeeds = modify(20, "modify," + std::to_string(bidId) + ",100,50000000,buyer");

  // The modify should trigger a fill
  ASSERT_GE(modFeeds.stpMessages.size(), 1);
}

// ============================================================================
// Multiple Clients Tests
// ============================================================================

TEST_F(ExchangeServerTest, MultipleClientsConcurrentOrders) {
  // Multiple clients place orders
  auto f1 = process(10, "limit,100,50000000,B,client1");
  auto f2 = process(20, "limit,100,50100000,S,client2");
  auto f3 = process(30, "limit,50,49900000,B,client3");

  auto id1 = f1.orderHandlerMessages[0].orderId;
  auto id2 = f2.orderHandlerMessages[0].orderId;
  auto id3 = f3.orderHandlerMessages[0].orderId;

  // All IDs should be unique
  EXPECT_NE(id1, id2);
  EXPECT_NE(id2, id3);
  EXPECT_NE(id1, id3);
}

// ============================================================================
// Book Display Tests
// ============================================================================

TEST_F(ExchangeServerTest, EmptyBookSnapshot) {
  auto book = sim->getBook();
  EXPECT_TRUE(book.bids.empty());
  EXPECT_TRUE(book.asks.empty());
}

TEST_F(ExchangeServerTest, BookSnapshotWithOrders) {
  process("limit,100,50000000,B,trader1");
  process("limit,50,50100000,S,trader2");

  auto book = sim->getBook();
  ASSERT_EQ(book.bids.size(), 1);
  ASSERT_EQ(book.asks.size(), 1);
  EXPECT_EQ(book.bids[0].price_, 50000000L);
  EXPECT_EQ(book.bids[0].size_, 100UL);
  EXPECT_EQ(book.asks[0].price_, 50100000L);
  EXPECT_EQ(book.asks[0].size_, 50UL);
}

// ============================================================================
// Comprehensive Trading Scenarios
// ============================================================================

TEST_F(ExchangeServerTest, MarketSellFillsAgainstBid) {
  process("limit,100,50000000,B,buyer");
  auto feeds = process("market,50,0,S,seller");

  ASSERT_GE(feeds.orderHandlerMessages.size(), 1);
  EXPECT_EQ(feeds.orderHandlerMessages[0].type, OrderHandlerMessageType::FILL);
  EXPECT_EQ(feeds.orderHandlerMessages[0].size, 50UL);
  EXPECT_EQ(feeds.orderHandlerMessages[0].price, 50000000L);
}

TEST_F(ExchangeServerTest, LimitSellCrossingMultipleBids) {
  // Place multiple bids at different prices
  process("limit,100,50200000,B,buyer1");
  process("limit,100,50100000,B,buyer2");
  process("limit,100,50000000,B,buyer3");

  // Place an aggressive sell that crosses multiple levels
  auto feeds = process("limit,250,50000000,S,seller");

  // Should fill at best prices first
  EXPECT_GE(feeds.stpMessages.size(), 2);
}

TEST_F(ExchangeServerTest, SelfTradeNotPrevented) {
  // Place a buy order
  process(10, "limit,100,50000000,B,trader1");

  // Same trader places a crossing sell
  auto feeds = process(10, "limit,100,50000000,S,trader1");

  // Trade should still happen (exchange doesn't prevent self-trading)
  EXPECT_GE(feeds.stpMessages.size(), 1);
}

TEST_F(ExchangeServerTest, LargeOrderSweep) {
  // Build a deep ask book
  for (int i = 0; i < 5; i++) {
    process("limit,100," + std::to_string(50000000 + i * 10000) + ",S,seller" + std::to_string(i));
  }

  // Large market buy sweeps all levels
  auto feeds = process("market,500,0,B,bigbuyer");

  // Should have fills at each level
  EXPECT_EQ(feeds.orderHandlerMessages.size(), 5);
  for (const auto& msg : feeds.orderHandlerMessages) {
    EXPECT_EQ(msg.type, OrderHandlerMessageType::FILL);
    EXPECT_EQ(msg.size, 100UL);
  }
}

TEST_F(ExchangeServerTest, ZeroSpreadCrossing) {
  // Place orders that create zero spread
  process("limit,100,50000000,B,buyer");
  auto feeds = process("limit,100,50000000,S,seller");

  // Should cross and trade
  EXPECT_GE(feeds.stpMessages.size(), 1);
  // Book should be empty after
  EXPECT_FALSE(sim->getBestBidPrice().has_value());
  EXPECT_FALSE(sim->getBestAskPrice().has_value());
}

auto main(int argc, char** argv) -> int {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
