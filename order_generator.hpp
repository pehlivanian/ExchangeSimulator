#ifndef __ORDER_GENERATOR_HPP__
#define __ORDER_GENERATOR_HPP__

#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <unordered_map>

#include "utils.hpp"

namespace Exchange {

// Manages state for generating LOBSTER events in LIVE mode
class OrderGeneratorState {
 public:
  OrderGeneratorState()
      : nextSeqNum_(1),
        nextOrderId_(1000),  // Start from 1000 to avoid conflicts
        currentTime_(0.0),
        timeIncrement_(0.000001),  // 1 microsecond default
        useRealTime_(false) {}

  // Get next sequence number
  unsigned long getNextSeqNum() { return nextSeqNum_++; }

  // Get next order ID
  unsigned long getNextOrderId() { return nextOrderId_++; }

  // Get next timestamp
  double getNextTimestamp() {
    if (useRealTime_) {
      if (!startTime_.has_value()) {
        startTime_ = std::chrono::high_resolution_clock::now();
      }
      auto now = std::chrono::high_resolution_clock::now();
      auto duration = std::chrono::duration_cast<std::chrono::microseconds>(
          now - *startTime_);
      return duration.count() / 1000000.0;  // Convert to seconds
    } else {
      currentTime_ += timeIncrement_;
      return currentTime_;
    }
  }

  // Track which user owns which order
  void recordOrder(unsigned long orderId, const std::string& user) {
    orderIdToUser_[orderId] = user;
  }

  // Track which connection owns which order (for async fill notifications)
  void recordOrderConnection(unsigned long orderId, int connectionId) {
    orderIdToConnection_[orderId] = connectionId;
  }

  // Record both user and connection for an order
  void recordOrder(unsigned long orderId, const std::string& user, int connectionId) {
    orderIdToUser_[orderId] = user;
    orderIdToConnection_[orderId] = connectionId;
  }

  // Get user for an order ID
  std::optional<std::string> getUser(unsigned long orderId) const {
    auto it = orderIdToUser_.find(orderId);
    if (it != orderIdToUser_.end()) {
      return it->second;
    }
    return std::nullopt;
  }

  // Get connection ID for an order
  std::optional<int> getConnection(unsigned long orderId) const {
    auto it = orderIdToConnection_.find(orderId);
    if (it != orderIdToConnection_.end()) {
      return it->second;
    }
    return std::nullopt;
  }

  // Remove order tracking (e.g., after deletion)
  void removeOrder(unsigned long orderId) {
    orderIdToUser_.erase(orderId);
    orderIdToConnection_.erase(orderId);
  }

  // Remove all orders for a specific connection (when client disconnects)
  void removeConnectionOrders(int connectionId) {
    for (auto it = orderIdToConnection_.begin(); it != orderIdToConnection_.end(); ) {
      if (it->second == connectionId) {
        unsigned long orderId = it->first;
        orderIdToUser_.erase(orderId);
        it = orderIdToConnection_.erase(it);
      } else {
        ++it;
      }
    }
  }

  // Configuration
  void setTimeIncrement(double increment) { timeIncrement_ = increment; }
  void setUseRealTime(bool useRealTime) { useRealTime_ = useRealTime; }
  void resetTime() {
    currentTime_ = 0.0;
    startTime_ = std::nullopt;
  }

  // Query state
  unsigned long getCurrentSeqNum() const { return nextSeqNum_; }
  unsigned long getCurrentOrderId() const { return nextOrderId_; }
  double getCurrentTime() const { return currentTime_; }

 private:
  unsigned long nextSeqNum_;
  unsigned long nextOrderId_;
  double currentTime_;
  double timeIncrement_;
  bool useRealTime_;
  std::optional<std::chrono::high_resolution_clock::time_point> startTime_;
  std::unordered_map<unsigned long, std::string> orderIdToUser_;
  std::unordered_map<unsigned long, int> orderIdToConnection_;  // orderId → connectionId
};

// Print a LOBSTER event in CSV format
// Format: Time,EventType,OrderID,Size,Price,Direction
inline void printLOBSTEREvent(const Message::eventLOBSTER& event,
                               std::ostream& os) {
  os << std::fixed << std::setprecision(9) << event.time_ << ","
     << event.eventType_ << "," << event.orderId_ << "," << event.size_ << ","
     << event.price_ << "," << (event.direction_ == 'B' ? "1" : "-1")
     << std::endl;
}

// Helper to create an INSERT event
inline Message::eventLOBSTER createInsertEvent(unsigned long seqNum,
                                               double time,
                                               unsigned long orderId,
                                               unsigned long size, long price,
                                               char side) {
  return Message::eventLOBSTER{.seqNum_ = seqNum,
                               .time_ = time,
                               .eventType_ = 1,  // Insert
                               .orderId_ = orderId,
                               .size_ = static_cast<unsigned int>(size),
                               .price_ = price,
                               .direction_ = side};
}

// Helper to create an EXECUTE event
inline Message::eventLOBSTER createExecuteEvent(unsigned long seqNum,
                                                double time,
                                                unsigned long orderId,
                                                unsigned long size, long price,
                                                char side) {
  return Message::eventLOBSTER{.seqNum_ = seqNum,
                               .time_ = time,
                               .eventType_ = 4,  // Execute
                               .orderId_ = orderId,
                               .size_ = static_cast<unsigned int>(size),
                               .price_ = price,
                               .direction_ = side};
}

// Helper to create a DELETE event
inline Message::eventLOBSTER createDeleteEvent(unsigned long seqNum,
                                               double time,
                                               unsigned long orderId,
                                               unsigned long size, long price,
                                               char side) {
  return Message::eventLOBSTER{.seqNum_ = seqNum,
                               .time_ = time,
                               .eventType_ = 3,  // Delete
                               .orderId_ = orderId,
                               .size_ = static_cast<unsigned int>(size),
                               .price_ = price,
                               .direction_ = side};
}

// Helper to create a CANCEL event (partial delete)
inline Message::eventLOBSTER createCancelEvent(unsigned long seqNum,
                                               double time,
                                               unsigned long orderId,
                                               unsigned long size, long price,
                                               char side) {
  return Message::eventLOBSTER{.seqNum_ = seqNum,
                               .time_ = time,
                               .eventType_ = 2,  // Cancel
                               .orderId_ = orderId,
                               .size_ = static_cast<unsigned int>(size),
                               .price_ = price,
                               .direction_ = side};
}

}  // namespace Exchange

#endif  // __ORDER_GENERATOR_HPP__
