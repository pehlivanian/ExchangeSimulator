#ifndef __TCP_FEED_SERVER_HPP__
#define __TCP_FEED_SERVER_HPP__

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace Exchange {

// Simple TCP server for broadcasting feed messages to multiple clients
class TCPFeedServer {
 public:
  TCPFeedServer(int port, const std::string& feedName)
      : port_(port),
        feedName_(feedName),
        serverSocket_(-1),
        running_(false) {}

  ~TCPFeedServer() { stop(); }

  // Start the server in a background thread
  bool start() {
    if (running_) {
      return true;
    }

    // Create socket
    serverSocket_ = socket(AF_INET, SOCK_STREAM, 0);
    if (serverSocket_ < 0) {
      std::cerr << "[" << feedName_ << "] Failed to create socket" << std::endl;
      return false;
    }

    // Set socket options to reuse address
    int opt = 1;
    if (setsockopt(serverSocket_, SOL_SOCKET, SO_REUSEADDR, &opt,
                   sizeof(opt)) < 0) {
      std::cerr << "[" << feedName_ << "] Failed to set socket options"
                << std::endl;
      close(serverSocket_);
      return false;
    }

    // Bind to port
    struct sockaddr_in address;
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(port_);

    if (bind(serverSocket_, (struct sockaddr*)&address, sizeof(address)) < 0) {
      std::cerr << "[" << feedName_ << "] Failed to bind to port " << port_
                << std::endl;
      close(serverSocket_);
      return false;
    }

    // Listen for connections
    if (listen(serverSocket_, 10) < 0) {
      std::cerr << "[" << feedName_ << "] Failed to listen on port " << port_
                << std::endl;
      close(serverSocket_);
      return false;
    }

    running_ = true;
    acceptThread_ = std::thread(&TCPFeedServer::acceptLoop, this);

    std::cout << "[" << feedName_ << "] TCP server started on port " << port_
              << std::endl;
    return true;
  }

  // Stop the server
  void stop() {
    if (!running_) {
      return;
    }

    running_ = false;

    // Close server socket
    if (serverSocket_ >= 0) {
      shutdown(serverSocket_, SHUT_RDWR);
      close(serverSocket_);
      serverSocket_ = -1;
    }

    // Wait for accept thread
    if (acceptThread_.joinable()) {
      acceptThread_.join();
    }

    // Close all client connections
    {
      std::lock_guard<std::mutex> lock(clientsMutex_);
      for (int client : clients_) {
        close(client);
      }
      clients_.clear();
    }

    std::cout << "[" << feedName_ << "] TCP server stopped" << std::endl;
  }

  // Broadcast a message to all connected clients
  void broadcast(const std::string& message) {
    if (!running_) {
      return;
    }

    std::lock_guard<std::mutex> lock(clientsMutex_);

    // Add newline if not present
    std::string msg = message;
    if (msg.empty() || msg.back() != '\n') {
      msg += '\n';
    }

    // Send to all clients
    std::vector<int> disconnected;
    for (int client : clients_) {
      ssize_t sent = send(client, msg.c_str(), msg.length(), MSG_NOSIGNAL);
      if (sent < 0) {
        // Client disconnected
        disconnected.push_back(client);
      }
    }

    // Remove disconnected clients
    for (int client : disconnected) {
      close(client);
      clients_.erase(std::remove(clients_.begin(), clients_.end(), client),
                     clients_.end());
      std::cout << "[" << feedName_ << "] Client disconnected (socket "
                << client << ")" << std::endl;
    }
  }

  int getPort() const { return port_; }
  std::string getFeedName() const { return feedName_; }
  int getClientCount() const {
    std::lock_guard<std::mutex> lock(clientsMutex_);
    return clients_.size();
  }

 private:
  void acceptLoop() {
    while (running_) {
      struct sockaddr_in clientAddress;
      socklen_t clientLen = sizeof(clientAddress);

      int clientSocket =
          accept(serverSocket_, (struct sockaddr*)&clientAddress, &clientLen);

      if (clientSocket < 0) {
        if (running_) {
          std::cerr << "[" << feedName_ << "] Accept failed" << std::endl;
        }
        continue;
      }

      // Add client to list
      {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        clients_.push_back(clientSocket);
        std::cout << "[" << feedName_ << "] New client connected from "
                  << inet_ntoa(clientAddress.sin_addr) << " (socket "
                  << clientSocket << ")" << std::endl;
      }
    }
  }

  int port_;
  std::string feedName_;
  int serverSocket_;
  bool running_;
  std::thread acceptThread_;

  mutable std::mutex clientsMutex_;
  std::vector<int> clients_;
};

}  // namespace Exchange

#endif  // __TCP_FEED_SERVER_HPP__
