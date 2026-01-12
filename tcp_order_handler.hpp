#ifndef __TCP_ORDER_HANDLER_HPP__
#define __TCP_ORDER_HANDLER_HPP__

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace Exchange {

// Connection identifier (socket file descriptor)
using ConnectionId = int;

// Callback type for processing orders
// Takes connection ID and order string, returns response string
using OrderCallback = std::function<std::string(ConnectionId, const std::string&)>;

// TCP server for receiving orders and sending responses
class TCPOrderHandler {
 public:
  TCPOrderHandler(int port, OrderCallback callback)
      : port_(port),
        serverSocket_(-1),
        running_(false),
        orderCallback_(callback) {}

  ~TCPOrderHandler() { stop(); }

  // Start the server
  bool start() {
    if (running_) {
      return true;
    }

    // Create socket
    serverSocket_ = socket(AF_INET, SOCK_STREAM, 0);
    if (serverSocket_ < 0) {
      std::cerr << "[OrderHandler] Failed to create socket" << std::endl;
      return false;
    }

    // Set socket options
    int opt = 1;
    if (setsockopt(serverSocket_, SOL_SOCKET, SO_REUSEADDR, &opt,
                   sizeof(opt)) < 0) {
      std::cerr << "[OrderHandler] Failed to set socket options" << std::endl;
      close(serverSocket_);
      return false;
    }

    // Bind to port
    struct sockaddr_in address;
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(port_);

    if (bind(serverSocket_, (struct sockaddr*)&address, sizeof(address)) < 0) {
      std::cerr << "[OrderHandler] Failed to bind to port " << port_
                << std::endl;
      close(serverSocket_);
      return false;
    }

    // Listen for connections
    if (listen(serverSocket_, 10) < 0) {
      std::cerr << "[OrderHandler] Failed to listen on port " << port_
                << std::endl;
      close(serverSocket_);
      return false;
    }

    running_ = true;
    acceptThread_ = std::thread(&TCPOrderHandler::acceptLoop, this);

    std::cout << "[OrderHandler] TCP server started on port " << port_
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

    // Close all client connections and wait for threads
    {
      std::lock_guard<std::mutex> lock(clientsMutex_);
      for (auto& pair : clientThreads_) {
        int socket = pair.first;
        close(socket);
        if (pair.second.joinable()) {
          pair.second.join();
        }
      }
      clientThreads_.clear();
    }

    std::cout << "[OrderHandler] TCP server stopped" << std::endl;
  }

  int getPort() const { return port_; }
  int getClientCount() const {
    std::lock_guard<std::mutex> lock(clientsMutex_);
    return clientThreads_.size();
  }

  // Send async message to a specific connection
  // Returns true if message was sent, false if connection not found
  bool sendAsyncMessage(ConnectionId connId, const std::string& message) {
    std::lock_guard<std::mutex> lock(clientsMutex_);

    // Check if connection still exists
    if (clientThreads_.find(connId) == clientThreads_.end()) {
      return false;
    }

    // Send message to the client
    std::string msg = message;
    if (!msg.empty() && msg.back() != '\n') {
      msg += '\n';
    }

    ssize_t sent = send(connId, msg.c_str(), msg.length(), MSG_NOSIGNAL);
    return sent > 0;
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
          std::cerr << "[OrderHandler] Accept failed" << std::endl;
        }
        continue;
      }

      std::cout << "[OrderHandler] New client connected from "
                << inet_ntoa(clientAddress.sin_addr) << " (socket "
                << clientSocket << ")" << std::endl;

      // Spawn thread to handle this client
      {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        clientThreads_.emplace(
            clientSocket,
            std::thread(&TCPOrderHandler::handleClient, this, clientSocket));
      }
    }
  }

  void handleClient(int clientSocket) {
    char buffer[4096];
    std::string leftover;

    while (running_) {
      ssize_t bytesRead = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);

      if (bytesRead <= 0) {
        // Client disconnected
        break;
      }

      buffer[bytesRead] = '\0';
      leftover += buffer;

      // Process complete lines
      size_t pos;
      while ((pos = leftover.find('\n')) != std::string::npos) {
        std::string line = leftover.substr(0, pos);
        leftover = leftover.substr(pos + 1);

        // Remove carriage return if present
        if (!line.empty() && line.back() == '\r') {
          line.pop_back();
        }

        // Skip empty lines
        if (line.empty()) {
          continue;
        }

        // Process order and get response (pass connection ID)
        std::string response = orderCallback_(clientSocket, line);

        // Send response back to client
        if (!response.empty()) {
          if (response.back() != '\n') {
            response += '\n';
          }
          send(clientSocket, response.c_str(), response.length(),
               MSG_NOSIGNAL);
        }
      }
    }

    close(clientSocket);

    // Remove from client list
    {
      std::lock_guard<std::mutex> lock(clientsMutex_);
      auto it = clientThreads_.find(clientSocket);
      if (it != clientThreads_.end()) {
        it->second.detach();  // Detach before erasing
        clientThreads_.erase(it);
      }
    }

    std::cout << "[OrderHandler] Client disconnected (socket " << clientSocket
              << ")" << std::endl;
  }

  int port_;
  int serverSocket_;
  bool running_;
  std::thread acceptThread_;
  OrderCallback orderCallback_;

  mutable std::mutex clientsMutex_;
  std::map<int, std::thread> clientThreads_;
};

}  // namespace Exchange

#endif  // __TCP_ORDER_HANDLER_HPP__
