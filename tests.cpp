#include <gtest/gtest.h>
#include <chrono>
#include <future>
#include <numeric>
#include <random>
#include <syncstream>
#include <thread>
#include <vector>

#include "forwardlistadaptor.hpp"
#include "orderbook.hpp"
#include "orderbook_validator.hpp"
#include "tradejournal.hpp"

class OrderBookTest : public ::testing::Test {
 protected:
  static constexpr int N = 5;
  static unsigned long seqNum;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;
  using InnerType = OrderBook<BidContainer, AskContainer>;
  using OrderBookType = TradeJournalerOrderBook<BidContainer, AskContainer>;

  void SetUp() override {
    // orderbook = std::make_unique<OrderBook<BidContainer, AskContainer>>();
    orderbook = std::make_unique<OrderBookType>(InnerType{});
  }

  std::unique_ptr<TradeJournalerOrderBook<BidContainer, AskContainer>> orderbook;
  // std::unique_ptr<OrderBook<BidContainer, AskContainer>> orderbook;

  Message::eventLOBSTER createEvent(double time, short type, unsigned long orderId, unsigned size,
                                    long price, char direction) {
    return Message::eventLOBSTER{seqNum++, time, type, orderId, size, price, direction};
  }
};

unsigned long OrderBookTest::seqNum = 0;

TEST_F(OrderBookTest, EmptyBookHasNoLevels) {
  auto book = orderbook->getBook();
  EXPECT_TRUE(book.bids.empty());
  EXPECT_TRUE(book.asks.empty());
}

TEST_F(OrderBookTest, SingleBidOrder) {
  auto event = createEvent(1.0, 1, 1001, 100, 10000, 'B');
  orderbook->processEvent(event);

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].price_, 10000);
  EXPECT_EQ(book.bids[0].size_, 100);
}

TEST_F(OrderBookTest, PriceTimePriorityForBids) {
  // Add orders at same price level
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 10000, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 1003, 23, 10011, 'B'));
  orderbook->processEvent(createEvent(1.3, 1, 1004, 1181, 10010, 'B'));
  orderbook->processEvent(createEvent(1.4, 1, 1005, 4411, 11012, 'S'));
  orderbook->processEvent(createEvent(1.5, 1, 1006, 12, 9999, 'B'));

  // Execute partial
  orderbook->processEvent(createEvent(1.6, 4, 1007, 23, 10011, 'B'));
  orderbook->processEvent(createEvent(1.7, 4, 1008, 1181, 10010, 'B'));
  orderbook->processEvent(createEvent(1.8, 4, 1009, 75, 10000, 'B'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 2);
  ASSERT_EQ(book.asks.size(), 1);
  EXPECT_EQ(book.bids[0].price_, 10000);
  EXPECT_EQ(book.bids[0].size_, 75);  // First order partially executed (25 left)
  EXPECT_EQ(book.bids[0].orderCount_, 2);

  // Execute partial again consuming 2 orders
  orderbook->processEvent(createEvent(1.8, 4, 1009, 50, 10000, 'B'));

  book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 2);
  ASSERT_EQ(book.bids[0].price_, 10000);
  ASSERT_EQ(book.bids[0].size_, 25);
  ASSERT_EQ(book.bids[0].orderCount_, 1);
}

TEST_F(OrderBookTest, OrderCancellation) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 2, 1001, 0, 0, 'B'));  // Cancel

  auto book = orderbook->getBook();
  EXPECT_TRUE(book.bids.empty());
}

TEST_F(OrderBookTest, MultipleBookLevels) {
  // Add bids at different prices
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 9900, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 1003, 75, 10100, 'B'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 3);
  EXPECT_EQ(book.bids[0].price_, 10100);  // Best bid first
  EXPECT_EQ(book.bids[1].price_, 10000);
  EXPECT_EQ(book.bids[2].price_, 9900);
}

TEST_F(OrderBookTest, OrderUpdate) {
  // LOBSTER doesn't have an "update" event type. To modify an order,
  // you delete it and reinsert with new parameters
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 3, 1001, 0, 0, 'B'));  // Delete
  orderbook->processEvent(createEvent(1.2, 1, 1001, 150, 10000, 'B'));  // Reinsert with new size

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].size_, 150);
}

TEST_F(OrderBookTest, CrossedBook) {
  // Add bid and ask that could match
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 2001, 100, 9900, 'S'));

  // Book is crossed, then empty

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 0);
  ASSERT_EQ(book.asks.size(), 0);
  auto journal = orderbook->get_journal().get_store();
  for (auto it = journal.begin(); it != journal.end(); ++it) {
    auto seqNum = it->first;
    auto trade = it->second;

    // Price improved!!
    EXPECT_EQ(trade.price_, 10000);
    EXPECT_EQ(trade.size_, 100);
  }
}

TEST_F(OrderBookTest, LargeBookSnapshot) {
  // Create baseline book with multiple levels
  for (int i = 0; i < 10; ++i) {
    orderbook->processEvent(createEvent(1.0 + i, 1, 1001 + i, 100, 10000 - i * 100, 'B'));
    orderbook->processEvent(createEvent(1.0 + i, 1, 2001 + i, 100, 10100 + i * 100, 'S'));
  }

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 5);  // Should only show N levels
  ASSERT_EQ(book.asks.size(), 5);

  // Verify price ordering
  for (size_t i = 1; i < book.bids.size(); ++i) {
    EXPECT_GT(book.bids[i - 1].price_, book.bids[i].price_);
    EXPECT_LT(book.asks[i - 1].price_, book.asks[i].price_);
  }
}

TEST_F(OrderBookTest, FullOrderExecution) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 10000, 'B'));
  orderbook->processEvent(createEvent(1.2, 4, 0, 100, 10000, 'B'));  // Execute first order fully

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].price_, 10000);
  EXPECT_EQ(book.bids[0].size_, 50);  // Only second order remains
}

TEST_F(OrderBookTest, MultipleExecutionsAtSamePrice) {
  // Add three orders at same price
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 10000, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 1003, 75, 10000, 'B'));

  // Execute more than first order
  orderbook->processEvent(createEvent(1.3, 4, 0, 120, 10000, 'B'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].size_, 105);  // Only part of second order and full third order remain
}

TEST_F(OrderBookTest, BaseLine1_SimpleBidExecution) {
  // Submit orders
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));  // Bid 100@100.00
  orderbook->processEvent(createEvent(1.1, 1, 1002, 150, 10000, 'B'));  // Bid 150@100.00
  orderbook->processEvent(createEvent(1.2, 1, 1003, 200, 10001, 'B'));  // Bid 200@100.01

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 2);
  EXPECT_EQ(book.bids[0].price_, 10001);
  EXPECT_EQ(book.bids[0].size_, 200);
  EXPECT_EQ(book.bids[1].price_, 10000);
  EXPECT_EQ(book.bids[1].size_, 250);  // Aggregated size at 100.00

  // Execute against best bid
  orderbook->processEvent(createEvent(1.3, 4, 0, 150, 10001, 'B'));

  book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 2);
  EXPECT_EQ(book.bids[0].price_, 10001);
  EXPECT_EQ(book.bids[0].size_, 50);  // 200 - 150 = 50
  EXPECT_EQ(book.bids[1].price_, 10000);
  EXPECT_EQ(book.bids[1].size_, 250);  // Untouched
}

