#ifndef __ORDERBOOK_VALIDATOR_HPP__
#define __ORDERBOOK_VALIDATOR_HPP__

#include "eventstream.hpp"
#include "orderbook.hpp"
#include "utils.hpp"

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace OrderBookValidator {

// Represents a single line from the LOBSTER orderbook file
// Format: Ask Price 1, Ask Size 1, Bid Price 1, Bid Size 1, Ask Price 2, Ask Size 2, Bid Price 2, Bid Size 2, ...
struct LOBSTERBookState {
  std::vector<std::pair<long, unsigned long>> asks;  // price, size
  std::vector<std::pair<long, unsigned long>> bids;  // price, size

  bool empty() const { return asks.empty() && bids.empty(); }
};

// Read a single line from LOBSTER orderbook file
LOBSTERBookState readLOBSTERBookLine(const std::string& line) {
  LOBSTERBookState state;
  std::vector<std::string> tokens = Utils::split(line, ',');

  if (tokens.empty()) {
    return state;
  }

  // LOBSTER format: Ask Price 1, Ask Size 1, Bid Price 1, Bid Size 1, ...
  // Each level has 4 values: ask price, ask size, bid price, bid size
  for (size_t i = 0; i + 3 < tokens.size(); i += 4) {
    long askPrice = std::stol(tokens[i]);
    unsigned long askSize = std::stoul(tokens[i + 1]);
    long bidPrice = std::stol(tokens[i + 2]);
    unsigned long bidSize = std::stoul(tokens[i + 3]);

    if (askSize > 0) {
      state.asks.emplace_back(askPrice, askSize);
    }
    if (bidSize > 0) {
      state.bids.emplace_back(bidPrice, bidSize);
    }
  }

  return state;
}

// Read all lines from LOBSTER orderbook file
std::vector<LOBSTERBookState> readLOBSTERBookFile(const std::string& filepath) {
  std::vector<LOBSTERBookState> states;
  std::ifstream file(filepath);
  std::string line;

  while (std::getline(file, line)) {
    states.push_back(readLOBSTERBookLine(line));
  }

  return states;
}

// Compare our orderbook with LOBSTER reference
template <typename BidContainer, typename AskContainer>
bool validateBookState(const OrderBook<BidContainer, AskContainer>& book,
                       const LOBSTERBookState& expected, int& errorCount,
                       std::string& errorMsg) {
  auto snapshot = book.getBook();

  // Check asks (LOBSTER asks are in ascending order - lowest first)
  if (snapshot.asks.size() != expected.asks.size()) {
    errorMsg = "Ask count mismatch: got " + std::to_string(snapshot.asks.size()) + ", expected " +
               std::to_string(expected.asks.size());
    errorCount++;
    return false;
  }

  for (size_t i = 0; i < expected.asks.size(); i++) {
    if (snapshot.asks[i].price_ != expected.asks[i].first) {
      errorMsg = "Ask price mismatch at level " + std::to_string(i) + ": got " +
                 std::to_string(snapshot.asks[i].price_) + ", expected " +
                 std::to_string(expected.asks[i].first);
      errorCount++;
      return false;
    }
    if (snapshot.asks[i].size_ != expected.asks[i].second) {
      errorMsg = "Ask size mismatch at level " + std::to_string(i) + ": got " +
                 std::to_string(snapshot.asks[i].size_) + ", expected " +
                 std::to_string(expected.asks[i].second);
      errorCount++;
      return false;
    }
  }

  // Check bids (LOBSTER bids are in descending order - highest first)
  if (snapshot.bids.size() != expected.bids.size()) {
    errorMsg = "Bid count mismatch: got " + std::to_string(snapshot.bids.size()) + ", expected " +
               std::to_string(expected.bids.size());
    errorCount++;
    return false;
  }

  for (size_t i = 0; i < expected.bids.size(); i++) {
    if (snapshot.bids[i].price_ != expected.bids[i].first) {
      errorMsg = "Bid price mismatch at level " + std::to_string(i) + ": got " +
                 std::to_string(snapshot.bids[i].price_) + ", expected " +
                 std::to_string(expected.bids[i].first);
      errorCount++;
      return false;
    }
    if (snapshot.bids[i].size_ != expected.bids[i].second) {
      errorMsg = "Bid size mismatch at level " + std::to_string(i) + ": got " +
                 std::to_string(snapshot.bids[i].size_) + ", expected " +
                 std::to_string(expected.bids[i].second);
      errorCount++;
      return false;
    }
  }

  return true;
}

}  // namespace OrderBookValidator

#endif
