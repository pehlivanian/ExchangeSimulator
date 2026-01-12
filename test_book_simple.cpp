#include "exchange_simulator.hpp"
#include "forwardlistadaptor.hpp"
#include <iostream>

using namespace Exchange;

int main() {
  constexpr int N = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;

  ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> exchange;

  std::cout << "Inserting 4 limit orders..." << std::endl;

  exchange.processInput("limit,200,58000000,S,test");  // Ask at 5800.00
  exchange.processInput("limit,200,57950000,B,test");  // Bid at 5795.00
  exchange.processInput("limit,150,58050000,S,test");  // Ask at 5805.00
  exchange.processInput("limit,150,57900000,B,test");  // Bid at 5790.00

  std::cout << "\nOrder book after insertions:" << std::endl;
  exchange.printBook(std::cout, 10);

  auto snapshot = exchange.getBook();
  std::cout << "\nSnapshot has " << snapshot.bids.size() << " bid levels and "
            << snapshot.asks.size() << " ask levels" << std::endl;

  return 0;
}
