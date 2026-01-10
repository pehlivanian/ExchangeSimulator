# Exchange Simulator - TCP/IP Feed Architecture

The Exchange Simulator now supports network-based feeds using TCP/IP sockets, making it suitable for distributed trading systems.

## Architecture Overview

The simulator implements a **three-feed architecture** with network support:

1. **OrderHandler Feed** - Order acknowledgments (console only)
2. **STP Feed** - Trade feed broadcast over TCP/IP on **port 10001**
3. **MarketData Feed** - Book updates (console only)

## STP Feed (TCP/IP Port 10001)

### Starting the STP Feed

```cpp
#include "exchange_simulator.hpp"

ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> sim;

// Start STP feed on default port (10001)
sim.startSTPFeed();

// Or specify a custom port
sim.startSTPFeed(10002);
```

### Message Format

The STP feed broadcasts trade messages in CSV format over TCP:

```
TRADE,<size>,<price>,<aggressor_side>
```

**Example Messages:**
```
TRADE,50,58000000,BUY
TRADE,100,57950000,SELL
TRADE,250,58100000,BUY
```

**Fields:**
- `size`: Number of shares traded
- `price`: Price in integer format (divide by 10000 for decimal price)
- `aggressor_side`: Either `BUY` or `SELL`

### Connecting to the STP Feed

#### Using the Provided Client

```bash
# Start the exchange simulator (in one terminal)
./build/bin/exchange_simulator_demo

# Connect the STP client (in another terminal)
./build/bin/stp_client 127.0.0.1 10001
```

#### Using netcat

```bash
nc localhost 10001
```

#### Using telnet

```bash
telnet localhost 10001
```

#### Custom Client Example (C++)

```cpp
#include <sys/socket.h>
#include <arpa/inet.h>
#include <iostream>

int main() {
    int sock = socket(AF_INET, SOCK_STREAM, 0);

    struct sockaddr_in server;
    server.sin_family = AF_INET;
    server.sin_port = htons(10001);
    inet_pton(AF_INET, "127.0.0.1", &server.sin_addr);

    connect(sock, (struct sockaddr*)&server, sizeof(server));

    char buffer[4096];
    while (true) {
        int bytes = recv(sock, buffer, sizeof(buffer) - 1, 0);
        if (bytes <= 0) break;
        buffer[bytes] = '\0';
        std::cout << buffer;
    }

    close(sock);
    return 0;
}
```

## Example: Full Workflow

### Terminal 1: Start Exchange Simulator

```bash
cd /home/charles/src/C++/sandbox/ExchangeSimulator
./build/bin/exchange_simulator_demo
```

**Output:**
```
[STP] TCP server started on port 10001
STP Feed: Broadcasting trades on TCP port 10001

>> User Input: limit,100,57940000,B,alice
   Exchange Response:
[OrderHandler] ACK: Order accepted, 100 shares @ $5794
[MarketData] INSERT: OrderID=1000, Size=100, Price=$5794, Side=BID

>> User Input: market,50,0,S,bob
   Exchange Response:
[OrderHandler] FILL: Complete fill, 50 shares @ $5794
[STP] TRADE: 50 shares @ $5794 (Aggressor: SELL)
```

### Terminal 2: Connect STP Client

```bash
./build/bin/stp_client 127.0.0.1 10001
```

**Output:**
```
Connecting to STP feed at 127.0.0.1:10001...
Connected! Listening for STP messages...

[STP] TRADE,50,57940000,SELL
```

## API Reference

### ExchangeSimulator Methods

```cpp
// Start STP feed server
bool startSTPFeed(int port = 10001);

// Stop STP feed server
void stopSTPFeed();

// Check if STP feed is running
bool isStpFeedRunning() const;

// Get number of connected clients
int getStpClientCount() const;
```

### Usage Pattern

```cpp
// Create simulator
ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> sim;

// Start network feeds
if (!sim.startSTPFeed(10001)) {
    std::cerr << "Failed to start STP feed" << std::endl;
    return 1;
}

// Process orders (trades broadcast automatically)
auto feeds = sim.processLiveOrderWithFeeds("market,100,0,B,trader1");

// Stop when done
sim.stopSTPFeed();
```

## Multi-Client Support

The STP feed server supports **multiple simultaneous clients**:

```bash
# Terminal 1: Client 1
./build/bin/stp_client 127.0.0.1 10001

# Terminal 2: Client 2
./build/bin/stp_client 127.0.0.1 10001

# Terminal 3: Client 3
nc localhost 10001
```

All clients receive all trade messages in real-time.

## Technical Details

### Implementation
- **TCP Server**: Non-blocking accept loop with pthread-based threading
- **Protocol**: Line-delimited CSV messages (newline-terminated)
- **Port**: Default 10001 (configurable)
- **Binding**: INADDR_ANY (all network interfaces)
- **Client Detection**: Automatic disconnection detection via send errors

### Performance Considerations
- Messages are broadcast to all clients synchronously
- Failed sends (disconnected clients) are detected and cleaned up
- No authentication or encryption (suitable for trusted networks only)

## Future Enhancements

Planned features for network feeds:

1. **OrderHandler Feed** (TCP) - Order responses over network
2. **MarketData Feed** (TCP) - Book updates over network
3. **Multicast Support** - UDP multicast for high-throughput scenarios
4. **Binary Protocol** - Compact binary message format
5. **Authentication** - Client authentication and authorization
6. **TLS/SSL** - Encrypted connections

## Troubleshooting

### Port Already in Use

```
Failed to bind to port 10001
```

**Solution:** Change the port number or kill the process using port 10001:
```bash
lsof -ti:10001 | xargs kill -9
```

### Connection Refused

```
Connection failed
```

**Solution:** Ensure the exchange simulator is running before connecting clients.

### No Messages Received

**Check:**
1. Exchange simulator is processing orders that generate trades
2. Client is connected to the correct host and port
3. Firewall is not blocking port 10001

## Example Scenarios

### Scenario 1: Market Data Analysis

```bash
# Terminal 1: Run exchange
./build/bin/exchange_simulator_demo

# Terminal 2: Collect trades to file
./build/bin/stp_client 127.0.0.1 10001 > trades.csv

# Analyze trades
awk -F, '{sum+=$2} END {print "Total volume:", sum}' trades.csv
```

### Scenario 2: Real-Time Risk Monitoring

```cpp
// Risk monitor connects to STP feed
TCPClient client("127.0.0.1", 10001);

while (auto message = client.receive()) {
    auto trade = parseTrade(message);
    if (trade.size > POSITION_LIMIT) {
        alert("Large trade detected!");
    }
}
```

---

For questions or issues, see the main README or contact the development team.
