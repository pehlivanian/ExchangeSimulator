#include <gtest/gtest.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <chrono>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#include "exchange_simulator.hpp"
#include "forwardlistadaptor.hpp"

using namespace Exchange;

// ============================================================================
// Helper: Simple TCP client for integration testing
// ============================================================================

class OrderClient {
 public:
  OrderClient() : socket_(-1), connected_(false) {}
  ~OrderClient() { disconnect(); }

  bool connect(int port, int maxRetries = 10) {
    for (int i = 0; i < maxRetries; i++) {
      socket_ = socket(AF_INET, SOCK_STREAM, 0);
      if (socket_ < 0) continue;

      struct sockaddr_in addr;
      addr.sin_family = AF_INET;
      addr.sin_port = htons(port);
      inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

      if (::connect(socket_, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
        connected_ = true;
        return true;
      }

      close(socket_);
      socket_ = -1;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
  }

  void disconnect() {
    if (socket_ >= 0) {
      close(socket_);
      socket_ = -1;
      connected_ = false;
    }
  }

  std::string sendOrder(const std::string& order, int timeoutMs = 2000) {
    if (!connected_) return "";

    std::string msg = order + "\n";
    send(socket_, msg.c_str(), msg.length(), MSG_NOSIGNAL);

    // Read response
    return readResponse(timeoutMs);
  }

  std::string readResponse(int timeoutMs = 2000) {
    if (!connected_) return "";

    struct timeval tv;
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    char buffer[4096];
    ssize_t n = recv(socket_, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) return "";
    buffer[n] = '\0';
    return std::string(buffer);
  }

  // Read async messages (e.g., passive fills) with short timeout
  std::string readAsync(int timeoutMs = 500) {
    return readResponse(timeoutMs);
  }

  bool isConnected() const { return connected_; }

 private:
  int socket_;
  bool connected_;
};

// ============================================================================
// Helper: Simple TCP client for STP feed
// ============================================================================

class STPClient {
 public:
  STPClient() : socket_(-1), connected_(false) {}
  ~STPClient() { disconnect(); }

  bool connect(int port, int maxRetries = 10) {
    for (int i = 0; i < maxRetries; i++) {
      socket_ = socket(AF_INET, SOCK_STREAM, 0);
      if (socket_ < 0) continue;

      struct sockaddr_in addr;
      addr.sin_family = AF_INET;
      addr.sin_port = htons(port);
      inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

      if (::connect(socket_, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
        connected_ = true;
        return true;
      }

      close(socket_);
      socket_ = -1;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
  }

  void disconnect() {
    if (socket_ >= 0) {
      close(socket_);
      socket_ = -1;
      connected_ = false;
    }
  }

  std::string readTrade(int timeoutMs = 2000) {
    if (!connected_) return "";

    struct timeval tv;
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    char buffer[4096];
    ssize_t n = recv(socket_, buffer, sizeof(buffer) - 1, 0);
    if (n <= 0) return "";
    buffer[n] = '\0';
    return std::string(buffer);
  }

 private:
  int socket_;
  bool connected_;
};

// ============================================================================
// Integration Test Fixture
// ============================================================================

class IntegrationTest : public ::testing::Test {
 protected:
  static constexpr int N = 10;
  using BidContainer = ForwardListAdaptor<std::greater<Message::order>, N>;
  using AskContainer = ForwardListAdaptor<std::less<Message::order>, N>;
  using SimType = ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE>;

  // Use random ports to avoid conflicts
  int orderPort_;
  int stpPort_;

  void SetUp() override {
    // Use ports in ephemeral range to avoid conflicts
    static int portCounter = 0;
    orderPort_ = 30000 + (portCounter++ * 2);
    stpPort_ = orderPort_ + 1;

    sim = std::make_unique<SimType>();
  }

  void TearDown() override {
    sim->stopNetworkFeeds();
    // Give sockets time to clean up
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }

  void startServer() {
    sim->startNetworkFeeds(orderPort_, stpPort_);
    // Give server time to start
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }

  std::unique_ptr<SimType> sim;
};

// ============================================================================
// Basic Order Tests (via TCP)
// ============================================================================

TEST_F(IntegrationTest, ConnectAndSubmitOrder) {
  startServer();

  OrderClient client;
  ASSERT_TRUE(client.connect(orderPort_));

  std::string response = client.sendOrder("limit,100,50000000,B,trader1");
  EXPECT_NE(response.find("ACK"), std::string::npos);
}

TEST_F(IntegrationTest, LimitOrderAck) {
  startServer();

  OrderClient client;
  ASSERT_TRUE(client.connect(orderPort_));

  std::string response = client.sendOrder("limit,100,50000000,B,trader1");
  EXPECT_NE(response.find("ACK"), std::string::npos);
  EXPECT_NE(response.find("100"), std::string::npos);
  EXPECT_NE(response.find("50000000"), std::string::npos);
}

TEST_F(IntegrationTest, MarketOrderNoLiquidity) {
  startServer();

  OrderClient client;
  ASSERT_TRUE(client.connect(orderPort_));

  std::string response = client.sendOrder("market,100,0,B,trader1");
  EXPECT_NE(response.find("REJECT"), std::string::npos);
}

TEST_F(IntegrationTest, InvalidOrderRejected) {
  startServer();

  OrderClient client;
  ASSERT_TRUE(client.connect(orderPort_));

  std::string response = client.sendOrder("stop,100,50000000,B,trader1");
  EXPECT_NE(response.find("REJECT"), std::string::npos);
}

// ============================================================================
// Crossing Tests (via TCP)
// ============================================================================

TEST_F(IntegrationTest, LimitOrderCrossing) {
  startServer();

  OrderClient buyer, seller;
  ASSERT_TRUE(buyer.connect(orderPort_));
  ASSERT_TRUE(seller.connect(orderPort_));

  // Seller places limit order
  std::string ack = seller.sendOrder("limit,100,50000000,S,seller");
  EXPECT_NE(ack.find("ACK"), std::string::npos);

  // Buyer places crossing order
  std::string fill = buyer.sendOrder("limit,100,50000000,B,buyer");
  EXPECT_NE(fill.find("FILL"), std::string::npos);
}

// ============================================================================
// Market Order Tests (via TCP)
// ============================================================================

TEST_F(IntegrationTest, MarketOrderFill) {
  startServer();

  OrderClient seller, buyer;
  ASSERT_TRUE(seller.connect(orderPort_));
  ASSERT_TRUE(buyer.connect(orderPort_));

  seller.sendOrder("limit,100,50000000,S,seller");

  std::string response = buyer.sendOrder("market,50,0,B,buyer");
  EXPECT_NE(response.find("FILL"), std::string::npos);
  EXPECT_NE(response.find("50"), std::string::npos);
}

// ============================================================================
// Cancel Tests (via TCP)
// ============================================================================

TEST_F(IntegrationTest, CancelOrder) {
  startServer();

  OrderClient client;
  ASSERT_TRUE(client.connect(orderPort_));

  // Place order
  std::string ack = client.sendOrder("limit,100,50000000,B,trader1");
  EXPECT_NE(ack.find("ACK"), std::string::npos);

  // Extract order ID from ACK response
  // Format: "ACK,orderId,size,price\n"
  std::istringstream iss(ack);
  std::string token;
  std::getline(iss, token, ',');  // ACK
  std::getline(iss, token, ',');  // orderId
  std::string orderId = token;

  // Cancel it
  std::string response = client.sendOrder("cancel," + orderId + ",trader1");
  EXPECT_NE(response.find("CANCEL_ACK"), std::string::npos);
}

// ============================================================================
// Passive Fill Tests (via TCP)
// ============================================================================

TEST_F(IntegrationTest, PassiveFillNotification) {
  startServer();

  OrderClient seller, buyer;
  ASSERT_TRUE(seller.connect(orderPort_));
  ASSERT_TRUE(buyer.connect(orderPort_));

  // Seller places limit order
  std::string ack = seller.sendOrder("limit,100,50000000,S,seller");
  EXPECT_NE(ack.find("ACK"), std::string::npos);

  // Buyer places market order
  buyer.sendOrder("market,50,0,B,buyer");

  // Seller should receive async passive fill notification
  std::string notification = seller.readAsync(1000);
  EXPECT_NE(notification.find("PARTIAL_FILL"), std::string::npos);
}

// ============================================================================
// STP Feed Tests (via TCP)
// ============================================================================

TEST_F(IntegrationTest, STPFeedReceivesTrade) {
  startServer();

  STPClient stpClient;
  ASSERT_TRUE(stpClient.connect(stpPort_));

  // Give STP client time to register
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  OrderClient seller, buyer;
  ASSERT_TRUE(seller.connect(orderPort_));
  ASSERT_TRUE(buyer.connect(orderPort_));

  seller.sendOrder("limit,100,50000000,S,seller");
  buyer.sendOrder("market,50,0,B,buyer");

  // STP client should receive trade notification
  std::string trade = stpClient.readTrade(2000);
  EXPECT_NE(trade.find("TRADE"), std::string::npos);
  EXPECT_NE(trade.find("50"), std::string::npos);
}

// ============================================================================
// Modify Order Tests (via TCP)
// ============================================================================

TEST_F(IntegrationTest, ModifyOrder) {
  startServer();

  OrderClient client;
  ASSERT_TRUE(client.connect(orderPort_));

  // Place order
  std::string ack = client.sendOrder("limit,100,50000000,B,trader1");
  EXPECT_NE(ack.find("ACK"), std::string::npos);

  // Extract order ID
  std::istringstream iss(ack);
  std::string token;
  std::getline(iss, token, ',');  // ACK
  std::getline(iss, token, ',');  // orderId
  std::string orderId = token;

  // Modify it
  std::string response = client.sendOrder("modify," + orderId + ",200,50100000,trader1");
  EXPECT_NE(response.find("MODIFY_ACK"), std::string::npos);
}

// ============================================================================
// Multi-Client Scenarios (via TCP)
// ============================================================================

TEST_F(IntegrationTest, MultipleClientsTrading) {
  startServer();

  OrderClient client1, client2, client3;
  ASSERT_TRUE(client1.connect(orderPort_));
  ASSERT_TRUE(client2.connect(orderPort_));
  ASSERT_TRUE(client3.connect(orderPort_));

  // Client 1 sells
  client1.sendOrder("limit,100,50000000,S,seller1");
  // Client 2 sells
  client2.sendOrder("limit,100,50100000,S,seller2");
  // Client 3 buys through both levels
  std::string response = client3.sendOrder("market,200,0,B,bigbuyer");

  // Should fill at both price levels
  EXPECT_NE(response.find("FILL"), std::string::npos);
}

TEST_F(IntegrationTest, ConcurrentOrderSubmission) {
  startServer();

  const int numClients = 5;
  std::vector<std::unique_ptr<OrderClient>> clients;

  for (int i = 0; i < numClients; i++) {
    auto client = std::make_unique<OrderClient>();
    ASSERT_TRUE(client->connect(orderPort_));
    clients.push_back(std::move(client));
  }

  // All clients submit orders concurrently
  std::vector<std::thread> threads;
  std::vector<std::string> responses(numClients);

  for (int i = 0; i < numClients; i++) {
    threads.emplace_back([&, i]() {
      responses[i] = clients[i]->sendOrder(
          "limit,100," + std::to_string(50000000 + i * 10000) + ",B,client" + std::to_string(i));
    });
  }

  for (auto& t : threads) t.join();

  // All should get ACKs
  for (int i = 0; i < numClients; i++) {
    EXPECT_NE(responses[i].find("ACK"), std::string::npos);
  }
}

// ============================================================================
// Sweep Order Tests
// ============================================================================

TEST_F(IntegrationTest, SweepOrderMultipleLevels) {
  startServer();

  OrderClient seller1, seller2, seller3, buyer;
  ASSERT_TRUE(seller1.connect(orderPort_));
  ASSERT_TRUE(seller2.connect(orderPort_));
  ASSERT_TRUE(seller3.connect(orderPort_));
  ASSERT_TRUE(buyer.connect(orderPort_));

  // Build ask book at multiple levels
  seller1.sendOrder("limit,100,50000000,S,seller1");
  seller2.sendOrder("limit,100,50010000,S,seller2");
  seller3.sendOrder("limit,100,50020000,S,seller3");

  // Buyer sweeps all three levels
  std::string response = buyer.sendOrder("market,300,0,B,sweeper");

  // Count FILLs in response
  int fillCount = 0;
  std::string::size_type pos = 0;
  while ((pos = response.find("FILL", pos)) != std::string::npos) {
    fillCount++;
    pos += 4;
  }
  EXPECT_GE(fillCount, 3);
}

// ============================================================================
// TTL Expiry Tests
// ============================================================================

TEST_F(IntegrationTest, OrderExpiresWithShortTTL) {
  startServer();

  OrderClient client;
  ASSERT_TRUE(client.connect(orderPort_));

  // Place order with 1 second TTL
  std::string ack = client.sendOrder("limit,100,50000000,B,trader1,1");
  EXPECT_NE(ack.find("ACK"), std::string::npos);

  // Wait for expiry (TTL is 1 second, checker runs every 1 second)
  std::this_thread::sleep_for(std::chrono::seconds(3));

  // Read async notification
  std::string notification = client.readAsync(1000);

  // Should receive EXPIRED notification
  // (may or may not arrive depending on timing)
  if (!notification.empty()) {
    EXPECT_NE(notification.find("EXPIRED"), std::string::npos);
  }

  // Verify order is no longer in book
  EXPECT_FALSE(sim->getBestBidPrice().has_value());
}

// ============================================================================
// Partial Fill and Book State Tests
// ============================================================================

TEST_F(IntegrationTest, PartialFillBookAccuracy) {
  startServer();

  OrderClient seller, buyer;
  ASSERT_TRUE(seller.connect(orderPort_));
  ASSERT_TRUE(buyer.connect(orderPort_));

  // Place sell order for 100 shares
  seller.sendOrder("limit,100,50000000,S,seller");

  // Buy only 40 shares
  buyer.sendOrder("market,40,0,B,buyer");

  // Verify book still has 60 shares on ask
  auto bestAskSize = sim->getBestAskSize();
  ASSERT_TRUE(bestAskSize.has_value());
  EXPECT_EQ(*bestAskSize, 60UL);
}

TEST_F(IntegrationTest, ModifyOrderUpdatesBook) {
  startServer();

  OrderClient client;
  ASSERT_TRUE(client.connect(orderPort_));

  // Place order
  std::string ack = client.sendOrder("limit,100,50000000,B,trader1");

  // Extract order ID
  std::istringstream iss(ack);
  std::string token;
  std::getline(iss, token, ',');
  std::getline(iss, token, ',');
  std::string orderId = token;

  // Verify initial state
  EXPECT_EQ(*sim->getBestBidPrice(), 50000000L);

  // Modify price
  client.sendOrder("modify," + orderId + ",100,50100000,trader1");

  // Verify updated state
  EXPECT_EQ(*sim->getBestBidPrice(), 50100000L);
}

// ============================================================================
// Cancel After Fill Tests
// ============================================================================

TEST_F(IntegrationTest, CancelAfterPartialFill) {
  startServer();

  OrderClient seller, buyer;
  ASSERT_TRUE(seller.connect(orderPort_));
  ASSERT_TRUE(buyer.connect(orderPort_));

  // Place sell order for 100 shares
  std::string ack = seller.sendOrder("limit,100,50000000,S,seller");
  std::istringstream iss(ack);
  std::string token;
  std::getline(iss, token, ',');
  std::getline(iss, token, ',');
  std::string orderId = token;

  // Buy 40 shares
  buyer.sendOrder("market,40,0,B,buyer");

  // Read passive fill notification
  seller.readAsync(500);

  // Cancel remainder
  std::string cancelResp = seller.sendOrder("cancel," + orderId + ",seller");
  EXPECT_NE(cancelResp.find("CANCEL_ACK"), std::string::npos);

  // Book should be empty
  EXPECT_FALSE(sim->getBestAskPrice().has_value());
}

TEST_F(IntegrationTest, CancelAfterFullFill) {
  startServer();

  OrderClient seller, buyer;
  ASSERT_TRUE(seller.connect(orderPort_));
  ASSERT_TRUE(buyer.connect(orderPort_));

  // Place sell order for 100 shares
  std::string ack = seller.sendOrder("limit,100,50000000,S,seller");
  std::istringstream iss(ack);
  std::string token;
  std::getline(iss, token, ',');
  std::getline(iss, token, ',');
  std::string orderId = token;

  // Buy all 100 shares
  buyer.sendOrder("market,100,0,B,buyer");

  // Read passive fill notification
  seller.readAsync(500);

  // Try to cancel - should be rejected
  std::string cancelResp = seller.sendOrder("cancel," + orderId + ",seller");
  EXPECT_NE(cancelResp.find("REJECT"), std::string::npos);
}

auto main(int argc, char** argv) -> int {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
