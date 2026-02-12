#include <gtest/gtest.h>

#include "exchange_feeds.hpp"
#include "live_order.hpp"
#include "order_generator.hpp"
#include "utils.hpp"

using namespace Exchange;

// ============================================================================
// Tests for parseLiveOrder
// ============================================================================

class ParseLiveOrderTest : public ::testing::Test {};

TEST_F(ParseLiveOrderTest, ParseLimitBuy) {
  auto order = parseLiveOrder("limit,100,50000000,B,trader1");
  EXPECT_EQ(order.orderType, "limit");
  EXPECT_EQ(order.size, 100UL);
  EXPECT_EQ(order.price, 50000000L);
  EXPECT_EQ(order.side, 'B');
  EXPECT_EQ(order.user, "trader1");
}

TEST_F(ParseLiveOrderTest, ParseLimitSell) {
  auto order = parseLiveOrder("limit,50,49500000,S,marketmaker");
  EXPECT_EQ(order.orderType, "limit");
  EXPECT_EQ(order.size, 50UL);
  EXPECT_EQ(order.price, 49500000L);
  EXPECT_EQ(order.side, 'S');
  EXPECT_EQ(order.user, "marketmaker");
}

TEST_F(ParseLiveOrderTest, ParseMarketBuy) {
  auto order = parseLiveOrder("market,75,0,B,aggressive");
  EXPECT_EQ(order.orderType, "market");
  EXPECT_EQ(order.size, 75UL);
  EXPECT_EQ(order.price, 0L);
  EXPECT_EQ(order.side, 'B');
}

TEST_F(ParseLiveOrderTest, ParseMarketSell) {
  auto order = parseLiveOrder("market,25,0,S,trader");
  EXPECT_EQ(order.orderType, "market");
  EXPECT_EQ(order.size, 25UL);
  EXPECT_EQ(order.side, 'S');
}

TEST_F(ParseLiveOrderTest, ParseWithWhitespace) {
  auto order = parseLiveOrder("  limit , 100 , 50000000 , B , trader1  ");
  EXPECT_EQ(order.orderType, "limit");
  EXPECT_EQ(order.size, 100UL);
}

