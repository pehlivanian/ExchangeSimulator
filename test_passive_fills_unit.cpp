#include "exchange_simulator.hpp"
#include "forwardlistadaptor.hpp"
#include <iostream>
#include <string>
#include <vector>

using namespace Exchange;

// Simple test for passive fill notifications
int main() {
    std::cout << "=== Passive Fill Unit Test ===" << std::endl;

    // Create exchange
    using BidContainer = ForwardListAdaptor<std::greater<Message::order>, 10>;
    using AskContainer = ForwardListAdaptor<std::less<Message::order>, 10>;
    ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> exchange;

    // Track async messages sent
    std::vector<std::pair<ConnectionId, std::string>> asyncMessages;

    // Set async callback to capture messages
    exchange.setAsyncMessageCallback([&asyncMessages](ConnectionId connId, const std::string& msg) -> bool {
        std::cout << "[ASYNC MSG] ConnId=" << connId << ", Msg=" << msg << std::endl;
        asyncMessages.push_back({connId, msg});
        return true;
    });

    std::cout << "\n1. Maker (connId=100) posts limit sell order..." << std::endl;
    ConnectionId makerConn = 100;
    auto feeds1 = exchange.processLiveOrderWithFeeds(makerConn, "limit,100,58000000,S,maker");

    std::cout << "   Maker receives: ";
    for (const auto& msg : feeds1.orderHandlerMessages) {
        std::cout << "ACK," << msg.orderId << "," << msg.size << "," << msg.price << std::endl;
    }

    std::cout << "\n2. Taker (connId=200) sends market buy order..." << std::endl;
    ConnectionId takerConn = 200;
    auto feeds2 = exchange.processLiveOrderWithFeeds(takerConn, "market,50,0,B,taker");

    std::cout << "   Taker receives: ";
    for (const auto& msg : feeds2.orderHandlerMessages) {
        std::cout << "FILL," << msg.orderId << "," << msg.size << "," << msg.price << std::endl;
    }

    std::cout << "\n3. Check async messages sent to maker..." << std::endl;
    std::cout << "   Total async messages: " << asyncMessages.size() << std::endl;
    for (size_t i = 0; i < asyncMessages.size(); i++) {
        std::cout << "   [" << i << "] ConnId=" << asyncMessages[i].first
                  << ", Msg=" << asyncMessages[i].second << std::endl;
    }

    // Validate
    if (asyncMessages.empty()) {
        std::cout << "\n❌ TEST FAILED: No async messages sent!" << std::endl;
        return 1;
    }

    bool foundMakerFill = false;
    for (const auto& [connId, msg] : asyncMessages) {
        if (connId == makerConn && msg.find("PARTIAL_FILL") != std::string::npos) {
            foundMakerFill = true;
            std::cout << "\n✓ TEST PASSED: Maker received passive fill notification!" << std::endl;
        }
    }

    if (!foundMakerFill) {
        std::cout << "\n❌ TEST FAILED: Maker did not receive passive fill!" << std::endl;
        return 1;
    }

    return 0;
}