TEST_F(OrderBookTest, BaseLine2_CrossedBook) {
  // Build bid side
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 150, 10001, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 1003, 200, 10002, 'B'));

  // Build ask side
  orderbook->processEvent(createEvent(1.3, 1, 2001, 120, 10003, 'S'));
  orderbook->processEvent(createEvent(1.4, 1, 2002, 180, 10004, 'S'));
  orderbook->processEvent(createEvent(1.5, 1, 2003, 140, 10005, 'S'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 3);
  ASSERT_EQ(book.asks.size(), 3);

  // Execute multiple orders
  orderbook->processEvent(
      createEvent(1.6, 4, 0, 175, 10002, 'B'));  // Partial execution at best bid
  orderbook->processEvent(
      createEvent(1.7, 4, 0, 100, 10004, 'S'));  // Partial execution at ask level

  book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].price_, 10002);
  EXPECT_EQ(book.bids[0].size_, 25);
  EXPECT_EQ(book.asks[0].price_, 10003);
  EXPECT_EQ(book.asks[0].size_, 20);
}

TEST_F(OrderBookTest, BaseLine3_MultiLevelExecution) {
  // Build deep book on bid side
  for (int i = 0; i < 5; i++) {
    orderbook->processEvent(createEvent(1.0 + i, 1, 1001 + i, 100, 10000 + i, 'B'));
    orderbook->processEvent(
        createEvent(1.5 + i, 1, 1501 + i, 100, 10000 + i, 'B'));  // Same price levels
  }

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 5);
  for (int i = 0; i < 5; i++) {
    EXPECT_EQ(book.bids[i].price_, 10004 - i);
    EXPECT_EQ(book.bids[i].size_, 200);  // Both orders at each level
  }

  book = orderbook->getBook();

  // Execute at multiple levels
  orderbook->processEvent(createEvent(2.0, 4, 0, 150, 10004, 'B'));  // Best bid
  orderbook->processEvent(createEvent(2.1, 4, 0, 250, 10003, 'B'));  // Second level
  orderbook->processEvent(createEvent(2.2, 4, 0, 100, 10002, 'B'));  // Third level

  book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].price_, 10002);
  EXPECT_EQ(book.bids[0].size_, 100);
  EXPECT_EQ(book.bids[1].price_, 10001);
  EXPECT_EQ(book.bids[1].size_, 200);
  EXPECT_EQ(book.bids[2].price_, 10000);
  EXPECT_EQ(book.bids[2].size_, 200);
}

TEST_F(OrderBookTest, BaseLine4_InterleavedOrdersAndExecutions) {
  // Initial orders
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 150, 10001, 'B'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 2);

  // Execute first order
  orderbook->processEvent(createEvent(1.2, 4, 0, 50, 10001, 'B'));

  // Add more orders
  orderbook->processEvent(createEvent(1.3, 1, 1003, 200, 10002, 'B'));
  orderbook->processEvent(createEvent(1.4, 1, 1004, 175, 10001, 'B'));

  book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].price_, 10002);
  EXPECT_EQ(book.bids[0].size_, 200);
  EXPECT_EQ(book.bids[1].price_, 10001);
  EXPECT_EQ(book.bids[1].size_, 275);

  // More executions
  orderbook->processEvent(createEvent(1.5, 4, 0, 150, 10002, 'B'));
  orderbook->processEvent(createEvent(1.6, 4, 0, 100, 10001, 'B'));

  book = orderbook->getBook();
  EXPECT_EQ(book.bids.size(), 2);
  EXPECT_EQ(book.bids[0].price_, 10001);
  EXPECT_EQ(book.bids[0].size_, 225);
  EXPECT_EQ(book.bids[1].price_, 10000);
  EXPECT_EQ(book.bids[1].size_, 100);
}

TEST_F(OrderBookTest, BaseLine5_FullBookOperations) {
  // Build full book both sides
  for (int i = 0; i < 5; i++) {
    // Bids
    orderbook->processEvent(createEvent(1.0 + i, 1, 1001 + i, 100, 10000 + i, 'B'));
    orderbook->processEvent(createEvent(1.5 + i, 1, 1501 + i, 100, 10000 + i, 'B'));
    // Asks
    orderbook->processEvent(createEvent(2.0 + i, 1, 2001 + i, 100, 10010 + i, 'S'));
    orderbook->processEvent(createEvent(2.5 + i, 1, 2501 + i, 100, 10010 + i, 'S'));
  }

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 5);
  ASSERT_EQ(book.asks.size(), 5);

  // Interleaved executions on both sides
  orderbook->processEvent(createEvent(3.0, 4, 0, 100, 10004, 'B'));  // Best bid
  orderbook->processEvent(createEvent(3.1, 4, 0, 144, 10010, 'S'));  // Best ask
  book = orderbook->getBook();
  orderbook->processEvent(createEvent(3.2, 4, 0, 100, 10003, 'B'));  // Second best bid
  orderbook->processEvent(createEvent(3.3, 4, 0, 186, 10011, 'S'));  // Second best ask

  book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].price_, 10003);
  EXPECT_EQ(book.bids[0].size_, 200);
  EXPECT_EQ(book.asks[0].price_, 10011);
  EXPECT_EQ(book.asks[0].size_, 70);
  EXPECT_EQ(book.asks[1].price_, 10012);
  EXPECT_EQ(book.asks[1].size_, 200);
}

