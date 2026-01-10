#ifndef __EXCHANGE_SIMULATOR_HPP__
#define __EXCHANGE_SIMULATOR_HPP__

#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "exchange_feeds.hpp"
#include "live_order.hpp"
#include "order_generator.hpp"
#include "orderbook.hpp"
#include "tcp_feed_server.hpp"
#include "tcp_order_handler.hpp"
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

  // Network feed control

  // Start OrderHandler server (order submission on TCP)
  bool startOrderHandlerFeed(int port = 10000) {
    static_assert(Mode == SimulatorMode::LIVE,
                  "OrderHandler TCP server only available in LIVE mode");

    if (!orderHandler_) {
      // Create callback that processes orders
      auto callback = [this](const std::string& orderStr) -> std::string {
        return this->processOrderFromNetwork(orderStr);
      };
      orderHandler_ = std::make_unique<TCPOrderHandler>(port, callback);
    }
    return orderHandler_->start();
  }

  void stopOrderHandlerFeed() {
    if (orderHandler_) {
      orderHandler_->stop();
    }
  }

  int getOrderHandlerClientCount() const {
    return orderHandler_ ? orderHandler_->getClientCount() : 0;
  }

  // Start STP feed server (trade broadcast on TCP)
  bool startSTPFeed(int port = 10001) {
    if (!stpServer_) {
      stpServer_ = std::make_unique<TCPFeedServer>(port, "STP");
    }
    return stpServer_->start();
  }

  void stopSTPFeed() {
    if (stpServer_) {
      stpServer_->stop();
    }
  }

  int getStpClientCount() const {
    return stpServer_ ? stpServer_->getClientCount() : 0;
  }

  // Start all network feeds (convenience method)
  void startNetworkFeeds(int orderPort = 10000, int stpPort = 10001) {
    static_assert(Mode == SimulatorMode::LIVE,
                  "Network feeds only available in LIVE mode");
    startOrderHandlerFeed(orderPort);
    startSTPFeed(stpPort);
  }

  // Stop all network feeds
  void stopNetworkFeeds() {
    stopOrderHandlerFeed();
    stopSTPFeed();
  }

 private:
  OrderBook<BidContainer, AskContainer> book_;
  OrderGeneratorState state_;  // Only used in LIVE mode
  std::unique_ptr<TCPFeedServer> stpServer_;  // TCP server for STP feed
  std::unique_ptr<TCPOrderHandler> orderHandler_;  // TCP server for order submission

  // Helper to publish STP message to network
  void publishSTPToNetwork(const STPMessage& msg) {
    if (stpServer_) {
      std::ostringstream oss;
      oss << "TRADE," << msg.size << "," << msg.price << ","
          << (msg.aggressor_side == 'B' ? "BUY" : "SELL");
      stpServer_->broadcast(oss.str());
    }
  }

  // Process order received from network and format response
  std::string processOrderFromNetwork(const std::string& orderStr) {
    auto feeds = processLiveOrderWithFeeds(orderStr);

    // Format OrderHandler response
    std::ostringstream response;
    for (const auto& msg : feeds.orderHandlerMessages) {
      switch (msg.type) {
        case OrderHandlerMessageType::ACK:
          response << "ACK," << msg.size << "," << msg.price;
          break;
        case OrderHandlerMessageType::FILL:
          response << "FILL," << msg.size << "," << msg.price;
          break;
        case OrderHandlerMessageType::PARTIAL_FILL:
          response << "PARTIAL_FILL," << msg.size << "," << msg.price << ","
                   << msg.remainderSize;
          break;
        case OrderHandlerMessageType::REJECT:
          response << "REJECT," << msg.reason;
          break;
      }
    }

    return response.str();
  }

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