TEST_F(ParseLiveOrderTest, InvalidOrderType) {
  EXPECT_THROW(parseLiveOrder("stop,100,50000000,B,trader1"), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, InvalidSide) {
  EXPECT_THROW(parseLiveOrder("limit,100,50000000,X,trader1"), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, ZeroSize) {
  EXPECT_THROW(parseLiveOrder("limit,0,50000000,B,trader1"), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, LimitZeroPrice) {
  EXPECT_THROW(parseLiveOrder("limit,100,0,B,trader1"), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, LimitNegativePrice) {
  EXPECT_THROW(parseLiveOrder("limit,100,-50000000,B,trader1"), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, MarketZeroPriceOk) {
  EXPECT_NO_THROW(parseLiveOrder("market,100,0,B,trader1"));
}

TEST_F(ParseLiveOrderTest, WrongFieldCount) {
  EXPECT_THROW(parseLiveOrder("limit,100,50000000,B"), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, EmptyString) {
  EXPECT_THROW(parseLiveOrder(""), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, NonNumericSize) {
  EXPECT_THROW(parseLiveOrder("limit,abc,50000000,B,trader1"), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, NonNumericPrice) {
  EXPECT_THROW(parseLiveOrder("limit,100,abc,B,trader1"), std::invalid_argument);
}

TEST_F(ParseLiveOrderTest, ParseWithTTL) {
  auto order = parseLiveOrder("limit,100,50000000,B,trader1,60");
  EXPECT_EQ(order.ttl, 60);
}

TEST_F(ParseLiveOrderTest, DefaultTTL) {
  auto order = parseLiveOrder("limit,100,50000000,B,trader1");
  EXPECT_EQ(order.ttl, 3600);
}

TEST_F(ParseLiveOrderTest, InvalidTTL) {
  EXPECT_THROW(parseLiveOrder("limit,100,50000000,B,trader1,0"), std::invalid_argument);
  EXPECT_THROW(parseLiveOrder("limit,100,50000000,B,trader1,-5"), std::invalid_argument);
}

// ============================================================================
// Tests for parseCancelRequest
// ============================================================================

class ParseCancelRequestTest : public ::testing::Test {};

TEST_F(ParseCancelRequestTest, ParseCancel) {
  auto req = parseCancelRequest("cancel,1000,trader1");
  EXPECT_EQ(req.orderId, 1000UL);
  EXPECT_EQ(req.user, "trader1");
}

TEST_F(ParseCancelRequestTest, ParseCancelWithWhitespace) {
  auto req = parseCancelRequest("  cancel , 1000 , trader1  ");
  EXPECT_EQ(req.orderId, 1000UL);
  EXPECT_EQ(req.user, "trader1");
}

TEST_F(ParseCancelRequestTest, InvalidNotCancel) {
  EXPECT_THROW(parseCancelRequest("limit,100,50000000,B,trader1"), std::invalid_argument);
}

TEST_F(ParseCancelRequestTest, InvalidOrderId) {
  EXPECT_THROW(parseCancelRequest("cancel,abc,trader1"), std::invalid_argument);
}

TEST_F(ParseCancelRequestTest, WrongFieldCount) {
  EXPECT_THROW(parseCancelRequest("cancel,1000"), std::invalid_argument);
}

TEST_F(ParseCancelRequestTest, EmptyString) {
  EXPECT_THROW(parseCancelRequest(""), std::invalid_argument);
}

TEST_F(ParseCancelRequestTest, EmptyUser) {
  EXPECT_THROW(parseCancelRequest("cancel,1000, "), std::invalid_argument);
}

// ============================================================================
// Tests for parseModifyRequest
// ============================================================================

class ParseModifyRequestTest : public ::testing::Test {};

TEST_F(ParseModifyRequestTest, ParseModify) {
  auto req = parseModifyRequest("modify,1000,200,50000000,trader1");
  EXPECT_EQ(req.orderId, 1000UL);
  EXPECT_EQ(req.size, 200UL);
  EXPECT_EQ(req.price, 50000000L);
  EXPECT_EQ(req.user, "trader1");
}

TEST_F(ParseModifyRequestTest, ParseModifyWithWhitespace) {
  auto req = parseModifyRequest("  modify , 1000 , 200 , 50000000 , trader1  ");
  EXPECT_EQ(req.orderId, 1000UL);
  EXPECT_EQ(req.size, 200UL);
}

TEST_F(ParseModifyRequestTest, ParseModifyUppercase) {
  auto req = parseModifyRequest("MODIFY,1000,200,50000000,trader1");
  EXPECT_EQ(req.orderId, 1000UL);
}

TEST_F(ParseModifyRequestTest, InvalidNotModify) {
  EXPECT_THROW(parseModifyRequest("cancel,1000,trader1"), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, InvalidOrderId) {
  EXPECT_THROW(parseModifyRequest("modify,abc,200,50000000,trader1"), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, ZeroSize) {
  EXPECT_THROW(parseModifyRequest("modify,1000,0,50000000,trader1"), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, NegativeSize) {
  EXPECT_THROW(parseModifyRequest("modify,1000,-100,50000000,trader1"), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, ZeroPrice) {
  EXPECT_THROW(parseModifyRequest("modify,1000,200,0,trader1"), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, NegativePrice) {
  EXPECT_THROW(parseModifyRequest("modify,1000,200,-50000000,trader1"), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, WrongFieldCount) {
  EXPECT_THROW(parseModifyRequest("modify,1000,200"), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, EmptyString) {
  EXPECT_THROW(parseModifyRequest(""), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, EmptyUser) {
  EXPECT_THROW(parseModifyRequest("modify,1000,200,50000000, "), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, NonNumericSize) {
  EXPECT_THROW(parseModifyRequest("modify,1000,abc,50000000,trader1"), std::invalid_argument);
}

TEST_F(ParseModifyRequestTest, NonNumericPrice) {
  EXPECT_THROW(parseModifyRequest("modify,1000,200,abc,trader1"), std::invalid_argument);
}

// ============================================================================
// Tests for Utils::parseLobsterLine (production LOBSTER line parser)
// ============================================================================

class ParseLobsterLineTest : public ::testing::Test {};

TEST_F(ParseLobsterLineTest, ParseInsertBid) {
  auto result = Utils::parseLobsterLine("34200.015,1,12345,100,5000000,1");
  EXPECT_EQ(result.eventType_, 1);
  EXPECT_EQ(result.orderId_, 12345UL);
  EXPECT_EQ(result.size_, 100U);
  EXPECT_EQ(result.price_, 5000000L);
  EXPECT_EQ(result.direction_, 'B');
}

TEST_F(ParseLobsterLineTest, ParseInsertAsk) {
  auto result = Utils::parseLobsterLine("34200.015,1,12345,100,5000000,-1");
  EXPECT_EQ(result.direction_, 'S');
}

TEST_F(ParseLobsterLineTest, ParseExecute) {
  auto result = Utils::parseLobsterLine("34200.015,4,12345,50,5000000,1");
  EXPECT_EQ(result.eventType_, 4);
  EXPECT_EQ(result.size_, 50U);
}

TEST_F(ParseLobsterLineTest, ParseCancel) {
  auto result = Utils::parseLobsterLine("34200.015,2,12345,25,5000000,1");
  EXPECT_EQ(result.eventType_, 2);
}

TEST_F(ParseLobsterLineTest, ParseDelete) {
  auto result = Utils::parseLobsterLine("34200.015,3,12345,100,5000000,1");
  EXPECT_EQ(result.eventType_, 3);
}

TEST_F(ParseLobsterLineTest, InvalidFieldCount) {
  EXPECT_THROW(Utils::parseLobsterLine("34200.015,1,12345,100,5000000"), std::invalid_argument);
}

TEST_F(ParseLobsterLineTest, EmptyLine) {
  EXPECT_THROW(Utils::parseLobsterLine(""), std::invalid_argument);
}

TEST_F(ParseLobsterLineTest, SeqNumPassthrough) {
  auto result = Utils::parseLobsterLine("34200.015,1,12345,100,5000000,1", 42);
  EXPECT_EQ(result.seqNum_, 42UL);
}

// ============================================================================
// Tests for OrderHandlerMessage::serialize() (production wire format)
// ============================================================================

class OrderHandlerMessageSerializationTest : public ::testing::Test {};

TEST_F(OrderHandlerMessageSerializationTest, SerializeAck) {
  OrderHandlerMessage msg(OrderHandlerMessageType::ACK, 1000, 100, 50000000);
  EXPECT_EQ(msg.serialize(), "ACK,1000,100,50000000");
}

TEST_F(OrderHandlerMessageSerializationTest, SerializeFill) {
  OrderHandlerMessage msg(OrderHandlerMessageType::FILL, 1001, 50, 49500000);
  EXPECT_EQ(msg.serialize(), "FILL,1001,50,49500000");
}

TEST_F(OrderHandlerMessageSerializationTest, SerializePartialFill) {
  OrderHandlerMessage msg(OrderHandlerMessageType::PARTIAL_FILL, 1002, 25, 49500000, 75);
  EXPECT_EQ(msg.serialize(), "PARTIAL_FILL,1002,25,49500000,75");
}

TEST_F(OrderHandlerMessageSerializationTest, SerializeReject) {
  OrderHandlerMessage msg(OrderHandlerMessageType::REJECT, 0, 0, 0, 0, "No liquidity");
  EXPECT_EQ(msg.serialize(), "REJECT,No liquidity");
}

TEST_F(OrderHandlerMessageSerializationTest, SerializeCancelAck) {
  OrderHandlerMessage msg(OrderHandlerMessageType::CANCEL_ACK, 1000, 100, 50000000);
  EXPECT_EQ(msg.serialize(), "CANCEL_ACK,1000,100,50000000");
}

TEST_F(OrderHandlerMessageSerializationTest, SerializeModifyAck) {
  OrderHandlerMessage msg(OrderHandlerMessageType::MODIFY_ACK, 1000, 200, 50000000, 1001);
  EXPECT_EQ(msg.serialize(), "MODIFY_ACK,1000,200,50000000,1001");
}

TEST_F(OrderHandlerMessageSerializationTest, SerializeExpired) {
  OrderHandlerMessage msg(OrderHandlerMessageType::EXPIRED, 1000, 100);
  EXPECT_EQ(msg.serialize(), "EXPIRED,1000,100");
}

// ============================================================================
// Tests for STPMessage::serialize() (production wire format)
// ============================================================================

class STPMessageSerializationTest : public ::testing::Test {};

TEST_F(STPMessageSerializationTest, SerializeBuy) {
  STPMessage msg(100, 50000000, 'B');
  EXPECT_EQ(msg.serialize(), "TRADE,100,50000000,BUY");
}

TEST_F(STPMessageSerializationTest, SerializeSell) {
  STPMessage msg(50, 49500000, 'S');
  EXPECT_EQ(msg.serialize(), "TRADE,50,49500000,SELL");
}

auto main(int argc, char** argv) -> int {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
