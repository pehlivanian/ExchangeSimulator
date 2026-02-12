#ifndef __EXCHANGE_FEEDS_HPP__
#define __EXCHANGE_FEEDS_HPP__

#include <iostream>
#include <string>
#include <vector>
#include "utils.hpp"

namespace Exchange {

// Feed types for the exchange
enum class FeedType {
  ORDER_HANDLER,  // Order acknowledgments and fill notifications
  STP,            // Trade feed (Straight-Through Processing)
  MARKET_DATA     // Book updates (LOBSTER-style, no trades)
};

// OrderHandler message types
enum class OrderHandlerMessageType {
  ACK,           // Order accepted and in book
  FILL,          // Complete fill
  PARTIAL_FILL,  // Partial fill with remainder posted
  REJECT,        // Order rejected
  CANCEL_ACK,    // Order cancelled
  MODIFY_ACK,    // Order modified (cancel-replace)
  EXPIRED        // Order expired due to TTL
};

// OrderHandler feed message
struct OrderHandlerMessage {
  OrderHandlerMessageType type;
  unsigned long orderId;       // Order ID for tracking
  unsigned long size;          // Size filled or posted
  long price;                  // Price of fill or posted order
  unsigned long remainderSize; // For partial fills
  std::string reason;          // For rejects

  OrderHandlerMessage(OrderHandlerMessageType t, unsigned long oid = 0,
                     unsigned long sz = 0, long p = 0, unsigned long rem = 0,
                     std::string r = "")
      : type(t), orderId(oid), size(sz), price(p), remainderSize(rem), reason(r) {}

  // Serialize to wire format (used by TCP order handler)
  std::string serialize() const {
    std::ostringstream oss;
    switch (type) {
      case OrderHandlerMessageType::ACK:
        oss << "ACK," << orderId << "," << size << "," << price;
        break;
      case OrderHandlerMessageType::FILL:
        oss << "FILL," << orderId << "," << size << "," << price;
        break;
      case OrderHandlerMessageType::PARTIAL_FILL:
        oss << "PARTIAL_FILL," << orderId << "," << size << "," << price
            << "," << remainderSize;
        break;
      case OrderHandlerMessageType::REJECT:
        oss << "REJECT," << reason;
        break;
      case OrderHandlerMessageType::CANCEL_ACK:
        oss << "CANCEL_ACK," << orderId << "," << size << "," << price;
        break;
      case OrderHandlerMessageType::MODIFY_ACK:
        oss << "MODIFY_ACK," << orderId << "," << size << "," << price
            << "," << remainderSize;
        break;
      case OrderHandlerMessageType::EXPIRED:
        oss << "EXPIRED," << orderId << "," << size;
        break;
    }
    return oss.str();
  }
};

// STP (trade) feed message
struct STPMessage {
  unsigned long size;
  long price;
  char aggressor_side;  // Side of the aggressor (taker)

  STPMessage(unsigned long sz, long p, char side)
      : size(sz), price(p), aggressor_side(side) {}

  // Serialize to wire format (used by TCP STP feed)
  std::string serialize() const {
    std::ostringstream oss;
    oss << "TRADE," << size << "," << price << ","
        << (aggressor_side == 'B' ? "BUY" : "SELL");
    return oss.str();
  }
};

// MarketData feed message (LOBSTER events excluding trades)
struct MarketDataMessage {
  Message::eventLOBSTER event;

  MarketDataMessage(const Message::eventLOBSTER& e) : event(e) {}
};

// Print functions for each feed
inline void printOrderHandlerMessage(const OrderHandlerMessage& msg, std::ostream& os) {
  os << "[OrderHandler] ";

  switch (msg.type) {
    case OrderHandlerMessageType::ACK:
      os << "ACK: OrderID=" << msg.orderId << ", " << msg.size << " shares @ $"
         << (msg.price / 10000.0);
      break;
    case OrderHandlerMessageType::FILL:
      os << "FILL: OrderID=" << msg.orderId << ", " << msg.size << " shares @ $"
         << (msg.price / 10000.0);
      break;
    case OrderHandlerMessageType::PARTIAL_FILL:
      os << "PARTIAL_FILL: OrderID=" << msg.orderId << ", " << msg.size << " shares filled @ $"
         << (msg.price / 10000.0) << ", " << msg.remainderSize
         << " shares posted";
      break;
    case OrderHandlerMessageType::REJECT:
      os << "REJECT: " << msg.reason;
      break;
    case OrderHandlerMessageType::CANCEL_ACK:
      os << "CANCEL_ACK: OrderID=" << msg.orderId << ", " << msg.size << " shares @ $"
         << (msg.price / 10000.0);
      break;
    case OrderHandlerMessageType::MODIFY_ACK:
      os << "MODIFY_ACK: OrderID=" << msg.orderId << ", " << msg.size << " shares @ $"
         << (msg.price / 10000.0) << ", NewOrderID=" << msg.remainderSize;
      break;
    case OrderHandlerMessageType::EXPIRED:
      os << "EXPIRED: OrderID=" << msg.orderId << ", " << msg.size << " shares";
      break;
  }
  os << std::endl;
}

inline void printSTPMessage(const STPMessage& msg, std::ostream& os) {
  os << "[STP] TRADE: " << msg.size << " shares @ $"
     << (msg.price / 10000.0)
     << " (Aggressor: " << (msg.aggressor_side == 'B' ? "BUY" : "SELL") << ")"
     << std::endl;
}

inline void printMarketDataMessage(const MarketDataMessage& msg, std::ostream& os) {
  const auto& e = msg.event;
  os << "[MarketData] ";

  switch (e.eventType_) {
    case 1: os << "INSERT"; break;
    case 2: os << "CANCEL"; break;
    case 3: os << "DELETE"; break;
    case 5: os << "HIDDEN_EXEC"; break;
    case 6: os << "CROSS_TRADE"; break;
    case 7: os << "HALT"; break;
    default: os << "UNKNOWN"; break;
  }

  os << ": OrderID=" << e.orderId_
     << ", Size=" << e.size_
     << ", Price=$" << (e.price_ / 10000.0)
     << ", Side=" << (e.direction_ == 'B' ? "BID" : "ASK")
     << std::endl;
}

// Collection of messages from all feeds
struct ExchangeFeedMessages {
  std::vector<OrderHandlerMessage> orderHandlerMessages;
  std::vector<STPMessage> stpMessages;
  std::vector<MarketDataMessage> marketDataMessages;

  void clear() {
    orderHandlerMessages.clear();
    stpMessages.clear();
    marketDataMessages.clear();
  }

  void print(std::ostream& os) const {
    // Print in order: OrderHandler, STP, MarketData
    for (const auto& msg : orderHandlerMessages) {
      printOrderHandlerMessage(msg, os);
    }
    for (const auto& msg : stpMessages) {
      printSTPMessage(msg, os);
    }
    for (const auto& msg : marketDataMessages) {
      printMarketDataMessage(msg, os);
    }
  }
};

}  // namespace Exchange

#endif  // __EXCHANGE_FEEDS_HPP__
