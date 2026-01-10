#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <iostream>
#include <string>

// Simple STP feed client for testing
int main(int argc, char** argv) {
  const char* host = argc > 1 ? argv[1] : "127.0.0.1";
  int port = argc > 2 ? std::atoi(argv[2]) : 10001;

  std::cout << "Connecting to STP feed at " << host << ":" << port << "..."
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
    std::cerr << "Connection failed" << std::endl;
    close(sock);
    return 1;
  }

  std::cout << "Connected! Listening for STP messages...\n" << std::endl;

  // Read messages
  char buffer[4096];
  while (true) {
    ssize_t bytesRead = recv(sock, buffer, sizeof(buffer) - 1, 0);
    if (bytesRead <= 0) {
      std::cout << "\nConnection closed by server" << std::endl;
      break;
    }

    buffer[bytesRead] = '\0';
    std::cout << "[STP] " << buffer;
    std::cout.flush();
  }

  close(sock);
  return 0;
}
