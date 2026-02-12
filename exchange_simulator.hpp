#ifndef __EXCHANGE_SIMULATOR_HPP__
#define __EXCHANGE_SIMULATOR_HPP__

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "exchange_feeds.hpp"
#include "live_order.hpp"
#include "order_generator.hpp"
#include "orderbook.hpp"
#include "tcp_feed_server.hpp"
#include "tcp_order_handler.hpp"
#include "utils.hpp"

namespace Exchange {

// Callback type for sending async messages to connections
using AsyncMessageCallback = std::function<bool(ConnectionId, const std::string&)>;

// Callback type for post-order notifications (called after each order is processed)
// Parameters: orderStr (the order that was processed), response (the response sent)
using PostOrderCallback = std::function<void(const std::string&, const std::string&)>;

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

  // LIVE mode: Process order with connection tracking for async fill notifications
  ExchangeFeedMessages processLiveOrderWithFeeds(ConnectionId connId, const std::string& input);

  // LIVE mode: Process cancel request
  ExchangeFeedMessages processCancelRequest(ConnectionId connId, const std::string& input);

  // LIVE mode: Process modify (cancel-replace) request
  ExchangeFeedMessages processModifyRequest(ConnectionId connId, const std::string& input);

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

  // Print book snapshot
  void printBook(std::ostream& os = std::cout, int levels = 10) const {
    auto snapshot = getBook();

    os << "\n┌─────────────────────────────────────────────────┐\n";
    os << "│              ORDER BOOK SNAPSHOT                │\n";
    os << "├─────────────────────────────────────────────────┤\n";
    os << "│      BIDS (Buy)      │      ASKS (Sell)         │\n";
    os << "│   Price    │  Size   │   Price    │  Size      │\n";
    os << "├──────────────────────┼──────────────────────────┤\n";

    int maxRows = std::max(
      std::min((int)snapshot.bids.size(), levels),
      std::min((int)snapshot.asks.size(), levels)
    );

    for (int i = 0; i < maxRows; i++) {
      os << "│ ";

      // Bid side
      if (i < (int)snapshot.bids.size()) {
        os << std::setw(9) << std::fixed << std::setprecision(2)
           << (snapshot.bids[i].price_ / 10000.0) << " │ "
           << std::setw(7) << snapshot.bids[i].size_ << " │ ";
      } else {
        os << "          │         │ ";
      }

      // Ask side
      if (i < (int)snapshot.asks.size()) {
        os << std::setw(9) << std::fixed << std::setprecision(2)
           << (snapshot.asks[i].price_ / 10000.0) << " │ "
           << std::setw(7) << snapshot.asks[i].size_ << " │";
      } else {
        os << "          │         │";
      }

      os << "\n";
    }

    os << "└─────────────────────────────────────────────────┘\n";

    // Summary
    auto bestBid = getBestBidPrice();
    auto bestAsk = getBestAskPrice();
    if (bestBid && bestAsk) {
      double spread = (*bestAsk - *bestBid) / 10000.0;
      double mid = (*bestBid + *bestAsk) / 20000.0;
      os << "Spread: $" << std::fixed << std::setprecision(2) << spread
         << " | Mid: $" << mid << "\n";
    }
    os << std::endl;
  }

  // Configuration (LIVE mode only)
  void setTimeIncrement(double increment);
  void setUseRealTime(bool useRealTime);

  // State queries
  OrderGeneratorState& getState() { return state_; }
  const OrderGeneratorState& getState() const { return state_; }

  // Network feed control

  // Set callback for sending async messages (e.g., passive fills)
  void setAsyncMessageCallback(AsyncMessageCallback callback) {
    asyncMessageCallback_ = callback;
  }

  // Set callback for post-order notifications (e.g., to print order book after each order)
  void setPostOrderCallback(PostOrderCallback callback) {
    postOrderCallback_ = callback;
  }

  // Start OrderHandler server (order submission on TCP)
  bool startOrderHandlerFeed(int port = 10000) {
    static_assert(Mode == SimulatorMode::LIVE,
                  "OrderHandler TCP server only available in LIVE mode");

    if (!orderHandler_) {
      // Create callback that processes orders
      auto callback = [this](ConnectionId connId, const std::string& orderStr) -> std::string {
        return this->processOrderFromNetwork(connId, orderStr);
      };
      orderHandler_ = std::make_unique<TCPOrderHandler>(port, callback);

      // Set async message callback to use orderHandler's sendAsyncMessage
      setAsyncMessageCallback([this](ConnectionId connId, const std::string& msg) -> bool {
        return this->orderHandler_->sendAsyncMessage(connId, msg);
      });
    }
    bool started = orderHandler_->start();
    if (started) {
      startExpirationChecker();
    }
    return started;
  }

