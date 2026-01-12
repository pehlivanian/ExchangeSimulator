#include "exchange_simulator.hpp"
#include "forwardlistadaptor.hpp"

#include <iostream>
#include <csignal>
#include <atomic>
#include <thread>
#include <chrono>

using namespace Exchange;

// Global flag for clean shutdown
std::atomic<bool> running(true);

void signalHandler(int signum) {
  std::cout << "\n\nShutdown signal received (" << signum << ")" << std::endl;
  running = false;
}

int main(int argc, char** argv) {
  // Parse command line arguments
  int orderPort = 10000;
  int stpPort = 10001;

  if (argc > 1) {
    orderPort = std::atoi(argv[1]);
  }
  if (argc > 2) {
    stpPort = std::atoi(argv[2]);
  }

  std::cout << "\n============================================" << std::endl;
  std::cout << "     EXCHANGE SIMULATOR - LIVE MODE" << std::endl;
  std::cout << "============================================\n" << std::endl;

  // Create exchange simulator
  constexpr int N = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;

  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> exchange;

  // Set up signal handlers for clean shutdown
  signal(SIGINT, signalHandler);
  signal(SIGTERM, signalHandler);

  // Start network feeds
  std::cout << "Starting network feeds..." << std::endl;
  std::cout << "  OrderHandler: Port " << orderPort << " (order submission)" << std::endl;
  std::cout << "  STP Feed:     Port " << stpPort << " (trade broadcast)" << std::endl;
  std::cout << std::endl;

  if (!exchange.startOrderHandlerFeed(orderPort)) {
    std::cerr << "Failed to start OrderHandler feed" << std::endl;
    return 1;
  }

  if (!exchange.startSTPFeed(stpPort)) {
    std::cerr << "Failed to start STP feed" << std::endl;
    exchange.stopOrderHandlerFeed();
    return 1;
  }

  std::cout << "============================================" << std::endl;
  std::cout << "  Exchange is running!" << std::endl;
  std::cout << "============================================\n" << std::endl;

  std::cout << "Clients can connect to:" << std::endl;
  std::cout << "  • Port " << orderPort << " - Submit orders" << std::endl;
  std::cout << "  • Port " << stpPort << " - Receive trade feed\n" << std::endl;

  std::cout << "Example commands:" << std::endl;
  std::cout << "  Order Client: ./build/bin/order_client" << std::endl;
  std::cout << "  STP Client:   ./build/bin/stp_client\n" << std::endl;

  std::cout << "Press Ctrl+C to stop the exchange...\n" << std::endl;

  // Main loop - just wait for shutdown signal
  while (running) {
    std::this_thread::sleep_for(std::chrono::seconds(1));

    // Periodically show connection status
    static int counter = 0;
    counter++;

    // Print book snapshot after 4 seconds (after maker posts orders, before trader starts)
    if (counter == 4) {
      std::cout << "\n" << std::string(50, '=') << std::endl;
      std::cout << "ORDER BOOK STATE (after Market Maker posts orders)" << std::endl;
      std::cout << std::string(50, '=') << std::endl;
      exchange.printBook(std::cout, 10);  // Show up to 10 levels
    }

    // Print book snapshot after 8 seconds (after aggressive trader finishes)
    if (counter == 8) {
      std::cout << "\n" << std::string(50, '=') << std::endl;
      std::cout << "ORDER BOOK STATE (after Aggressive Trader)" << std::endl;
      std::cout << std::string(50, '=') << std::endl;
      exchange.printBook(std::cout, 10);  // Show up to 10 levels
    }

    if (counter % 30 == 0) {
      int orderClients = exchange.getOrderHandlerClientCount();
      int stpClients = exchange.getStpClientCount();
      std::cout << "[Status] Connected clients - OrderHandler: " << orderClients
                << ", STP: " << stpClients << std::endl;
    }
  }

  std::cout << "\nShutting down exchange..." << std::endl;
  exchange.stopNetworkFeeds();

  std::cout << "Exchange stopped." << std::endl;
  return 0;
}