TEST_F(OrderBookTest, InterleavedOrdersMany1) {
  // Initial batch of 10 orders at different price levels
  for (int i = 0; i < 10; i++) {
    orderbook->processEvent(
        createEvent(1.0 + i * 0.1, 1, 1001 + i, 100UL, static_cast<long>(10000 + i * 2), 'B'));
  }
  // After initial 10 orders, book looks like (showing all orders):
  // 100@100.18 (id: 1010)
  // 100@100.16 (id: 1009)
  // 100@100.14 (id: 1008)
  // 100@100.12 (id: 1007)
  // 100@100.10 (id: 1006)
  // 100@100.08 (id: 1005)
  // 100@100.06 (id: 1004)
  // 100@100.04 (id: 1003)
  // 100@100.02 (id: 1002)
  // 100@100.00 (id: 1001)

  // Execute 3 trades
  orderbook->processEvent(createEvent(2.0, 4, 0, 50UL, static_cast<long>(10018), 'B'));
  // After first execution:
  // 50@100.18  (id: 1010) <- partially executed
  // 100@100.16 (id: 1009)
  // 100@100.14 (id: 1008)
  // ...

  orderbook->processEvent(createEvent(2.1, 4, 0, 100UL, static_cast<long>(10016), 'B'));
  // After second execution:
  // 50@100.16   (id: 1009) <- partially executed
  // 100@100.14 (id: 1008)
  // ...

  orderbook->processEvent(createEvent(2.2, 4, 0, 75UL, static_cast<long>(10014), 'B'));
  // After third execution:
  // 100@100.12 (id: 1007)
  // 100@100.10 (id: 1006)
  // ...

  // Add 5 more orders at higher prices
  for (int i = 0; i < 5; i++) {
    orderbook->processEvent(
        createEvent(2.5 + i * 0.1, 1, 1101 + i, 150UL, static_cast<long>(10019 + i * 2), 'B'));
  }
  // After adding 5 more orders:
  // 150@100.27 (id: 1105)
  // 150@100.25 (id: 1104)
  // 150@100.23 (id: 1103)
  // 150@100.21 (id: 1102)
  // 150@100.19 (id: 1101)
  // 100@100.12  (id: 1007)
  // 100@100.10  (id: 1006)
  // ...

  // Execute 4 more trades
  orderbook->processEvent(createEvent(3.0, 4, 0, 150UL, static_cast<long>(10027), 'B'));
  orderbook->processEvent(createEvent(3.1, 4, 0, 100UL, static_cast<long>(10025), 'B'));
  orderbook->processEvent(createEvent(3.2, 4, 0, 75UL, static_cast<long>(10023), 'B'));
  orderbook->processEvent(createEvent(3.3, 4, 0, 50UL, static_cast<long>(10021), 'B'));
  // After these 4 executions:
  // 75@100.21 (id: 1102) <- partially executed
  // 150@100.19 (id: 1101)
  // 100@100.12  (id: 1007)
  // 100@100.10  (id: 1006)
  // ...

  // Add 5 more orders at even higher prices
  for (int i = 0; i < 5; i++) {
    orderbook->processEvent(
        createEvent(3.5 + i * 0.1, 1, 1201 + i, 200UL, static_cast<long>(10028 + i * 2), 'B'));
  }
  // After adding these orders:
  // 200@100.36 (id: 1205)
  // 200@100.34 (id: 1204)
  // 200@100.32 (id: 1203)
  // 200@100.30 (id: 1202)
  // 200@100.28 (id: 1201)
  // 50@100.25  (id: 1104)
  // 75@100.21 (id: 1102)
  // 150@100.19 (id: 1101)
  // 100@100.12  (id: 1007)
  // 100@100.10  (id: 1006)
  // ...

  // Final batch of orders
  for (int i = 0; i < 5; i++) {
    orderbook->processEvent(
        createEvent(4.0 + i * 0.1, 1, 1301 + i, 125UL, static_cast<long>(10037 + i * 2), 'B'));
  }
  // After final orders:
  // 125@100.45 (id: 1305)
  // 125@100.43 (id: 1304)
  // 125@100.41 (id: 1303)
  // 125@100.39 (id: 1302)
  // 125@100.37 (id: 1301)
  // 200@100.36 (id: 1205)
  // 200@100.34 (id: 1204)
  // 200@100.32 (id: 1203)
  // 200@100.30 (id: 1202)
  // 200@100.28 (id: 1201)
  // 50@100.25  (id: 1104)
  // 75@100.21 (id: 1102)
  // 150@100.19 (id: 1101)
  // 100@100.12  (id: 1007)
  // 100@100.10  (id: 1006)
  // ...

  // Final executions
  orderbook->processEvent(createEvent(4.5, 4, 0, 100UL, static_cast<long>(10036), 'B'));
  orderbook->processEvent(createEvent(4.6, 4, 0, 200UL, static_cast<long>(10034), 'B'));
  orderbook->processEvent(createEvent(4.7, 4, 0, 125UL, static_cast<long>(10032), 'B'));

  // Final state:
  // 75@100.39 (id: 1302)
  // 125@100.37 (id: 1301)
  // 200@100.36 (id: 1205)
  // 200@100.34 (id: 1204)
  // 200@100.32 (id: 1203)
  // 200@100.30 (id: 1202)
  // 200@100.28 (id: 1201)
  // 50@100.25  (id: 1104)
  // 75@100.21 (id: 1102)
  // 150@100.19 (id: 1101)
  // 100@100.12  (id: 1007)
  // 100@100.10  (id: 1006)
  // ...

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 5);
  EXPECT_EQ(book.bids[0].price_, 10039);
  EXPECT_EQ(book.bids[0].size_, 75);
  EXPECT_EQ(book.bids[4].price_, 10032);
  EXPECT_EQ(book.bids[4].size_, 200);
  EXPECT_EQ(orderbook->getBestBidPrice(), 10039);
}

TEST_F(OrderBookTest, InterleavedOrdersManyCrossedBook1) {
  // Initial batch of 10 bid orders at different price levels
  const int num_bids = 10;
  const int num_asks = 10;
  for (int i = 0; i < num_bids; i++) {
    orderbook->processEvent(createEvent(1.0 + i * 0.1, 1, 1011 + i, 100UL,
                                        static_cast<long>(10000 + i * 2), 'B'));
  }
  // After initial 10 bid orders, book looks like:
  // BidSide
  // =======
  // 100@10018 (id: 1020)
  // 100@10016 (id: 1019)
  // 100@10014 (id: 1018)
  // 100@10012 (id: 1017)
  // 100@10010 (id: 1016)
  // 100@10008 (id: 1015)
  // 100@10006 (id: 1014)
  // 100@10004 (id: 1013)
  // 100@10002 (id: 1012)
  // 100@10000 (id: 1011)

  // Add 10 ask orders
  for (int i = 0; i < 10; ++i) {
    orderbook->processEvent(createEvent(num_bids + 1.0 + i * .01, 1, 2011 + i, 100UL,
                                        static_cast<long>(10020 + i * 2), 'S'));
  }

  // After both loops, book should be:
  // BidSide: 10000, 10002, 10004, 10006, 10008, 10010, 10012, 10014, 10016, 10018
  // AskSide: 10020, 10022, 10024, 10026, 10028, 10030, 10032, 10034, 10036, 10038

  // Each price level has exactly one 100-size order
  EXPECT_EQ(orderbook->sizeAtPrice(10018, true).value_or(0), 100);
  EXPECT_EQ(orderbook->sizeAtPrice(10016, true).value_or(0), 100);
  EXPECT_EQ(orderbook->sizeAtPrice(10020, false).value_or(0), 100);
  EXPECT_EQ(orderbook->sizeAtPrice(10022, false).value_or(0), 100);

  // Verify spread
  EXPECT_EQ(orderbook->getBestBidPrice().value_or(0), 10018);
  EXPECT_EQ(orderbook->getBestAskPrice().value_or(0), 10020);

  // Now enter some locking orders, test book status after each one

  // Only touches inside level
  orderbook->processEvent(createEvent(4.5, 1, 0, 40UL, static_cast<long>(10020), 'B'));
  auto book = orderbook->getBook();
  EXPECT_EQ(book.asks[0].price_, 10020);
  EXPECT_EQ(book.asks[0].size_, 60);

  // Only touches inside level
  orderbook->processEvent(createEvent(4.6, 1, 0, 55UL, static_cast<long>(10020), 'B'));
  book = orderbook->getBook();
  EXPECT_EQ(book.asks[0].price_, 10020);
  EXPECT_EQ(book.asks[0].size_, 5);

  // Touches 2 levels
  orderbook->processEvent(createEvent(4.7, 1, 0, 25UL, static_cast<long>(10022), 'B'));
  book = orderbook->getBook();
  EXPECT_EQ(book.asks[0].price_, 10022);
  EXPECT_EQ(book.asks[0].size_, 80);

  // Touches 1 level
  orderbook->processEvent(createEvent(4.8, 1, 0, 90, static_cast<long>(10018), 'S'));
  book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].price_, 10018);
  EXPECT_EQ(book.bids[0].size_, 10);

  // Touches 2 levels
  orderbook->processEvent(createEvent(4.9, 1, 0, 40, static_cast<long>(10016), 'S'));
  book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].price_, 10016);
  EXPECT_EQ(book.bids[0].size_, 70);

  // Touches 3 level
  orderbook->processEvent(createEvent(5.0, 1, 0, 196, static_cast<long>(10012), 'S'));
  book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].price_, 10012);
  EXPECT_EQ(book.bids[0].size_, 74);
}

