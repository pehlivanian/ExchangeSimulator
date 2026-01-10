#ifndef __LIVE_ORDER_HPP__
#define __LIVE_ORDER_HPP__

#include <stdexcept>
#include <string>
#include <vector>

#include "utils.hpp"

namespace Exchange {

// Represents a user order in LIVE mode
struct LiveOrder {
  std::string orderType;  // "market" or "limit"
  unsigned long size;     // Number of shares
  long price;             // Price in LOBSTER format (price * 10000)
  char side;              // 'B' for buy, 'S' for sell
  std::string user;       // User identifier

  // Validation
  bool isValid() const {
    if (orderType != "market" && orderType != "limit") {
      return false;
    }
    if (side != 'B' && side != 'S') {
      return false;
    }
    if (size == 0) {
      return false;
    }
    if (orderType == "limit" && price <= 0) {
      return false;
    }
    return true;
  }

  std::string validationError() const {
    if (orderType != "market" && orderType != "limit") {
      return "Order type must be 'market' or 'limit'";
    }
    if (side != 'B' && side != 'S') {
      return "Side must be 'B' (buy) or 'S' (sell)";
    }
    if (size == 0) {
      return "Size must be greater than 0";
    }
    if (orderType == "limit" && price <= 0) {
      return "Limit order price must be greater than 0";
    }
    return "";
  }
};

// Parse a LIVE order from input string
// Expected format: "market/limit,size,price,side,user"
// Examples:
//   "limit,100,57940000,B,alice"
//   "market,50,0,S,bob"
inline LiveOrder parseLiveOrder(const std::string& input) {
  auto tokens = Utils::split(input, ',');

  if (tokens.size() != 5) {
    throw std::invalid_argument(
        "Invalid order format. Expected: orderType,size,price,side,user");
  }

  LiveOrder order;

  // Parse order type
  order.orderType = tokens[0];

  // Trim whitespace from order type
  order.orderType.erase(0, order.orderType.find_first_not_of(" \t\n\r"));
  order.orderType.erase(order.orderType.find_last_not_of(" \t\n\r") + 1);

  // Parse size
  try {
    order.size = std::stoul(tokens[1]);
  } catch (const std::exception& e) {
    throw std::invalid_argument("Invalid size: " + tokens[1]);
  }

  // Parse price
  try {
    order.price = std::stol(tokens[2]);
  } catch (const std::exception& e) {
    throw std::invalid_argument("Invalid price: " + tokens[2]);
  }

  // Parse side
  if (tokens[3].empty()) {
    throw std::invalid_argument("Side cannot be empty");
  }
  order.side = tokens[3][0];

  // Parse user
  order.user = tokens[4];

  // Trim whitespace from user
  order.user.erase(0, order.user.find_first_not_of(" \t\n\r"));
  order.user.erase(order.user.find_last_not_of(" \t\n\r") + 1);

  // Validate the order
  if (!order.isValid()) {
    throw std::invalid_argument(order.validationError());
  }

  return order;
}

}  // namespace Exchange

#endif  // __LIVE_ORDER_HPP__
