#ifndef __LIVE_ORDER_HPP__
#define __LIVE_ORDER_HPP__

#include <algorithm>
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
  int ttl;                // Time-to-live in seconds (default: 3600)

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
// Expected format: "market/limit,size,price,side,user[,ttl]"
// Examples:
//   "limit,100,57940000,B,alice"
//   "limit,100,57940000,B,alice,5"  (with 5 second TTL)
//   "market,50,0,S,bob"
inline LiveOrder parseLiveOrder(const std::string& input) {
  auto tokens = Utils::split(input, ',');

  if (tokens.size() < 5 || tokens.size() > 6) {
    throw std::invalid_argument(
        "Invalid order format. Expected: orderType,size,price,side,user[,ttl]");
  }

  LiveOrder order;
  order.ttl = 3600;  // Default TTL: 1 hour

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

  // Parse side (trim whitespace first)
  std::string sideStr = tokens[3];
  sideStr.erase(0, sideStr.find_first_not_of(" \t\n\r"));
  sideStr.erase(sideStr.find_last_not_of(" \t\n\r") + 1);
  if (sideStr.empty()) {
    throw std::invalid_argument("Side cannot be empty");
  }
  order.side = std::toupper(sideStr[0]);

  // Parse user
  order.user = tokens[4];

  // Trim whitespace from user
  order.user.erase(0, order.user.find_first_not_of(" \t\n\r"));
  order.user.erase(order.user.find_last_not_of(" \t\n\r") + 1);

  // Parse optional TTL
  if (tokens.size() == 6) {
    try {
      order.ttl = std::stoi(tokens[5]);
      if (order.ttl <= 0) {
        throw std::invalid_argument("TTL must be positive");
      }
    } catch (const std::exception& e) {
      throw std::invalid_argument("Invalid TTL: " + tokens[5]);
    }
  }

  // Validate the order
  if (!order.isValid()) {
    throw std::invalid_argument(order.validationError());
  }

  return order;
}

// Represents a cancel request in LIVE mode
struct CancelRequest {
  unsigned long orderId;
  std::string user;
};

// Parse a cancel request from input string
// Expected format: "cancel,orderId,user"
// Example: "cancel,1000,alice"
inline CancelRequest parseCancelRequest(const std::string& input) {
  auto tokens = Utils::split(input, ',');

  if (tokens.size() != 3) {
    throw std::invalid_argument(
        "Invalid cancel format. Expected: cancel,orderId,user");
  }

  CancelRequest req;

  // Verify it starts with "cancel"
  std::string cmd = tokens[0];
  cmd.erase(0, cmd.find_first_not_of(" \t\n\r"));
  cmd.erase(cmd.find_last_not_of(" \t\n\r") + 1);
  if (cmd != "cancel") {
    throw std::invalid_argument("Expected 'cancel' command");
  }

  // Parse order ID
  try {
    req.orderId = std::stoul(tokens[1]);
  } catch (const std::exception& e) {
    throw std::invalid_argument("Invalid order ID: " + tokens[1]);
  }

  // Parse user
  req.user = tokens[2];
  req.user.erase(0, req.user.find_first_not_of(" \t\n\r"));
  req.user.erase(req.user.find_last_not_of(" \t\n\r") + 1);

  if (req.user.empty()) {
    throw std::invalid_argument("User cannot be empty");
  }

  return req;
}

// Represents a modify (cancel-replace) request in LIVE mode
struct ModifyRequest {
  unsigned long orderId;
  unsigned long size;
  long price;
  std::string user;
};

// Parse a modify request from input string
// Expected format: "modify,orderId,size,price,user"
// Example: "modify,1000,200,50000000,trader1"
inline ModifyRequest parseModifyRequest(const std::string& input) {
  auto tokens = Utils::split(input, ',');

  if (tokens.size() != 5) {
    throw std::invalid_argument(
        "Invalid modify format. Expected: modify,orderId,size,price,user");
  }

  ModifyRequest req;

  // Verify it starts with "modify"
  std::string cmd = tokens[0];
  cmd.erase(0, cmd.find_first_not_of(" \t\n\r"));
  cmd.erase(cmd.find_last_not_of(" \t\n\r") + 1);
  // Convert to lowercase for comparison
  std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::tolower);
  if (cmd != "modify") {
    throw std::invalid_argument("Expected 'modify' command");
  }

  // Parse order ID
  try {
    req.orderId = std::stoul(tokens[1]);
  } catch (const std::exception& e) {
    throw std::invalid_argument("Invalid order ID: " + tokens[1]);
  }

  // Parse size
  try {
    long sz = std::stol(tokens[2]);
    if (sz <= 0) {
      throw std::invalid_argument("Size must be positive");
    }
    req.size = static_cast<unsigned long>(sz);
  } catch (const std::invalid_argument&) {
    throw;
  } catch (const std::exception& e) {
    throw std::invalid_argument("Invalid size: " + tokens[2]);
  }

  // Parse price
  try {
    req.price = std::stol(tokens[3]);
    if (req.price <= 0) {
      throw std::invalid_argument("Price must be positive");
    }
  } catch (const std::invalid_argument&) {
    throw;
  } catch (const std::exception& e) {
    throw std::invalid_argument("Invalid price: " + tokens[3]);
  }

  // Parse user
  req.user = tokens[4];
  req.user.erase(0, req.user.find_first_not_of(" \t\n\r"));
  req.user.erase(req.user.find_last_not_of(" \t\n\r") + 1);

  if (req.user.empty()) {
    throw std::invalid_argument("User cannot be empty");
  }

  return req;
}

}  // namespace Exchange

#endif  // __LIVE_ORDER_HPP__