TEST_F(OrderBookTest, InterleavedOrdersManyCrossedBook2) {
  // Initial batch of orders with varying sizes at different price levels
  const int num_levels =
      8;  // This represents the number of levels we'll add, not the book display limit
  const std::array<unsigned long, 8> sizes = {150, 200, 100, 300, 250, 175, 225, 125};

  // Build initial bid book with varying sizes
  for (int i = 0; i < num_levels; i++) {
    orderbook->processEvent(
        createEvent(1.0 + i * 0.1, 1, 2001 + i, sizes[i], static_cast<long>(10000 + i * 3), 'B'));
  }

  // Build initial ask book with varying sizes, slightly offset prices
  for (int i = 0; i < num_levels; i++) {
    orderbook->processEvent(createEvent(2.0 + i * 0.1, 1, 3001 + i, sizes[num_levels - 1 - i],
                                        static_cast<long>(10024 + i * 3), 'S'));
  }

  // Verify initial book state - focus on best levels
  auto book = orderbook->getBook();

  // Verify best bid/ask
  EXPECT_EQ(book.bids[0].price_, 10021);  // Best bid should be at highest price
  EXPECT_EQ(book.bids[0].size_, 125);
  EXPECT_EQ(book.asks[0].price_, 10024);  // Best ask should be at lowest price
  EXPECT_EQ(book.asks[0].size_, 125);

  // Test scenario 1: Large aggressive buy order that crosses multiple levels
  orderbook->processEvent(createEvent(3.0, 1, 0, 400, static_cast<long>(10030), 'B'));
  book = orderbook->getBook();
  EXPECT_EQ(book.asks[0].price_, 10030);
  EXPECT_EQ(book.asks[0].size_, 125);  // Original 175 - 50 executed

  // Test scenario 2: Series of small orders that gradually cross the book
  for (int i = 0; i < 3; i++) {
    orderbook->processEvent(
        createEvent(4.0 + i * 0.1, 1, 4001 + i, 50, static_cast<long>(10027 + i * 3), 'B'));
  }
  book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].price_, 10027);
  EXPECT_EQ(book.bids[0].size_, 50);
  EXPECT_EQ(book.asks[0].price_, 10030);
  EXPECT_EQ(book.asks[0].size_, 25);

  // Test scenario 3: Alternating buys and sells that create crossed conditions
  orderbook->processEvent(createEvent(5.0, 1, 5001, 200, static_cast<long>(10036), 'B'));
  orderbook->processEvent(createEvent(5.1, 1, 5002, 150, static_cast<long>(10018), 'S'));
  orderbook->processEvent(createEvent(5.2, 1, 5003, 175, static_cast<long>(10033), 'B'));
  orderbook->processEvent(createEvent(5.3, 1, 5004, 125, static_cast<long>(10021), 'S'));

  book = orderbook->getBook();

  // Verify state after complex crossing
  EXPECT_EQ(book.bids[0].price_, 10018);
  EXPECT_EQ(book.bids[0].size_, 225);  // Remaining after crosses
  EXPECT_EQ(book.asks[0].price_, 10036);
  EXPECT_EQ(book.asks[0].size_, 300);  // Remaining after crosses

  // Test scenario 4: Large market sweep that crosses multiple levels
  orderbook->processEvent(createEvent(6.0, 1, 0, 500, static_cast<long>(10036), 'B'));
  book = orderbook->getBook();

  // Verify state after market sweep - focus on best ask properties
  EXPECT_EQ(book.asks[0].price_, 10039);  // Best ask should have moved up after sweep
  EXPECT_EQ(orderbook->getBestAskPrice().value_or(0),
            10039);  // Verify through public interface as well
}

// Test 1: Empty book returns nullopt for BBO
TEST_F(OrderBookTest, EmptyBookReturnsNulloptBBO) {
  EXPECT_FALSE(orderbook->getBestBidPrice().has_value());
  EXPECT_FALSE(orderbook->getBestAskPrice().has_value());
  EXPECT_FALSE(orderbook->getBestBidSize().has_value());
  EXPECT_FALSE(orderbook->getBestAskSize().has_value());
}

// Test 2: Single ask order
TEST_F(OrderBookTest, SingleAskOrder) {
  auto event = createEvent(1.0, 1, 2001, 200, 10100, 'S');
  orderbook->processEvent(event);

  auto book = orderbook->getBook();
  ASSERT_EQ(book.asks.size(), 1);
  EXPECT_EQ(book.asks[0].price_, 10100);
  EXPECT_EQ(book.asks[0].size_, 200);
}

// Test 3: Delete order removes it from book
TEST_F(OrderBookTest, OrderDeletion) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 3, 1001, 0, 0, 'B'));  // Delete

  auto book = orderbook->getBook();
  EXPECT_TRUE(book.bids.empty());
}

// Test 4: Multiple asks at different prices
TEST_F(OrderBookTest, MultipleAskLevels) {
  orderbook->processEvent(createEvent(1.0, 1, 2001, 100, 10200, 'S'));
  orderbook->processEvent(createEvent(1.1, 1, 2002, 50, 10100, 'S'));
  orderbook->processEvent(createEvent(1.2, 1, 2003, 75, 10300, 'S'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.asks.size(), 3);
  EXPECT_EQ(book.asks[0].price_, 10100);  // Best ask first
  EXPECT_EQ(book.asks[1].price_, 10200);
  EXPECT_EQ(book.asks[2].price_, 10300);
}

// Test 5: Partial execution of bid order
TEST_F(OrderBookTest, PartialBidExecution) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 4, 1001, 40, 10000, 'B'));  // Execute 40

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].size_, 60);
}

// Test 6: Full execution removes order
TEST_F(OrderBookTest, FullExecutionRemovesOrder) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 4, 1001, 100, 10000, 'B'));  // Execute all

  auto book = orderbook->getBook();
  EXPECT_TRUE(book.bids.empty());
}

// Test 7: Ask order execution
TEST_F(OrderBookTest, AskOrderExecution) {
  orderbook->processEvent(createEvent(1.0, 1, 2001, 150, 10100, 'S'));
  orderbook->processEvent(createEvent(1.1, 4, 2001, 50, 10100, 'S'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.asks.size(), 1);
  EXPECT_EQ(book.asks[0].size_, 100);
}

// Test 8: Update increases order size (via delete + reinsert)
TEST_F(OrderBookTest, UpdateIncreasesSize) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 3, 1001, 0, 0, 'B'));  // Delete
  orderbook->processEvent(createEvent(1.2, 1, 1001, 250, 10000, 'B'));  // Reinsert

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 250);
}

// Test 9: Update decreases order size (via delete + reinsert)
TEST_F(OrderBookTest, UpdateDecreasesSize) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 3, 1001, 0, 0, 'B'));  // Delete
  orderbook->processEvent(createEvent(1.2, 1, 1001, 50, 10000, 'B'));  // Reinsert with smaller size

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 50);
}

