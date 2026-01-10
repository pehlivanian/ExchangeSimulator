#include "eventstream.hpp"
#include "forwardlistadaptor.hpp"
#include "orderbook.hpp"
#include "orderbook_validator.hpp"
#include "utils.hpp"

#include <iostream>
#include <iomanip>

int main() {
  const std::string messageFile = "AMZN_2012-06-21_34200000_57600000_message_1.csv";
  const std::string orderbookFile = "AMZN_2012-06-21_34200000_57600000_orderbook_1.csv";

  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, 10>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, 10>;
  OrderBook<BidContainer, AskContainer> book;

  // Read expected states
  auto expectedStates = OrderBookValidator::readLOBSTERBookFile(orderbookFile);

  // Process first 10 events and compare
  EventStream eventstream(messageFile);
  int eventCount = 0;

  for (const auto& event : eventstream) {
    std::cout << "\n==== Event " << eventCount << " ====\n";
    std::cout << "Time: " << std::fixed << std::setprecision(6) << event.time_ << "\n";
    std::cout << "Type: " << event.eventType_ << " (";
    switch (event.eventType_) {
      case 1: std::cout << "INSERT"; break;
      case 2: std::cout << "CANCEL"; break;
      case 3: std::cout << "DELETE"; break;
      case 4: std::cout << "EXECUTE VISIBLE"; break;
      case 5: std::cout << "EXECUTE HIDDEN"; break;
      case 6: std::cout << "CROSS"; break;
      case 7: std::cout << "HALT"; break;
    }
    std::cout << ")\n";
    std::cout << "Order ID: " << event.orderId_ << ", Size: " << event.size_
              << ", Price: " << event.price_ << ", Side: " << event.direction_ << "\n";

    // Process event
    auto result = book.processEvent(event);

    // Get our book state
    auto ourSnapshot = book.getBook();
    std::cout << "Our book: Bids=" << ourSnapshot.bids.size()
              << ", Asks=" << ourSnapshot.asks.size() << "\n";
    if (!ourSnapshot.bids.empty()) {
      std::cout << "  Best bid: " << ourSnapshot.bids[0].price_ << "/" << ourSnapshot.bids[0].size_ << "\n";
    }
    if (!ourSnapshot.asks.empty()) {
      std::cout << "  Best ask: " << ourSnapshot.asks[0].price_ << "/" << ourSnapshot.asks[0].size_ << "\n";
    }

    // Expected state
    if (eventCount < static_cast<int>(expectedStates.size())) {
      const auto& expected = expectedStates[eventCount];
      std::cout << "Expected: Bids=" << expected.bids.size()
                << ", Asks=" << expected.asks.size() << "\n";
      if (!expected.bids.empty()) {
        std::cout << "  Best bid: " << expected.bids[0].first << "/" << expected.bids[0].second << "\n";
      }
      if (!expected.asks.empty()) {
        std::cout << "  Best ask: " << expected.asks[0].first << "/" << expected.asks[0].second << "\n";
      }
    }

    eventCount++;
    if (eventCount >= 10) break;
  }

  return 0;
}
