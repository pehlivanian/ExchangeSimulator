#include "driver.hpp"

int main(int argc, char** argv) {
  // Parse command line arguments
  std::string input_file = "GOOG_message_short.csv";
  unsigned long display_interval = 1000;  // Display every N events

  if (argc >= 2) {
    input_file = argv[1];
  }
  if (argc >= 3) {
    display_interval = std::stoul(argv[2]);
  }

  std::cout << "========================================\n";
  std::cout << "Order Book Replay Demo\n";
  std::cout << "========================================\n";
  std::cout << "Input file: " << input_file << "\n";
  std::cout << "Display interval: " << display_interval << " events\n";
  std::cout << "========================================\n\n";

  // Create order book with ForwardListAdaptor
  // Bid side uses std::greater (higher prices first)
  // Ask side uses std::less (lower prices first)
  constexpr int NUM_LEVELS = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, NUM_LEVELS>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, NUM_LEVELS>;
  using OrderBookType = OrderBook<BidContainer, AskContainer>;
  using JournaledBookType = TradeJournalerOrderBook<BidContainer, AskContainer>;

  // Use trade journaling to track all trades
  JournaledBookType orderbook(OrderBookType{});

  // Statistics tracker
  OrderBookStats stats;

  // Create event stream from LOBSTER file
  std::cout << "Loading LOBSTER file: " << input_file << "\n";
  EventStream eventstream(input_file);

  std::cout << "Processing events...\n\n";

  // Process events
  unsigned long eventCount = 0;
  TradesType recentTrades;
  Message::eventLOBSTER lastEvent;

  auto startTime = std::chrono::high_resolution_clock::now();

  for (const auto& event : eventstream) {
    eventCount++;

    // Store last event for display
    lastEvent = event;

    // Process the event
    auto result = orderbook.processEvent(event);

    // Track statistics
    stats.recordEvent(event, result);

    // Collect recent trades
    if (result.second.has_value()) {
      for (const auto& trade : *result.second) {
        recentTrades.push_back(trade);
      }
    }

    // Display book state periodically
    if (eventCount % display_interval == 0) {
      std::cout << "\n======================================================\n";
      std::cout << "After " << eventCount << " events\n";
      std::cout << "======================================================\n";

      // Display last event processed
      displayEvent(lastEvent, std::cout);

      // Display current book
      displayBook(orderbook, std::cout);

      // Display recent trades
      if (!recentTrades.empty()) {
        std::cout << "Trades since last display (" << recentTrades.size() << " total):\n";
        // Show up to 10 most recent trades
        size_t start = recentTrades.size() > 10 ? recentTrades.size() - 10 : 0;
        TradesType tradesToDisplay(recentTrades.begin() + start, recentTrades.end());
        displayTrades(tradesToDisplay, std::cout);
        recentTrades.clear();
      }

      // Display current statistics
      stats.print(std::cout);

      std::cout << "Press Enter to continue...";
      std::cin.get();
    }
  }

  auto endTime = std::chrono::high_resolution_clock::now();
  auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime);

  // Display final state
  std::cout << "\n======================================================\n";
  std::cout << "Final State (After " << eventCount << " events)\n";
  std::cout << "======================================================\n";

  // Display last event processed
  if (eventCount > 0) {
    displayEvent(lastEvent, std::cout);
  }

  displayBook(orderbook, std::cout);

  // Display final statistics
  stats.print(std::cout);

  std::cout << "\nProcessing Time: " << duration.count() << " ms\n";
  std::cout << "Events/second: " << std::fixed << std::setprecision(2)
            << (eventCount * 1000.0 / duration.count()) << "\n";

  // Show trade journal summary
  auto journal = orderbook.get_journal();
  auto tradeStore = journal.get_store();
  std::cout << "\nTrade Journal: " << tradeStore.size() << " trades recorded\n";

  std::cout << "\n======================================================\n";
  std::cout << "Replay Complete\n";
  std::cout << "======================================================\n";

  return 0;
}