// Test 10: Best bid price tracking
TEST_F(OrderBookTest, BestBidPriceTracking) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  EXPECT_EQ(orderbook->getBestBidPrice().value(), 10000);

  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 10050, 'B'));
  EXPECT_EQ(orderbook->getBestBidPrice().value(), 10050);

  orderbook->processEvent(createEvent(1.2, 3, 1002, 0, 0, 'B'));  // Delete best
  EXPECT_EQ(orderbook->getBestBidPrice().value(), 10000);
}

// Test 11: Best ask price tracking
TEST_F(OrderBookTest, BestAskPriceTracking) {
  orderbook->processEvent(createEvent(1.0, 1, 2001, 100, 10200, 'S'));
  EXPECT_EQ(orderbook->getBestAskPrice().value(), 10200);

  orderbook->processEvent(createEvent(1.1, 1, 2002, 50, 10150, 'S'));
  EXPECT_EQ(orderbook->getBestAskPrice().value(), 10150);

  orderbook->processEvent(createEvent(1.2, 3, 2002, 0, 0, 'S'));
  EXPECT_EQ(orderbook->getBestAskPrice().value(), 10200);
}

// Test 12: Multiple orders at same price aggregated
TEST_F(OrderBookTest, AggregateOrdersAtSamePrice) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 10000, 'B'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].size_, 150);
}

// Test 13: Best bid/ask with no orders
TEST_F(OrderBookTest, NoBestPriceWhenEmpty) {
  EXPECT_FALSE(orderbook->getBestBidPrice().has_value());
  EXPECT_FALSE(orderbook->getBestAskPrice().has_value());
}

// Test 14: Cancel all orders at a price
TEST_F(OrderBookTest, CancelAllOrdersAtPrice) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 10000, 'B'));
  orderbook->processEvent(createEvent(1.2, 2, 1001, 0, 0, 'B'));
  orderbook->processEvent(createEvent(1.3, 2, 1002, 0, 0, 'B'));

  auto book = orderbook->getBook();
  EXPECT_TRUE(book.bids.empty());
}

// Test 15: Spread calculation
TEST_F(OrderBookTest, SpreadCalculation) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 2001, 100, 10050, 'S'));

  auto bidPrice = orderbook->getBestBidPrice().value();
  auto askPrice = orderbook->getBestAskPrice().value();
  EXPECT_EQ(askPrice - bidPrice, 50);
}

// Test 16: Tight spread
TEST_F(OrderBookTest, TightSpread) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 2001, 100, 10001, 'S'));

  auto bidPrice = orderbook->getBestBidPrice();
  auto askPrice = orderbook->getBestAskPrice();
  ASSERT_TRUE(bidPrice.has_value());
  ASSERT_TRUE(askPrice.has_value());
  EXPECT_EQ(*askPrice - *bidPrice, 1);
}

// Test 17: Deep book with many levels
TEST_F(OrderBookTest, DeepBook) {
  for (int i = 0; i < 20; i++) {
    orderbook->processEvent(createEvent(1.0 + i * 0.1, 1, 1001 + i, 100, 10000 - i * 10, 'B'));
    orderbook->processEvent(createEvent(1.0 + i * 0.1, 1, 2001 + i, 100, 10100 + i * 10, 'S'));
  }

  auto book = orderbook->getBook();
  EXPECT_GE(book.bids.size(), 5);  // At least N levels
  EXPECT_GE(book.asks.size(), 5);
}

// Test 18: Order execution at multiple price levels
TEST_F(OrderBookTest, MultiLevelExecution) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 9990, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 1003, 75, 9980, 'B'));

  // Execute orders across multiple levels
  orderbook->processEvent(createEvent(1.3, 4, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.4, 4, 1002, 50, 9990, 'B'));

  auto book = orderbook->getBook();
  ASSERT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].price_, 9980);
}

// Test 19: Alternating bid and ask insertions
TEST_F(OrderBookTest, AlternatingInsertions) {
  for (int i = 0; i < 10; i++) {
    orderbook->processEvent(createEvent(1.0 + i * 0.1, 1, 1001 + i, 100, 10000 - i * 5, 'B'));
    orderbook->processEvent(createEvent(1.05 + i * 0.1, 1, 2001 + i, 100, 10100 + i * 5, 'S'));
  }

  auto book = orderbook->getBook();
  EXPECT_FALSE(book.bids.empty());
  EXPECT_FALSE(book.asks.empty());
}

// Test 20: Large order size
TEST_F(OrderBookTest, LargeOrderSize) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 1000000, 10000, 'B'));

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 1000000);
}

// Test 21: Very high price
TEST_F(OrderBookTest, VeryHighPrice) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 999999, 'B'));

  EXPECT_EQ(orderbook->getBestBidPrice().value(), 999999);
}

// Test 22: Update to same size (no-op)
TEST_F(OrderBookTest, UpdateToSameSize) {
  // Delete and reinsert with same size (no-op in terms of final state)
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 3, 1001, 0, 0, 'B'));  // Delete
  orderbook->processEvent(createEvent(1.2, 1, 1001, 100, 10000, 'B'));  // Reinsert same size

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 100);
}

// Test 23: Sequential order IDs
TEST_F(OrderBookTest, SequentialOrderIDs) {
  for (unsigned long i = 1; i <= 10; i++) {
    orderbook->processEvent(createEvent(1.0 + i * 0.1, 1, i, 100, 10000, 'B'));
  }

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 1000);  // All at same price
}

// Test 24: Cancel non-existent order (should not crash)
TEST_F(OrderBookTest, CancelNonExistentOrder) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 2, 9999, 0, 0, 'B'));  // Non-existent

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 100);  // Original order unaffected
}

// Test 25: Execute more than available (should only execute available)
TEST_F(OrderBookTest, ExecuteMoreThanAvailable) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 4, 1001, 150, 10000, 'B'));

  auto book = orderbook->getBook();
  EXPECT_TRUE(book.bids.empty());  // All executed
}

// Test 26: getBestSize returns size of first order
TEST_F(OrderBookTest, GetBestSizeReturnsCorrectValue) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 50, 10000, 'B'));

  EXPECT_EQ(orderbook->getBestBidSize().value(), 100);  // First order's size
}

// Test 27: Multiple updates to same order
TEST_F(OrderBookTest, MultipleUpdatesToSameOrder) {
  // Multiple modifications via delete + reinsert pattern
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));

  // First modification to 150
  orderbook->processEvent(createEvent(1.1, 3, 1001, 0, 0, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 1001, 150, 10000, 'B'));

  // Second modification to 200
  orderbook->processEvent(createEvent(1.3, 3, 1001, 0, 0, 'B'));
  orderbook->processEvent(createEvent(1.4, 1, 1001, 200, 10000, 'B'));

  // Third modification to 75
  orderbook->processEvent(createEvent(1.5, 3, 1001, 0, 0, 'B'));
  orderbook->processEvent(createEvent(1.6, 1, 1001, 75, 10000, 'B'));

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 75);
}

// Test 28: Bid and ask sides independent
TEST_F(OrderBookTest, BidAskIndependence) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 2001, 200, 10100, 'S'));
  orderbook->processEvent(createEvent(1.2, 3, 1001, 0, 0, 'B'));

  auto book = orderbook->getBook();
  EXPECT_TRUE(book.bids.empty());
  EXPECT_EQ(book.asks.size(), 1);
  EXPECT_EQ(book.asks[0].size_, 200);
}

