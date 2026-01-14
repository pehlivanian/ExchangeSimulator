#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

// Order submission client with async message support
// Handles both synchronous responses and async fill notifications (passive fills)

std::atomic<bool> running(true);

// Thread function to continuously read messages from server
void receiveThread(int sock) {
  char buffer[4096];
  std::string leftover;

  while (running) {
    ssize_t bytesRead = recv(sock, buffer, sizeof(buffer) - 1, MSG_DONTWAIT);

    if (bytesRead > 0) {
      buffer[bytesRead] = '\0';
      leftover += buffer;

      // Process complete lines
      size_t pos;
      while ((pos = leftover.find('\n')) != std::string::npos) {
        std::string msg = leftover.substr(0, pos);
        leftover = leftover.substr(pos + 1);

        if (!msg.empty() && msg.back() == '\r') {
          msg.pop_back();
        }

        if (!msg.empty()) {
          std::cout << "<< " << msg << std::endl;
        }
      }
    } else if (bytesRead == 0) {
      // Connection closed
      std::cout << "\nServer closed connection" << std::endl;
      running = false;
      break;
    } else {
      // EAGAIN/EWOULDBLOCK - no data available, sleep briefly
      if (errno != EAGAIN && errno != EWOULDBLOCK) {
        std::cerr << "\nReceive error: " << strerror(errno) << std::endl;
        running = false;
        break;
      }
      usleep(10000);  // 10ms
    }
  }
}

int main(int argc, char** argv) {
  const char* host = argc > 1 ? argv[1] : "127.0.0.1";
  int port = argc > 2 ? std::atoi(argv[2]) : 10000;

  std::cout << "Connecting to OrderHandler at " << host << ":" << port << "..."
            << std::endl;

  // Create socket
  int sock = socket(AF_INET, SOCK_STREAM, 0);
  if (sock < 0) {
    std::cerr << "Failed to create socket" << std::endl;
    return 1;
  }

  // Connect to server
  struct sockaddr_in serverAddr;
  serverAddr.sin_family = AF_INET;
  serverAddr.sin_port = htons(port);

  if (inet_pton(AF_INET, host, &serverAddr.sin_addr) <= 0) {
    std::cerr << "Invalid address" << std::endl;
    close(sock);
    return 1;
  }

  if (connect(sock, (struct sockaddr*)&serverAddr, sizeof(serverAddr)) < 0) {
    std::cerr << "Connection failed - is the exchange running?" << std::endl;
    close(sock);
    return 1;
  }

  std::cout << "Connected! Enter orders (or 'quit' to exit):\n" << std::endl;
  std::cout << "Format: orderType,size,price,side,user" << std::endl;
  std::cout << "Example: limit,100,58000000,S,trader1" << std::endl;
  std::cout << "Example: market,50,0,B,trader2\n" << std::endl;
  std::cout << "NOTE: Connection stays open to receive passive fills\n" << std::endl;

  // Start receive thread for async messages (including passive fills)
  std::thread recvThread(receiveThread, sock);

  // Read orders from stdin and send to server
  std::string line;

  while (running) {
    std::cout << ">> ";
    std::cout.flush();

    if (!std::getline(std::cin, line)) {
      break;
    }

    if (line == "quit" || line == "exit") {
      break;
    }

    if (line.empty()) {
      continue;
    }

    // Echo the order being sent
    std::cout << "   " << line << std::endl;

    // Send order to server
    line += '\n';
    ssize_t sent = send(sock, line.c_str(), line.length(), 0);
    if (sent <= 0) {
      std::cerr << "Send failed - connection lost" << std::endl;
      break;
    }
  }

  running = false;
  close(sock);

  if (recvThread.joinable()) {
    recvThread.join();
  }

  std::cout << "\nDisconnected." << std::endl;
  return 0;
}
