#include "driver.hpp"
#include "exchange_simulator.hpp"
#include "exchange_feeds.hpp"
#include "forwardlistadaptor.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace Exchange;

// Example 1: LIVE mode with compile-time order sequence
void liveModeExample() {
  std::cout << "========================================" << std::endl;
  std::cout << "LIVE MODE EXAMPLE" << std::endl;
  std::cout << "========================================\n" << std::endl;

  // Create simulator in LIVE mode
  constexpr int N = 10;  // Number of price levels per side
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;

  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> sim;

  // Start STP feed on TCP port 10001
  if (sim.startSTPFeed(10001)) {
    std::cout << "STP Feed: Broadcasting trades on TCP port 10001\n" << std::endl;
  }

  // Define order sequence at compile time
  std::vector<std::string> orders = {
      "limit,100,57940000,B,alice",   // Insert bid at 5794.00
      "limit,100,57950000,S,bob",     // Insert ask at 5795.00
      "limit,50,57950000,B,charlie",  // Cross: execute 50 at 5795.00
      "market,25,0,S,alice",          // Market sell at best bid (5794.00)
      "limit,200,57930000,B,david",   // Insert deeper bid at 5793.00
      "limit,150,57960000,S,eve",     // Insert higher ask at 5796.00
      "limit,175,57955000,B,frank",   // Cross: execute 100 at 5795.00, insert 75
      "market,50,0,B,grace"           // Market buy at best ask
  };

  std::cout << "Processing LIVE orders (Three-Feed Architecture):\n" << std::endl;

  for (const auto& orderStr : orders) {
    std::cout << ">> User Input: " << orderStr << std::endl;
    std::cout << "   Exchange Response:" << std::endl;

    auto feeds = sim.processLiveOrderWithFeeds(orderStr);
    feeds.print(std::cout);
    std::cout << std::endl;
  }

  // Display final book state
  std::cout << "\nFinal Order Book State:" << std::endl;
  displayBook(sim, std::cout);

  // Stop STP feed
  sim.stopSTPFeed();
}

// Example 2: HISTORICAL mode with LOBSTER file
void historicalModeExample() {
  std::cout << "\n========================================" << std::endl;
  std::cout << "HISTORICAL MODE EXAMPLE" << std::endl;
  std::cout << "========================================\n" << std::endl;

  // Create simulator in HISTORICAL mode
  constexpr int N = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;

  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::HISTORICAL> sim;

  // Process a few events from a LOBSTER CSV file
  std::string filename = "GOOG_message_short.csv";

  std::cout << "Processing LOBSTER file: " << filename << std::endl;
  std::cout << "Processing first 100 events...\n" << std::endl;

  try {
    EventStream eventstream(filename);
    int count = 0;
    int maxEvents = 100;

    for (const auto& event : eventstream) {
      auto result = sim.processEvent(event);
      count++;

      if (count >= maxEvents) {
        break;
      }
    }

    std::cout << "Processed " << count << " events" << std::endl;

    // Display book state
    std::cout << "\nOrder Book State after " << count << " events:"
              << std::endl;
    displayBook(sim, std::cout);

  } catch (const std::exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    std::cerr << "Note: HISTORICAL mode requires LOBSTER CSV files"
              << std::endl;
  }
}

// Example 3: Market order rejection (no liquidity)
void marketOrderRejectionExample() {
  std::cout << "\n========================================" << std::endl;
  std::cout << "MARKET ORDER REJECTION EXAMPLE" << std::endl;
  std::cout << "========================================\n" << std::endl;

  constexpr int N = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;

  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> sim;

  // Start STP feed
  sim.startSTPFeed(10001);

  std::cout << ">> User Input: market,100,0,B,user1" << std::endl;
  std::cout << "   (Attempting market buy on empty book)" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds1 = sim.processLiveOrderWithFeeds("market,100,0,B,user1");
  feeds1.print(std::cout);
  std::cout << std::endl;

  // Now add liquidity and retry
  std::cout << ">> User Input: limit,200,58000000,S,maker" << std::endl;
  std::cout << "   (Adding 200 shares of ask liquidity)" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds2 = sim.processLiveOrderWithFeeds("limit,200,58000000,S,maker");
  feeds2.print(std::cout);
  std::cout << std::endl;

  std::cout << ">> User Input: market,100,0,B,taker" << std::endl;
  std::cout << "   (Market buy should consume 100 of the 200 available)" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds3 = sim.processLiveOrderWithFeeds("market,100,0,B,taker");
  feeds3.print(std::cout);
  std::cout << std::endl;

  std::cout << "\nBook should show 100 shares remaining on ask side:" << std::endl;
  displayBook(sim, std::cout);

  // Verify: Check ask size at price 58000000
  auto askSize = sim.sizeAtPrice(58000000, false);
  if (askSize.has_value() && *askSize == 100) {
    std::cout << "✓ PASS: Ask side has correct size (100 shares)" << std::endl;
  } else {
    std::cout << "✗ FAIL: Ask side has incorrect size (expected 100, got "
              << (askSize.has_value() ? std::to_string(*askSize) : "none") << ")" << std::endl;
  }

  sim.stopSTPFeed();
}