  void stopOrderHandlerFeed() {
    stopExpirationChecker();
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
    stopExpirationChecker();
    stopOrderHandlerFeed();
    stopSTPFeed();
  }

  // Start expiration checker background thread
  void startExpirationChecker();

  // Stop expiration checker background thread
  void stopExpirationChecker();

 private:
  // Check and expire orders (runs in background thread)
  void checkExpiredOrders();

  // Expire a single order
  void expireOrder(unsigned long orderId);
  OrderBook<BidContainer, AskContainer> book_;
  OrderGeneratorState state_;  // Only used in LIVE mode
  std::unique_ptr<TCPFeedServer> stpServer_;  // TCP server for STP feed
  std::unique_ptr<TCPOrderHandler> orderHandler_;  // TCP server for order submission
  AsyncMessageCallback asyncMessageCallback_;  // Callback for async notifications
  PostOrderCallback postOrderCallback_;  // Callback after each order is processed

  // Track details of resting orders for cancellation, passive fill notifications, and TTL
  struct OrderDetails {
    unsigned long size;
    long price;
    char side;
    double expiryTime;  // Time when order expires (seconds since epoch)
  };
  std::unordered_map<unsigned long, OrderDetails> orderDetails_;
  mutable std::mutex orderDetailsMutex_;  // Thread safety for order details

  // Expiration thread members
  std::thread expirationThread_;
  std::atomic<bool> expirationRunning_{false};

  // Helper to publish STP message to network
  void publishSTPToNetwork(const STPMessage& msg) {
    if (stpServer_) {
      stpServer_->broadcast(msg.serialize());
    }
  }

  // Helper to send passive fill notification to order owner
  void sendPassiveFillNotification(unsigned long orderId, unsigned long fillSize,
                                   long fillPrice) {
    if (!asyncMessageCallback_) {
      return;  // No callback registered
    }

    std::lock_guard<std::mutex> lock(orderDetailsMutex_);

    // Check if we're tracking this order
    auto detailsIt = orderDetails_.find(orderId);
    if (detailsIt == orderDetails_.end()) {
      return;  // Order not tracked (might be old or from historical mode)
    }

    unsigned long remainingSize = detailsIt->second.size;
    if (fillSize > remainingSize) {
      fillSize = remainingSize;  // Safety check
    }

    remainingSize -= fillSize;
    bool fullyFilled = (remainingSize == 0);

    // Get connection ID for this order
    auto connIdOpt = state_.getConnection(orderId);
    if (!connIdOpt.has_value()) {
      return;  // No connection tracked
    }

    ConnectionId connId = *connIdOpt;

    // Format fill notification
    std::ostringstream msg;
    if (fullyFilled) {
      msg << "FILL," << orderId << "," << fillSize << "," << fillPrice;
      // Remove from tracking
      orderDetails_.erase(detailsIt);
      state_.removeOrder(orderId);
    } else {
      msg << "PARTIAL_FILL," << orderId << "," << fillSize << "," << fillPrice
          << "," << remainingSize;
      // Update remaining size
      detailsIt->second.size = remainingSize;
    }

    // Send async notification
    asyncMessageCallback_(connId, msg.str());
  }

  // Process order received from network and format response
  std::string processOrderFromNetwork(ConnectionId connId, const std::string& orderStr) {
    ExchangeFeedMessages feeds;
    try {
      // Check if this is a cancel request
      std::string lowerPrefix = orderStr.substr(0, std::min(orderStr.size(), (size_t)7));
      std::transform(lowerPrefix.begin(), lowerPrefix.end(), lowerPrefix.begin(), ::tolower);
      if (lowerPrefix.rfind("cancel,", 0) == 0) {
        feeds = processCancelRequest(connId, orderStr);
      } else if (lowerPrefix.rfind("modify,", 0) == 0) {
        feeds = processModifyRequest(connId, orderStr);
      } else {
        feeds = processLiveOrderWithFeeds(connId, orderStr);
      }
    } catch (const std::exception& e) {
      // Return REJECT for malformed orders instead of crashing
      return std::string("REJECT,") + e.what() + "\n";
    }

    // Format OrderHandler response (multiple messages separated by newlines)
    std::ostringstream response;
    for (const auto& msg : feeds.orderHandlerMessages) {
      response << msg.serialize() << "\n";
    }

    std::string responseStr = response.str();

    // Call post-order callback if set (e.g., to print order book)
    if (postOrderCallback_) {
      postOrderCallback_(orderStr, responseStr);
    }

    return responseStr;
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
