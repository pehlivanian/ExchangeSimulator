#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <iostream>
#include <string>

// Simple order submission client for testing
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

  // Read orders from stdin and send to server
  std::string line;
  char buffer[4096];

  while (true) {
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

    // Receive response
    ssize_t bytesRead = recv(sock, buffer, sizeof(buffer) - 1, 0);
    if (bytesRead <= 0) {
      std::cerr << "Connection closed by server" << std::endl;
      break;
    }

    buffer[bytesRead] = '\0';
    std::cout << "<< " << buffer;
  }

  close(sock);
  std::cout << "\nDisconnected." << std::endl;
  return 0;
}