// Test 29: Price-time priority with executions
TEST_F(OrderBookTest, PriceTimePriorityWithExecutions) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 1003, 100, 10000, 'B'));

  // Execute first order completely
  orderbook->processEvent(createEvent(1.3, 4, 1001, 100, 10000, 'B'));

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 200);  // Two orders remain
}

// Test 30: GetBook returns sorted levels
TEST_F(OrderBookTest, GetBookReturnsSortedLevels) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 1002, 100, 10050, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 1003, 100, 9950, 'B'));

  auto book = orderbook->getBook();
  ASSERT_GE(book.bids.size(), 3);
  EXPECT_GE(book.bids[0].price_, book.bids[1].price_);
  EXPECT_GE(book.bids[1].price_, book.bids[2].price_);
}

// Test 31: Complex sequence of operations
TEST_F(OrderBookTest, ComplexOperationSequence) {
  // Insert orders
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 1, 2001, 100, 10100, 'S'));

  // Modify bid 1001: delete and reinsert with size 150
  orderbook->processEvent(createEvent(1.2, 3, 1001, 0, 0, 'B'));
  orderbook->processEvent(createEvent(1.3, 1, 1001, 150, 10000, 'B'));

  // Execute partial against bid 1001
  orderbook->processEvent(createEvent(1.4, 4, 1001, 50, 10000, 'B'));

  // Delete ask 2001
  orderbook->processEvent(createEvent(1.5, 3, 2001, 0, 0, 'S'));

  // Insert new bid
  orderbook->processEvent(createEvent(1.6, 1, 1002, 75, 10000, 'B'));

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 175);  // 100 remaining (150-50) + 75 new
  EXPECT_TRUE(book.asks.empty());
}

// Test 32: Reject duplicate order ID on insert
TEST_F(OrderBookTest, RejectDuplicateOrderIdOnInsert) {
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Try to insert same order ID again
  auto result2 = orderbook->processEvent(createEvent(1.1, 1, 1001, 50, 10050, 'B'));
  EXPECT_FALSE(result2.first.acked_);
  EXPECT_EQ(result2.first.reasonRejected_, "Duplicate order ID");

  // Book should only have first order
  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].price_, 10000);
}

// Test 33: Allow cancel/delete on existing order ID
TEST_F(OrderBookTest, AllowCancelOnExistingOrderId) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));

  // Cancel should work
  auto result = orderbook->processEvent(createEvent(1.1, 2, 1001, 0, 0, 'B'));
  EXPECT_TRUE(result.first.acked_);

  auto book = orderbook->getBook();
  EXPECT_TRUE(book.bids.empty());
}

// Test 34: Allow update on existing order ID
TEST_F(OrderBookTest, AllowUpdateOnExistingOrderId) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));

  // Delete and reinsert with same ID should work
  auto result1 = orderbook->processEvent(createEvent(1.1, 3, 1001, 0, 0, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  auto result2 = orderbook->processEvent(createEvent(1.2, 1, 1001, 150, 10000, 'B'));
  EXPECT_TRUE(result2.first.acked_);

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 150);
}

// Test 35: Reuse order ID after deletion
TEST_F(OrderBookTest, ReuseOrderIdAfterDeletion) {
  orderbook->processEvent(createEvent(1.0, 1, 1001, 100, 10000, 'B'));
  orderbook->processEvent(createEvent(1.1, 3, 1001, 0, 0, 'B'));  // Delete

  // Should be able to reuse order ID after deletion
  auto result = orderbook->processEvent(createEvent(1.2, 1, 1001, 75, 10050, 'B'));
  EXPECT_TRUE(result.first.acked_);

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].price_, 10050);
  EXPECT_EQ(book.bids[0].size_, 75);
}

// Test 36: Reject duplicate order ID across bid and ask
TEST_F(OrderBookTest, RejectDuplicateOrderIdAcrossSides) {
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 5001, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Try to insert same order ID on ask side
  auto result2 = orderbook->processEvent(createEvent(1.1, 1, 5001, 50, 10100, 'S'));
  EXPECT_FALSE(result2.first.acked_);
  EXPECT_EQ(result2.first.reasonRejected_, "Duplicate order ID");

  // Only bid should be in book
  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids.size(), 1);
  EXPECT_TRUE(book.asks.empty());
}

// Test 37: Multiple duplicate attempts rejected
TEST_F(OrderBookTest, RejectMultipleDuplicateAttempts) {
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 3001, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Try multiple duplicates
  auto result2 = orderbook->processEvent(createEvent(1.1, 1, 3001, 150, 10050, 'B'));
  EXPECT_FALSE(result2.first.acked_);

  auto result3 = orderbook->processEvent(createEvent(1.2, 1, 3001, 200, 10100, 'S'));
  EXPECT_FALSE(result3.first.acked_);

  // Only first order in book
  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].price_, 10000);
  EXPECT_EQ(book.bids[0].size_, 100);
}

// Test 38: Order ID 0 can be reused (anonymous orders)
TEST_F(OrderBookTest, AllowReuseOfOrderIdZero) {
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 0, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  auto result2 = orderbook->processEvent(createEvent(1.1, 1, 0, 50, 10050, 'B'));
  EXPECT_TRUE(result2.first.acked_);

  auto result3 = orderbook->processEvent(createEvent(1.2, 1, 0, 75, 10100, 'S'));
  EXPECT_TRUE(result3.first.acked_);

  // All orders should be accepted
  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids.size(), 2);
  EXPECT_EQ(book.asks.size(), 1);
}

// Test 39: Execute doesn't check for duplicates
TEST_F(OrderBookTest, ExecuteDoesNotCheckDuplicates) {
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 4001, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Execute against the same order ID multiple times should work
  auto result2 = orderbook->processEvent(createEvent(1.1, 4, 4001, 30, 10000, 'B'));
  EXPECT_TRUE(result2.first.acked_);

  auto result3 = orderbook->processEvent(createEvent(1.2, 4, 4001, 40, 10000, 'B'));
  EXPECT_TRUE(result3.first.acked_);

  // Should have partial remaining
  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].size_, 30);
}

// Test 40: Delete removes order from tracking
TEST_F(OrderBookTest, DeleteRemovesFromTracking) {
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 6001, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Delete the order
  auto result2 = orderbook->processEvent(createEvent(1.1, 3, 6001, 0, 0, 'B'));
  EXPECT_TRUE(result2.first.acked_);

  // Should be able to reuse immediately
  auto result3 = orderbook->processEvent(createEvent(1.2, 1, 6001, 150, 10100, 'S'));
  EXPECT_TRUE(result3.first.acked_);

  auto book = orderbook->getBook();
  EXPECT_EQ(book.asks.size(), 1);
  EXPECT_EQ(book.asks[0].price_, 10100);
  EXPECT_EQ(book.asks[0].size_, 150);
}

