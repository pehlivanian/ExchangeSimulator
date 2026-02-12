#ifndef __EXCHANGE_SIMULATOR_IMPL_HPP__
#define __EXCHANGE_SIMULATOR_IMPL_HPP__

#include <algorithm>
#include <iostream>
#include <stdexcept>

#include "exchange_simulator.hpp"

namespace Exchange {

// Constructor
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
ExchangeSimulator<BidContainer, AskContainer, Mode>::ExchangeSimulator()
    : book_(), state_() {}

// Process input based on mode
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
AckTrades ExchangeSimulator<BidContainer, AskContainer, Mode>::processInput(
    const std::string& input) {
  if constexpr (Mode == SimulatorMode::HISTORICAL) {
    // Parse LOBSTER CSV line and process
    auto event = Utils::parseLobsterLine(input);
    return book_.processEvent(event);

  } else {
    // LIVE mode: Parse user order and convert
    LiveOrder order = parseLiveOrder(input);
    auto events = convertToLOBSTER(order);

    // Process all generated events and return result of last one
    AckTrades result;
    for (const auto& event : events) {
      result = book_.processEvent(event);
    }
    return result;
  }
}

// LIVE mode: Process order and output LOBSTER events
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
void ExchangeSimulator<BidContainer, AskContainer, Mode>::
    processLiveOrderWithOutput(const std::string& input, std::ostream& os) {
  static_assert(Mode == SimulatorMode::LIVE,
                "processLiveOrderWithOutput only available in LIVE mode");

  LiveOrder order = parseLiveOrder(input);

  // For market orders, walk the book and generate execution events
  if (order.orderType == "market") {
    auto events = convertMarketOrder(order);
    for (const auto& event : events) {
      printLOBSTEREvent(event, os);
    }
    return;
  }

  // For limit orders, generate INSERT and let OrderBook handle crossing
  // Then output execution messages based on trades generated
  unsigned long orderId = state_.getNextOrderId();
  state_.recordOrder(orderId, order.user);

  Message::eventLOBSTER insert = createInsertEvent(
      state_.getNextSeqNum(), state_.getNextTimestamp(), orderId, order.size,
      order.price, order.side);

  // Process the INSERT and capture results
  auto result = book_.processEvent(insert);

  unsigned long totalExecuted = 0;

  // If trades were generated (crossing occurred), output execution messages FIRST
  if (result.second.has_value() && !result.second->empty()) {
    const auto& trades = *result.second;
    // Output execution messages for each trade (trades come in pairs)
    // First trade in each pair is the standing (liquidity-providing) order
    for (size_t i = 0; i < trades.size(); i += 2) {
      const auto& trade = trades[i];
      totalExecuted += trade.size_;
      // Use the standing order's side from the trade (already flipped internally)
      Message::eventLOBSTER execution = createExecuteEvent(
          state_.getNextSeqNum(), state_.getNextTimestamp(),
          0,  // Anonymous execution
          trade.size_, trade.price_, trade.side_);
      printLOBSTEREvent(execution, os);
    }
  }

  // Only output INSERT if there's a remainder posted to the book
  unsigned long remainder = order.size - totalExecuted;
  if (remainder > 0) {
    // Recreate INSERT with correct seqNum and size (after executions)
    Message::eventLOBSTER remainderInsert = createInsertEvent(
        state_.getNextSeqNum(), state_.getNextTimestamp(), orderId, remainder,
        order.price, order.side);
    printLOBSTEREvent(remainderInsert, os);
  }
}

// LIVE mode: Process order and return feed messages (without connection tracking)
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
ExchangeFeedMessages
ExchangeSimulator<BidContainer, AskContainer, Mode>::processLiveOrderWithFeeds(
    const std::string& input) {
  // Delegate to version with connection ID (using -1 for no connection)
  return processLiveOrderWithFeeds(-1, input);
}

// LIVE mode: Process order and return feed messages (with connection tracking)
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
ExchangeFeedMessages
ExchangeSimulator<BidContainer, AskContainer, Mode>::processLiveOrderWithFeeds(
    ConnectionId connId, const std::string& input) {
  static_assert(Mode == SimulatorMode::LIVE,
                "processLiveOrderWithFeeds only available in LIVE mode");

  ExchangeFeedMessages feeds;
  LiveOrder order = parseLiveOrder(input);

  // Handle market orders
  if (order.orderType == "market") {
    bool isBid = (order.side == 'B');
    auto bestOpposite = isBid ? book_.getBestAskPrice() : book_.getBestBidPrice();

    if (!bestOpposite.has_value()) {
      // Reject - no liquidity (no orderId assigned for rejected orders)
      feeds.orderHandlerMessages.emplace_back(
          OrderHandlerMessageType::REJECT, 0, 0, 0, 0,
          "No liquidity on " + std::string(isBid ? "ask" : "bid") + " side");
      return feeds;
    }

    // Generate orderId for market order
    unsigned long orderId = state_.getNextOrderId();
    if (connId >= 0) {
      state_.recordOrder(orderId, order.user, connId);
    } else {
      state_.recordOrder(orderId, order.user);
    }

    // Execute market order
    unsigned long totalFilled = 0;
    unsigned long remainder = order.size;

    while (remainder > 0) {
      auto bboPrice = isBid ? book_.getBestAskPrice() : book_.getBestBidPrice();
      auto bboSize = isBid ? book_.getBestAskSize() : book_.getBestBidSize();

      if (!bboPrice.has_value()) break;

      unsigned long execSize = std::min(remainder, *bboSize);

      // Create execution event
      char executionDirection = (order.side == 'B') ? 'S' : 'B';
      Message::eventLOBSTER execution = createExecuteEvent(
          state_.getNextSeqNum(), state_.getNextTimestamp(), 0, execSize,
          *bboPrice, executionDirection);

      // Process execution and capture trades
      auto result = book_.processEvent(execution);

      // Send fill notifications to passive orders
      if (result.second.has_value() && !result.second->empty()) {
        const auto& trades = *result.second;
        // Trades come in pairs (standing order, taking order)
        for (size_t i = 0; i < trades.size(); i += 2) {
          const auto& passiveTrade = trades[i];
          sendPassiveFillNotification(passiveTrade.orderId_, passiveTrade.size_,
                                      passiveTrade.price_);
        }
      }

      // Add STP trade message
      STPMessage stpMsg(execSize, *bboPrice, order.side);
      feeds.stpMessages.emplace_back(stpMsg);
      publishSTPToNetwork(stpMsg);

      // Add OrderHandler FILL message for THIS execution (one per price level)
      feeds.orderHandlerMessages.emplace_back(OrderHandlerMessageType::FILL,
                                             orderId, execSize, *bboPrice);

      totalFilled += execSize;
      remainder -= execSize;
    }

    return feeds;
  }

  // Handle limit orders
  unsigned long orderId = state_.getNextOrderId();
  if (connId >= 0) {
    state_.recordOrder(orderId, order.user, connId);
  } else {
    state_.recordOrder(orderId, order.user);
  }

  // Calculate expiry time
  auto now = std::chrono::system_clock::now();
  double currentTime = std::chrono::duration<double>(now.time_since_epoch()).count();
  double expiryTime = currentTime + order.ttl;

  // Track order details for passive fill tracking, cancellation, and TTL
  {
    std::lock_guard<std::mutex> lock(orderDetailsMutex_);
    orderDetails_[orderId] = {order.size, order.price, order.side, expiryTime};
  }

  Message::eventLOBSTER insert = createInsertEvent(
      state_.getNextSeqNum(), state_.getNextTimestamp(), orderId, order.size,
      order.price, order.side);

  // Process the INSERT and capture results
  auto result = book_.processEvent(insert);
  unsigned long totalExecuted = 0;

  // Check if trades occurred (crossing)
  if (result.second.has_value() && !result.second->empty()) {
    const auto& trades = *result.second;

    // Process trades in pairs (standing order, taking order)
    for (size_t i = 0; i < trades.size(); i += 2) {
      const auto& passiveTrade = trades[i];
      const auto& aggressiveTrade = trades[i + 1];

      totalExecuted += aggressiveTrade.size_;

      // Send fill notification to passive order owner
      sendPassiveFillNotification(passiveTrade.orderId_, passiveTrade.size_,
                                  passiveTrade.price_);

      // Add STP trade message
      STPMessage stpMsg(aggressiveTrade.size_, aggressiveTrade.price_, order.side);
      feeds.stpMessages.emplace_back(stpMsg);
      publishSTPToNetwork(stpMsg);
    }
  }

  // Generate OrderHandler response
  unsigned long remainder = order.size - totalExecuted;

  if (totalExecuted > 0 && remainder > 0) {
    // Partial fill - send PARTIAL_FILL for executed portion
    feeds.orderHandlerMessages.emplace_back(
        OrderHandlerMessageType::PARTIAL_FILL, orderId, totalExecuted,
        (result.second.has_value() && !result.second->empty())
            ? (*result.second)[0].price_
            : order.price,
        remainder);
    // Also send ACK for the remainder now resting on the book
    feeds.orderHandlerMessages.emplace_back(OrderHandlerMessageType::ACK,
                                           orderId, remainder, order.price);
  } else if (totalExecuted > 0) {
    // Complete fill
    feeds.orderHandlerMessages.emplace_back(
        OrderHandlerMessageType::FILL, orderId, totalExecuted,
        (result.second.has_value() && !result.second->empty())
            ? (*result.second)[0].price_
            : order.price);
  } else {
    // No fill - order posted to book (ACK)
    feeds.orderHandlerMessages.emplace_back(OrderHandlerMessageType::ACK,
                                           orderId, order.size, order.price);
  }

  // Add MarketData message for remainder posted to book
  if (remainder > 0) {
    Message::eventLOBSTER remainderInsert = createInsertEvent(
        state_.getNextSeqNum(), state_.getNextTimestamp(), orderId, remainder,
        order.price, order.side);
    feeds.marketDataMessages.emplace_back(remainderInsert);
  }

  return feeds;
}

// LIVE mode: Process cancel request
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
ExchangeFeedMessages
ExchangeSimulator<BidContainer, AskContainer, Mode>::processCancelRequest(
    ConnectionId connId, const std::string& input) {
  static_assert(Mode == SimulatorMode::LIVE,
                "processCancelRequest only available in LIVE mode");

  ExchangeFeedMessages feeds;
  CancelRequest req = parseCancelRequest(input);

  std::lock_guard<std::mutex> lock(orderDetailsMutex_);

  // Check if order exists in our tracking
  auto detailsIt = orderDetails_.find(req.orderId);
  if (detailsIt == orderDetails_.end()) {
    feeds.orderHandlerMessages.emplace_back(
        OrderHandlerMessageType::REJECT, 0, 0, 0, 0, "Order not found");
    return feeds;
  }

  // Verify user authorization
  auto userOpt = state_.getUser(req.orderId);
  if (!userOpt.has_value() || *userOpt != req.user) {
    feeds.orderHandlerMessages.emplace_back(
        OrderHandlerMessageType::REJECT, 0, 0, 0, 0, "Not authorized");
    return feeds;
  }

  // Get order details before removal
  const auto& details = detailsIt->second;
  unsigned long cancelledSize = details.size;
  long price = details.price;
  char side = details.side;

  // Create DELETE event (type 3) to remove from order book
  Message::eventLOBSTER deleteEvent = createDeleteEvent(
      state_.getNextSeqNum(), state_.getNextTimestamp(),
      req.orderId, cancelledSize, price, side);

  // Process the delete through the order book
  book_.processEvent(deleteEvent);

  // Clean up tracking
  orderDetails_.erase(detailsIt);
  state_.removeOrder(req.orderId);

  // Return success response
  feeds.orderHandlerMessages.emplace_back(
      OrderHandlerMessageType::CANCEL_ACK, req.orderId, cancelledSize, price);

  // Add MarketData message for the cancellation
  feeds.marketDataMessages.emplace_back(deleteEvent);

  return feeds;
}

// LIVE mode: Process modify (cancel-replace) request
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
ExchangeFeedMessages
ExchangeSimulator<BidContainer, AskContainer, Mode>::processModifyRequest(
    ConnectionId connId, const std::string& input) {
  static_assert(Mode == SimulatorMode::LIVE,
                "processModifyRequest only available in LIVE mode");

  ExchangeFeedMessages feeds;
  ModifyRequest req = parseModifyRequest(input);

  std::lock_guard<std::mutex> lock(orderDetailsMutex_);

  // Check if order exists in our tracking
  auto detailsIt = orderDetails_.find(req.orderId);
  if (detailsIt == orderDetails_.end()) {
    feeds.orderHandlerMessages.emplace_back(
        OrderHandlerMessageType::REJECT, 0, 0, 0, 0, "Order not found");
    return feeds;
  }

  // Verify user authorization
  auto userOpt = state_.getUser(req.orderId);
  if (!userOpt.has_value() || *userOpt != req.user) {
    feeds.orderHandlerMessages.emplace_back(
        OrderHandlerMessageType::REJECT, 0, 0, 0, 0, "Not authorized");
    return feeds;
  }

  // Get old order details before removal
  const auto& oldDetails = detailsIt->second;
  unsigned long oldSize = oldDetails.size;
  long oldPrice = oldDetails.price;
  char side = oldDetails.side;
  double remainingTTL = oldDetails.expiryTime;  // Preserve expiry time

  // Create DELETE event (type 3) to remove old order from book
  Message::eventLOBSTER deleteEvent = createDeleteEvent(
      state_.getNextSeqNum(), state_.getNextTimestamp(),
      req.orderId, oldSize, oldPrice, side);
  book_.processEvent(deleteEvent);

  // Clean up old order tracking
  orderDetails_.erase(detailsIt);
  auto oldConnId = state_.getConnection(req.orderId);
  state_.removeOrder(req.orderId);

  // Create new order with new order ID
  unsigned long newOrderId = state_.getNextOrderId();
  ConnectionId effectiveConnId = oldConnId.value_or(connId);
  state_.recordOrder(newOrderId, req.user, effectiveConnId);

  // Track new order details with preserved expiry time
  orderDetails_[newOrderId] = {req.size, req.price, side, remainingTTL};

  // Create INSERT event for new order
  Message::eventLOBSTER insertEvent = createInsertEvent(
      state_.getNextSeqNum(), state_.getNextTimestamp(),
      newOrderId, req.size, req.price, side);

  // Process the insert through the order book
  auto result = book_.processEvent(insertEvent);
  unsigned long totalExecuted = 0;

  // Handle any crossing that occurs with the new price
  if (result.second.has_value() && !result.second->empty()) {
    const auto& trades = *result.second;
    for (size_t i = 0; i < trades.size(); i += 2) {
      const auto& passiveTrade = trades[i];
      const auto& aggressiveTrade = trades[i + 1];
      totalExecuted += aggressiveTrade.size_;

      // Send fill notification to passive order owner
      // Need to unlock mutex temporarily for sendPassiveFillNotification
      // Since we already have details, handle inline
      auto passiveDetailsIt = orderDetails_.find(passiveTrade.orderId_);
      if (passiveDetailsIt != orderDetails_.end()) {
        unsigned long passiveRemaining = passiveDetailsIt->second.size;
        unsigned long fillSize = passiveTrade.size_;
        if (fillSize > passiveRemaining) fillSize = passiveRemaining;
        passiveRemaining -= fillSize;

        auto passiveConnIdOpt = state_.getConnection(passiveTrade.orderId_);

        if (passiveRemaining == 0) {
          orderDetails_.erase(passiveDetailsIt);
          state_.removeOrder(passiveTrade.orderId_);
        } else {
          passiveDetailsIt->second.size = passiveRemaining;
        }

        if (asyncMessageCallback_ && passiveConnIdOpt.has_value()) {
          std::ostringstream passiveMsg;
          if (passiveRemaining == 0) {
            passiveMsg << "FILL," << passiveTrade.orderId_ << "," << fillSize << "," << passiveTrade.price_;
          } else {
            passiveMsg << "PARTIAL_FILL," << passiveTrade.orderId_ << "," << fillSize << "," << passiveTrade.price_ << "," << passiveRemaining;
          }
          asyncMessageCallback_(*passiveConnIdOpt, passiveMsg.str());
        }
      }

      // Add STP trade message
      STPMessage stpMsg(aggressiveTrade.size_, aggressiveTrade.price_, side == 'B' ? 'B' : 'S');
      feeds.stpMessages.emplace_back(stpMsg);
      publishSTPToNetwork(stpMsg);
    }
  }

  // Update new order tracking if partially filled
  unsigned long remainder = req.size - totalExecuted;
  if (remainder == 0) {
    orderDetails_.erase(newOrderId);
    state_.removeOrder(newOrderId);
  } else if (totalExecuted > 0) {
    orderDetails_[newOrderId].size = remainder;
  }

  // Return MODIFY_ACK response
  // remainderSize field is repurposed to hold newOrderId
  feeds.orderHandlerMessages.emplace_back(
      OrderHandlerMessageType::MODIFY_ACK, req.orderId, req.size, req.price, newOrderId);

  return feeds;
}

// HISTORICAL mode: Process LOBSTER event directly
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
AckTrades ExchangeSimulator<BidContainer, AskContainer, Mode>::processEvent(
    const Message::eventLOBSTER& event) {
  return book_.processEvent(event);
}

// Configuration (LIVE mode only)
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
void ExchangeSimulator<BidContainer, AskContainer, Mode>::setTimeIncrement(
    double increment) {
  static_assert(Mode == SimulatorMode::LIVE,
                "setTimeIncrement only available in LIVE mode");
  state_.setTimeIncrement(increment);
}

template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
void ExchangeSimulator<BidContainer, AskContainer, Mode>::setUseRealTime(
    bool useRealTime) {
  static_assert(Mode == SimulatorMode::LIVE,
                "setUseRealTime only available in LIVE mode");
  state_.setUseRealTime(useRealTime);
}

// Convert LiveOrder to LOBSTER events
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
std::vector<Message::eventLOBSTER>
ExchangeSimulator<BidContainer, AskContainer, Mode>::convertToLOBSTER(
    const LiveOrder& order) {
  if (order.orderType == "market") {
    return convertMarketOrder(order);
  } else {
    return convertLimitOrder(order);
  }
}

// Convert market order to LOBSTER execution event
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
std::vector<Message::eventLOBSTER>
ExchangeSimulator<BidContainer, AskContainer, Mode>::convertMarketOrder(
    const LiveOrder& order) {
  std::vector<Message::eventLOBSTER> events;

  bool isBid = (order.side == 'B');

  // Query best price from opposite side
  auto bestOpposite =
      isBid ? book_.getBestAskPrice() : book_.getBestBidPrice();

  if (!bestOpposite.has_value()) {
    // No liquidity - reject market order
    std::cerr << "Market order rejected: No liquidity on "
              << (isBid ? "ask" : "bid") << " side" << std::endl;
    return events;  // Empty vector
  }

  // Market order walks the book until filled
  unsigned long remainder = order.size;

  while (remainder > 0) {
    auto bboPrice = isBid ? book_.getBestAskPrice() : book_.getBestBidPrice();
    auto bboSize = isBid ? book_.getBestAskSize() : book_.getBestBidSize();

    if (!bboPrice.has_value()) {
      // Ran out of liquidity - remaining order is lost (like a real market order)
      std::cerr << "Market order partially filled: " << (order.size - remainder)
                << " of " << order.size << " shares executed" << std::endl;
      break;
    }

    // Calculate execution size
    unsigned long execSize = std::min(remainder, *bboSize);

    // Create execution event at BBO price
    // Use orderId = 0 for anonymous market execution
    // NOTE: Execution direction must be the STANDING order's side (liquidity provider)
    // For a market BUY, we execute against SELL orders, so direction='S'
    char executionDirection = (order.side == 'B') ? 'S' : 'B';
    Message::eventLOBSTER execution =
        createExecuteEvent(state_.getNextSeqNum(), state_.getNextTimestamp(),
                           0,  // Anonymous order ID
                           execSize, *bboPrice, executionDirection);

    events.push_back(execution);

    // Process execution to update book for next iteration
    book_.processEvent(execution);

    remainder -= execSize;
  }

  return events;
}

// Convert limit order to LOBSTER events (not used in current implementation)
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
std::vector<Message::eventLOBSTER>
ExchangeSimulator<BidContainer, AskContainer, Mode>::convertLimitOrder(
    const LiveOrder& order) {
  std::vector<Message::eventLOBSTER> events;

  unsigned long orderId = state_.getNextOrderId();
  state_.recordOrder(orderId, order.user);

  Message::eventLOBSTER insert = createInsertEvent(
      state_.getNextSeqNum(), state_.getNextTimestamp(), orderId, order.size,
      order.price, order.side);

  events.push_back(insert);
  return events;
}

// Helper to check if limit order crosses
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
bool ExchangeSimulator<BidContainer, AskContainer, Mode>::crosses(
    long orderPrice, long oppositePrice, bool isBid) const {
  if (isBid) {
    // Buy order crosses if price >= best ask
    return orderPrice >= oppositePrice;
  } else {
    // Sell order crosses if price <= best bid
    return orderPrice <= oppositePrice;
  }
}

// Start expiration checker background thread
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
void ExchangeSimulator<BidContainer, AskContainer, Mode>::startExpirationChecker() {
  if constexpr (Mode == SimulatorMode::LIVE) {
    if (expirationRunning_.load()) {
      return;  // Already running
    }
    expirationRunning_.store(true);
    expirationThread_ = std::thread([this]() {
      while (expirationRunning_.load()) {
        checkExpiredOrders();
        std::this_thread::sleep_for(std::chrono::seconds(1));
      }
    });
  }
}

// Stop expiration checker background thread
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
void ExchangeSimulator<BidContainer, AskContainer, Mode>::stopExpirationChecker() {
  if constexpr (Mode == SimulatorMode::LIVE) {
    if (!expirationRunning_.load()) {
      return;  // Not running
    }
    expirationRunning_.store(false);
    if (expirationThread_.joinable()) {
      expirationThread_.join();
    }
  }
}

// Check and expire orders (runs in background thread)
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
void ExchangeSimulator<BidContainer, AskContainer, Mode>::checkExpiredOrders() {
  if constexpr (Mode == SimulatorMode::LIVE) {
    auto now = std::chrono::system_clock::now();
    double currentTime = std::chrono::duration<double>(now.time_since_epoch()).count();

    // Collect expired order IDs
    std::vector<unsigned long> expiredOrders;
    {
      std::lock_guard<std::mutex> lock(orderDetailsMutex_);
      for (const auto& [orderId, details] : orderDetails_) {
        if (currentTime >= details.expiryTime) {
          expiredOrders.push_back(orderId);
        }
      }
    }

    // Expire each order
    for (unsigned long orderId : expiredOrders) {
      expireOrder(orderId);
    }
  }
}

// Expire a single order
template <typename BidContainer, typename AskContainer, SimulatorMode Mode>
void ExchangeSimulator<BidContainer, AskContainer, Mode>::expireOrder(unsigned long orderId) {
  if constexpr (Mode == SimulatorMode::LIVE) {
    std::lock_guard<std::mutex> lock(orderDetailsMutex_);

    // Check if order still exists (might have been filled or cancelled)
    auto detailsIt = orderDetails_.find(orderId);
    if (detailsIt == orderDetails_.end()) {
      return;
    }

    // Get order details
    const auto& details = detailsIt->second;
    unsigned long expiredSize = details.size;
    long price = details.price;
    char side = details.side;

    // Create DELETE event to remove from order book
    Message::eventLOBSTER deleteEvent = createDeleteEvent(
        state_.getNextSeqNum(), state_.getNextTimestamp(),
        orderId, expiredSize, price, side);

    // Process the delete through the order book
    book_.processEvent(deleteEvent);

    // Get connection ID for notification
    auto connIdOpt = state_.getConnection(orderId);

    // Clean up tracking
    orderDetails_.erase(detailsIt);
    state_.removeOrder(orderId);

    // Send EXPIRED notification to order owner
    if (asyncMessageCallback_ && connIdOpt.has_value()) {
      std::ostringstream msg;
      msg << "EXPIRED," << orderId << "," << expiredSize;
      asyncMessageCallback_(*connIdOpt, msg.str());
    }
  }
}

}  // namespace Exchange

#endif  // __EXCHANGE_SIMULATOR_IMPL_HPP__