// Example 4: Limit order partial fill
void partialFillExample() {
  std::cout << "\n========================================" << std::endl;
  std::cout << "PARTIAL FILL EXAMPLE" << std::endl;
  std::cout << "========================================\n" << std::endl;

  constexpr int N = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;

  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> sim;

  // Start STP feed
  sim.startSTPFeed(10001);

  std::cout << ">> User Input: limit,50,57950000,S,maker" << std::endl;
  std::cout << "   (Add 50 shares sell at 5795.00)" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds1 = sim.processLiveOrderWithFeeds("limit,50,57950000,S,maker");
  feeds1.print(std::cout);
  std::cout << std::endl;

  std::cout << ">> User Input: limit,200,57950000,B,taker" << std::endl;
  std::cout << "   (Aggressive buy for 200 shares at same price - should cross!)" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds2 = sim.processLiveOrderWithFeeds("limit,200,57950000,B,taker");
  feeds2.print(std::cout);
  std::cout << std::endl;

  displayBook(sim, std::cout);

  sim.stopSTPFeed();
}

// Example 5: Market order execution tests
void marketOrderExecutionTests() {
  std::cout << "\n========================================" << std::endl;
  std::cout << "MARKET ORDER EXECUTION TESTS" << std::endl;
  std::cout << "========================================\n" << std::endl;

  constexpr int N = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;

  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> sim;

  // Start STP feed
  sim.startSTPFeed(10001);

  std::cout << "Test 1: Market BUY removes from ASK side" << std::endl;
  std::cout << "----------------------------------------" << std::endl;

  std::cout << ">> User Input: limit,300,58000000,S,seller1" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds1 = sim.processLiveOrderWithFeeds("limit,300,58000000,S,seller1");
  feeds1.print(std::cout);

  std::cout << "\nBook after adding 300 ask:" << std::endl;
  displayBook(sim, std::cout);

  std::cout << "\n>> User Input: market,150,0,B,buyer1" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds2 = sim.processLiveOrderWithFeeds("market,150,0,B,buyer1");
  feeds2.print(std::cout);
  std::cout << "\nBook after market buy 150:" << std::endl;
  displayBook(sim, std::cout);

  auto askSize1 = sim.sizeAtPrice(58000000, false);
  if (askSize1.has_value() && *askSize1 == 150) {
    std::cout << "✓ PASS: 150 shares remaining on ask" << std::endl;
  } else {
    std::cout << "✗ FAIL: Expected 150, got "
              << (askSize1.has_value() ? std::to_string(*askSize1) : "none") << std::endl;
  }

  std::cout << "\nTest 2: Market SELL removes from BID side" << std::endl;
  std::cout << "----------------------------------------" << std::endl;

  std::cout << ">> User Input: limit,400,57900000,B,buyer2" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds3 = sim.processLiveOrderWithFeeds("limit,400,57900000,B,buyer2");
  feeds3.print(std::cout);

  std::cout << "\nBook after adding 400 bid:" << std::endl;
  displayBook(sim, std::cout);

  std::cout << "\n>> User Input: market,250,0,S,seller2" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds4 = sim.processLiveOrderWithFeeds("market,250,0,S,seller2");
  feeds4.print(std::cout);
  std::cout << "\nBook after market sell 250:" << std::endl;
  displayBook(sim, std::cout);

  auto bidSize1 = sim.sizeAtPrice(57900000, true);
  if (bidSize1.has_value() && *bidSize1 == 150) {
    std::cout << "✓ PASS: 150 shares remaining on bid" << std::endl;
  } else {
    std::cout << "✗ FAIL: Expected 150, got "
              << (bidSize1.has_value() ? std::to_string(*bidSize1) : "none") << std::endl;
  }

  std::cout << "\nTest 3: Market order consumes multiple levels" << std::endl;
  std::cout << "----------------------------------------" << std::endl;
  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> sim2;

  std::cout << ">> User Input: limit,100,58100000,S,s1" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds5 = sim2.processLiveOrderWithFeeds("limit,100,58100000,S,s1");
  feeds5.print(std::cout);

  std::cout << "\n>> User Input: limit,100,58200000,S,s2" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds6 = sim2.processLiveOrderWithFeeds("limit,100,58200000,S,s2");
  feeds6.print(std::cout);

  std::cout << "\n>> User Input: limit,100,58300000,S,s3" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds7 = sim2.processLiveOrderWithFeeds("limit,100,58300000,S,s3");
  feeds7.print(std::cout);

  std::cout << "\nBook with 3 ask levels (100 each):" << std::endl;
  displayBook(sim2, std::cout);

  std::cout << "\n>> User Input: market,250,0,B,buyer3" << std::endl;
  std::cout << "   (Should walk through multiple price levels)" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds8 = sim2.processLiveOrderWithFeeds("market,250,0,B,buyer3");
  feeds8.print(std::cout);
  std::cout << "\nBook after market buy 250 (consumed first 2 levels + 50 from third):" << std::endl;
  displayBook(sim2, std::cout);

  auto ask1 = sim2.sizeAtPrice(58100000, false);
  auto ask2 = sim2.sizeAtPrice(58200000, false);
  auto ask3 = sim2.sizeAtPrice(58300000, false);

  bool test3Pass = (!ask1.has_value() || *ask1 == 0) &&
                   (!ask2.has_value() || *ask2 == 0) &&
                   (ask3.has_value() && *ask3 == 50);

  if (test3Pass) {
    std::cout << "✓ PASS: First two levels consumed, 50 remaining on third" << std::endl;
  } else {
    std::cout << "✗ FAIL: Incorrect consumption pattern" << std::endl;
  }

  std::cout << "\nTest 4: Complete consumption of liquidity" << std::endl;
  std::cout << "----------------------------------------" << std::endl;
  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> sim3;

  std::cout << ">> User Input: limit,200,57950000,S,seller" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds9 = sim3.processLiveOrderWithFeeds("limit,200,57950000,S,seller");
  feeds9.print(std::cout);

  std::cout << "\nBook with 200 ask:" << std::endl;
  displayBook(sim3, std::cout);

  std::cout << "\n>> User Input: market,200,0,B,buyer" << std::endl;
  std::cout << "   Exchange Response:" << std::endl;
  auto feeds10 = sim3.processLiveOrderWithFeeds("market,200,0,B,buyer");
  feeds10.print(std::cout);
  std::cout << "\nBook after market buy 200 (should be empty):" << std::endl;
  displayBook(sim3, std::cout);

  auto finalAsk = sim3.getBestAskPrice();
  if (!finalAsk.has_value()) {
    std::cout << "✓ PASS: Ask side completely empty" << std::endl;
  } else {
    std::cout << "✗ FAIL: Ask side should be empty" << std::endl;
  }

  std::cout << "\n========================================" << std::endl;
  std::cout << "ALL MARKET ORDER TESTS COMPLETE" << std::endl;
  std::cout << "========================================\n" << std::endl;

  sim.stopSTPFeed();
}

int main(int argc, char** argv) {
  std::cout << "\n" << std::endl;
  std::cout << "============================================" << std::endl;
  std::cout << "  EXCHANGE SIMULATOR EXAMPLES" << std::endl;
  std::cout << "============================================\n" << std::endl;

  // Run examples
  liveModeExample();
  marketOrderRejectionExample();
  partialFillExample();
  marketOrderExecutionTests();

  // Only run HISTORICAL mode if file exists
  if (argc > 1 || boost::filesystem::exists("GOOG_message_short.csv")) {
    historicalModeExample();
  } else {
    std::cout << "\n========================================" << std::endl;
    std::cout << "HISTORICAL MODE EXAMPLE SKIPPED" << std::endl;
    std::cout << "(Requires GOOG_message_short.csv)" << std::endl;
    std::cout << "========================================\n" << std::endl;
  }

  std::cout << "\n============================================" << std::endl;
  std::cout << "  ALL EXAMPLES COMPLETE" << std::endl;
  std::cout << "============================================\n" << std::endl;

  return 0;
}