// Test 41: Cancel removes order from tracking
TEST_F(OrderBookTest, CancelRemovesFromTracking) {
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 7001, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Cancel the order
  auto result2 = orderbook->processEvent(createEvent(1.1, 2, 7001, 0, 0, 'B'));
  EXPECT_TRUE(result2.first.acked_);

  // Should be able to reuse immediately
  auto result3 = orderbook->processEvent(createEvent(1.2, 1, 7001, 150, 10100, 'S'));
  EXPECT_TRUE(result3.first.acked_);

  auto book = orderbook->getBook();
  EXPECT_EQ(book.asks.size(), 1);
  EXPECT_EQ(book.asks[0].size_, 150);
}

// Test 42: Update on existing order works
TEST_F(OrderBookTest, UpdateDoesNotCheckDuplicates) {
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 8001, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Delete and reinsert should work (no duplicate check after delete)
  auto result2 = orderbook->processEvent(createEvent(1.1, 3, 8001, 0, 0, 'B'));
  EXPECT_TRUE(result2.first.acked_);

  auto result3 = orderbook->processEvent(createEvent(1.2, 1, 8001, 200, 10000, 'B'));
  EXPECT_TRUE(result3.first.acked_);

  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids[0].size_, 200);
}

// Test 43: Reject duplicate after multiple operations
TEST_F(OrderBookTest, RejectDuplicateAfterComplexSequence) {
  // Insert order 9001
  auto result1 = orderbook->processEvent(createEvent(1.0, 1, 9001, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Modify it: delete and reinsert with new size
  orderbook->processEvent(createEvent(1.1, 3, 9001, 0, 0, 'B'));
  orderbook->processEvent(createEvent(1.2, 1, 9001, 150, 10000, 'B'));

  // Execute partial against it
  orderbook->processEvent(createEvent(1.3, 4, 9001, 50, 10000, 'B'));

  // Try to insert duplicate order 9001 (should be rejected - order still active)
  auto result2 = orderbook->processEvent(createEvent(1.4, 1, 9001, 75, 10050, 'B'));
  EXPECT_FALSE(result2.first.acked_);
  EXPECT_EQ(result2.first.reasonRejected_, "Duplicate order ID");

  // Original order still exists with reduced size
  auto book = orderbook->getBook();
  EXPECT_EQ(book.bids.size(), 1);
  EXPECT_EQ(book.bids[0].size_, 100);  // 150 - 50 executed = 100
}

// Test 44: Large order IDs work correctly
TEST_F(OrderBookTest, LargeOrderIdsWork) {
  unsigned long largeId = 999999999UL;

  auto result1 = orderbook->processEvent(createEvent(1.0, 1, largeId, 100, 10000, 'B'));
  EXPECT_TRUE(result1.first.acked_);

  // Duplicate should be rejected
  auto result2 = orderbook->processEvent(createEvent(1.1, 1, largeId, 50, 10050, 'B'));
  EXPECT_FALSE(result2.first.acked_);

  // Delete and reuse
  orderbook->processEvent(createEvent(1.2, 3, largeId, 0, 0, 'B'));
  auto result3 = orderbook->processEvent(createEvent(1.3, 1, largeId, 75, 10100, 'S'));
  EXPECT_TRUE(result3.first.acked_);
}

// LOBSTER validation tests - validate against reference orderbook file
class LOBSTERValidationTest : public ::testing::Test {
 protected:
  static constexpr int NUM_LEVELS = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, NUM_LEVELS>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, NUM_LEVELS>;
  using OrderBookType = OrderBook<BidContainer, AskContainer>;

  void SetUp() override { orderbook = std::make_unique<OrderBookType>(); }

  std::unique_ptr<OrderBookType> orderbook;
};

// Test 45: Validate first 100 events against AMZN LOBSTER reference
// NOTE: This test is currently disabled because LOBSTER orderbook files include
// a pre-existing book state before the first message. To properly validate, we would
// need to either: (1) reconstruct the initial state, or (2) start validation from a
// later point after the book has been fully rebuilt from visible messages.
TEST_F(LOBSTERValidationTest, DISABLED_ValidateAMZN_First100Events) {
  const std::string messageFile = "AMZN_2012-06-21_34200000_57600000_message_1.csv";
  const std::string orderbookFile = "AMZN_2012-06-21_34200000_57600000_orderbook_1.csv";

  // Check if files exist
  std::ifstream msgCheck(messageFile);
  if (!msgCheck.good()) {
    std::cout << "Skipping test: AMZN message file not found: " << messageFile << std::endl;
    return;
  }
  std::ifstream obCheck(orderbookFile);
  if (!obCheck.good()) {
    std::cout << "Skipping test: AMZN orderbook file not found: " << orderbookFile << std::endl;
    return;
  }

  // Read expected orderbook states
  auto expectedStates = OrderBookValidator::readLOBSTERBookFile(orderbookFile);
  ASSERT_FALSE(expectedStates.empty()) << "Failed to read orderbook file";

  // Process events and validate
  EventStream eventstream(messageFile);
  int eventCount = 0;
  int errorCount = 0;
  std::string errorMsg;

  for (const auto& event : eventstream) {
    orderbook->processEvent(event);

    // Validate against expected state (eventCount is 0-indexed)
    if (eventCount < static_cast<int>(expectedStates.size())) {
      bool valid = OrderBookValidator::validateBookState(*orderbook, expectedStates[eventCount],
                                                          errorCount, errorMsg);
      if (!valid) {
        FAIL() << "Book state mismatch after event " << eventCount << ": " << errorMsg;
      }
    }

    eventCount++;
    if (eventCount >= 100) break;
  }

  EXPECT_EQ(errorCount, 0) << "Total validation errors: " << errorCount;
  EXPECT_GE(eventCount, 100) << "Not enough events in file";
}

// Test 46: Validate first 1000 events against AMZN LOBSTER reference
// NOTE: Disabled - same reason as above (pre-existing book state)
TEST_F(LOBSTERValidationTest, DISABLED_ValidateAMZN_First1000Events) {
  const std::string messageFile = "AMZN_2012-06-21_34200000_57600000_message_1.csv";
  const std::string orderbookFile = "AMZN_2012-06-21_34200000_57600000_orderbook_1.csv";

  // Check if files exist
  std::ifstream msgCheck(messageFile);
  if (!msgCheck.good()) {
    std::cout << "Skipping test: AMZN message file not found: " << messageFile << std::endl;
    return;
  }
  std::ifstream obCheck(orderbookFile);
  if (!obCheck.good()) {
    std::cout << "Skipping test: AMZN orderbook file not found: " << orderbookFile << std::endl;
    return;
  }

  // Read expected orderbook states
  auto expectedStates = OrderBookValidator::readLOBSTERBookFile(orderbookFile);
  ASSERT_FALSE(expectedStates.empty()) << "Failed to read orderbook file";

  // Process events and validate
  EventStream eventstream(messageFile);
  int eventCount = 0;
  int errorCount = 0;
  std::string lastError;

  for (const auto& event : eventstream) {
    orderbook->processEvent(event);

    // Validate against expected state
    if (eventCount < static_cast<int>(expectedStates.size())) {
      std::string errorMsg;
      bool valid = OrderBookValidator::validateBookState(*orderbook, expectedStates[eventCount],
                                                          errorCount, errorMsg);
      if (!valid) {
        lastError = "Event " + std::to_string(eventCount) + ": " + errorMsg;
        // Don't fail immediately, collect all errors
      }
    }

    eventCount++;
    if (eventCount >= 1000) break;
  }

  EXPECT_EQ(errorCount, 0) << "Total validation errors: " << errorCount
                            << "\nLast error: " << lastError;
  EXPECT_GE(eventCount, 1000) << "Not enough events in file";
}

// Test 47: Test hidden order execution (type 5)
TEST_F(LOBSTERValidationTest, HiddenOrderExecution) {
  // Add visible orders to the book
  Message::eventLOBSTER bid1{1, 100.0, 1, 1001, 100, 2238100, 'B'};
  Message::eventLOBSTER ask1{2, 100.1, 1, 1002, 100, 2239500, 'S'};

  orderbook->processEvent(bid1);
  orderbook->processEvent(ask1);

  auto bookBefore = orderbook->getBook();
  ASSERT_EQ(bookBefore.bids.size(), 1);
  ASSERT_EQ(bookBefore.asks.size(), 1);

  // Execute hidden order (type 5) - should not change visible book
  Message::eventLOBSTER hiddenExec{3, 100.2, 5, 0, 100, 2238400, 'S'};
  auto result = orderbook->processEvent(hiddenExec);

  EXPECT_TRUE(result.first.acked_);
  EXPECT_TRUE(result.second.has_value());
  EXPECT_EQ(result.second->size(), 1);  // Should generate one trade

  // Book should be unchanged
  auto bookAfter = orderbook->getBook();
  EXPECT_EQ(bookAfter.bids.size(), 1);
  EXPECT_EQ(bookAfter.asks.size(), 1);
  EXPECT_EQ(bookAfter.bids[0].price_, 2238100);
  EXPECT_EQ(bookAfter.bids[0].size_, 100);
  EXPECT_EQ(bookAfter.asks[0].price_, 2239500);
  EXPECT_EQ(bookAfter.asks[0].size_, 100);
}

// Test 48: Test cross trade (type 6)
TEST_F(LOBSTERValidationTest, CrossTrade) {
  // Add visible orders to the book
  Message::eventLOBSTER bid1{1, 100.0, 1, 1001, 100, 2238100, 'B'};
  Message::eventLOBSTER ask1{2, 100.1, 1, 1002, 100, 2239500, 'S'};

  orderbook->processEvent(bid1);
  orderbook->processEvent(ask1);

  auto bookBefore = orderbook->getBook();
  ASSERT_EQ(bookBefore.bids.size(), 1);
  ASSERT_EQ(bookBefore.asks.size(), 1);

  // Cross trade (type 6) - auction trade outside continuous book
  Message::eventLOBSTER crossTrade{3, 100.2, 6, 0, 50, 2238500, 'B'};
  auto result = orderbook->processEvent(crossTrade);

  EXPECT_TRUE(result.first.acked_);
  EXPECT_TRUE(result.second.has_value());
  EXPECT_EQ(result.second->size(), 1);  // Should generate one trade

  // Book should be unchanged
  auto bookAfter = orderbook->getBook();
  EXPECT_EQ(bookAfter.bids.size(), 1);
  EXPECT_EQ(bookAfter.asks.size(), 1);
  EXPECT_EQ(bookAfter.bids[0].size_, 100);
  EXPECT_EQ(bookAfter.asks[0].size_, 100);
}

// Test 49: Test trading halt (type 7)
TEST_F(LOBSTERValidationTest, TradingHalt) {
  // Add visible orders to the book
  Message::eventLOBSTER bid1{1, 100.0, 1, 1001, 100, 2238100, 'B'};
  orderbook->processEvent(bid1);

  auto bookBefore = orderbook->getBook();
  ASSERT_EQ(bookBefore.bids.size(), 1);

  // Trading halt (type 7)
  Message::eventLOBSTER halt{2, 100.1, 7, 0, 0, 0, 'B'};
  auto result = orderbook->processEvent(halt);

  EXPECT_TRUE(result.first.acked_);
  EXPECT_FALSE(result.second.has_value());  // No trades

  // Book should be unchanged
  auto bookAfter = orderbook->getBook();
  EXPECT_EQ(bookAfter.bids.size(), 1);
  EXPECT_EQ(bookAfter.bids[0].size_, 100);
}

// Test for partial fill scenario: buy order larger than ask
TEST_F(OrderBookTest, PartialFillBuyLargerThanAsk) {
  // Insert 50 shares sell at 57950000
  auto ask = createEvent(1.0, 1, 1000, 50, 57950000, 'S');
  orderbook->processEvent(ask);

  auto book1 = orderbook->getBook();
  ASSERT_EQ(book1.asks.size(), 1);
  EXPECT_EQ(book1.asks[0].size_, 50);
  EXPECT_EQ(book1.asks[0].price_, 57950000);
  EXPECT_TRUE(book1.bids.empty());

  // Insert 200 shares buy at 57950000 (should cross)
  auto buy = createEvent(2.0, 1, 1001, 200, 57950000, 'B');
  auto result = orderbook->processEvent(buy);

  // Should have trades
  EXPECT_TRUE(result.second.has_value());
  if (result.second.has_value()) {
    // Should have executed 50 shares (2 trades in pair)
    EXPECT_EQ(result.second->size(), 2);
  }

  // Check final book state
  auto book2 = orderbook->getBook();

  // Ask side should be empty (50 shares consumed)
  EXPECT_TRUE(book2.asks.empty()) << "Ask side should be empty after execution";

  // Bid side should have 150 shares remaining
  EXPECT_EQ(book2.bids.size(), 1) << "Bid side should have 1 level";
  if (!book2.bids.empty()) {
    EXPECT_EQ(book2.bids[0].size_, 150) << "Bid should have 150 shares (200 - 50 executed)";
    EXPECT_EQ(book2.bids[0].price_, 57950000) << "Bid should be at price 57950000";
  }
}

// Test for partial fill scenario: sell order larger than bid
TEST_F(OrderBookTest, PartialFillSellLargerThanBid) {
  // Insert 75 shares buy at 58000000
  auto bid = createEvent(1.0, 1, 2000, 75, 58000000, 'B');
  orderbook->processEvent(bid);

  auto book1 = orderbook->getBook();
  ASSERT_EQ(book1.bids.size(), 1);
  EXPECT_EQ(book1.bids[0].size_, 75);
  EXPECT_TRUE(book1.asks.empty());

  // Insert 250 shares sell at 58000000 (should cross)
  auto sell = createEvent(2.0, 1, 2001, 250, 58000000, 'S');
  auto result = orderbook->processEvent(sell);

  // Should have trades
  EXPECT_TRUE(result.second.has_value());
  if (result.second.has_value()) {
    // Should have executed 75 shares
    EXPECT_EQ(result.second->size(), 2);
  }

  // Check final book state
  auto book2 = orderbook->getBook();

  // Bid side should be empty (75 shares consumed)
  EXPECT_TRUE(book2.bids.empty()) << "Bid side should be empty after execution";

  // Ask side should have 175 shares remaining
  EXPECT_EQ(book2.asks.size(), 1) << "Ask side should have 1 level";
  if (!book2.asks.empty()) {
    EXPECT_EQ(book2.asks[0].size_, 175) << "Ask should have 175 shares (250 - 75 executed)";
    EXPECT_EQ(book2.asks[0].price_, 58000000) << "Ask should be at price 58000000";
  }
}

auto main(int argc, char** argv) -> int {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
