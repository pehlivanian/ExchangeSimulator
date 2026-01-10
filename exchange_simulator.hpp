#ifndef __EXCHANGE_SIMULATOR_HPP__
#define __EXCHANGE_SIMULATOR_HPP__

#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "exchange_feeds.hpp"
#include "live_order.hpp"
#include "order_generator.hpp"
#include "orderbook.hpp"
#include "utils.hpp"

namespace Exchange {

// Simulator mode selection
enum class SimulatorMode {
  HISTORICAL,  // Pass-through LOBSTER event processing
  LIVE         // Convert user orders to LOBSTER events
};

// ExchangeSimulator wraps OrderBook to support both HISTORICAL and LIVE modes
//
// HISTORICAL mode: Processes LOBSTER events directly (pass-through)
// LIVE mode: Converts user orders (market/limit) to LOBSTER events
//
// Template parameters:
//   BidContainer: Container for bid side (e.g., ForwardListAdaptor)
//   AskContainer: Container for ask side (e.g., ForwardListAdaptor)
//   Mode: SimulatorMode::HISTORICAL or SimulatorMode::LIVE
//
template <typename BidContainer, typename AskContainer,
          SimulatorMode Mode = SimulatorMode::HISTORICAL>
class ExchangeSimulator {
 public:
  ExchangeSimulator();

  // Process input based on mode
  // HISTORICAL: input is LOBSTER CSV line
  // LIVE: input is "orderType,size,price,side,user"
  AckTrades processInput(const std::string& input);

  // LIVE mode: Process order and output LOBSTER events
  void processLiveOrderWithOutput(const std::string& input, std::ostream& os);

  // LIVE mode: Process order and return feed messages
  ExchangeFeedMessages processLiveOrderWithFeeds(const std::string& input);

  // HISTORICAL mode: Process LOBSTER event directly
  AckTrades processEvent(const Message::eventLOBSTER& event);

  // Access underlying book state
  BookSnapshot getBook() const { return book_.getBook(); }
  std::optional<long> getBestBidPrice() const {
    return book_.getBestBidPrice();
  }
  std::optional<long> getBestAskPrice() const {
    return book_.getBestAskPrice();
  }
  std::optional<unsigned long> getBestBidSize() const {
    return book_.getBestBidSize();
  }
  std::optional<unsigned long> getBestAskSize() const {
    return book_.getBestAskSize();
  }
  std::optional<unsigned long> sizeAtPrice(long price, bool isBid) const {
    return book_.sizeAtPrice(price, isBid);
  }

  // Configuration (LIVE mode only)
  void setTimeIncrement(double increment);
  void setUseRealTime(bool useRealTime);

  // State queries
  OrderGeneratorState& getState() { return state_; }
  const OrderGeneratorState& getState() const { return state_; }

 private:
  OrderBook<BidContainer, AskContainer> book_;
  OrderGeneratorState state_;  // Only used in LIVE mode

  // LIVE mode conversion functions
  std::vector<Message::eventLOBSTER> convertToLOBSTER(const LiveOrder& order);
  std::vector<Message::eventLOBSTER> convertMarketOrder(
      const LiveOrder& order);
  std::vector<Message::eventLOBSTER> convertLimitOrder(const LiveOrder& order);

  // Helper to check if limit order crosses
  bool crosses(long orderPrice, long oppositePrice, bool isBid) const;
};

}  // namespace Exchange

// Include template implementations
#include "exchange_simulator_impl.hpp"

#endif  // __EXCHANGE_SIMULATOR_HPP__
