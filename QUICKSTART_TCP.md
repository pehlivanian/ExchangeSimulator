# Quick Start Guide: TCP/IP STP Feed

## Option 1: Automated Demo (Easiest)

Run the automated demonstration script:

```bash
./demo_stp_feed.sh
```

This will:
1. Start the STP client in the background
2. Run the exchange simulator
3. Show trades being broadcast over TCP
4. Display what the client received

---

## Option 2: Manual Two-Terminal Setup

This shows the real-world usage where the exchange and client run separately.

### Terminal 1: Start Exchange Simulator

```bash
# Run the exchange simulator
./build/bin/exchange_simulator_demo
```

You'll see:
```
[STP] TCP server started on port 10001
STP Feed: Broadcasting trades on TCP port 10001

Processing LIVE orders (Three-Feed Architecture):

>> User Input: limit,100,57940000,B,alice
   Exchange Response:
[OrderHandler] ACK: Order accepted, 100 shares @ $5794
[MarketData] INSERT: OrderID=1000, Size=100, Price=$5794, Side=BID

>> User Input: limit,50,57950000,B,charlie
   Exchange Response:
[OrderHandler] FILL: Complete fill, 50 shares @ $5795
[STP] TRADE: 50 shares @ $5795 (Aggressor: BUY)
```

### Terminal 2: Connect STP Client

```bash
# Connect to the STP feed
./build/bin/stp_client 127.0.0.1 10001
```

You'll see:
```
Connecting to STP feed at 127.0.0.1:10001...
[STP] New client connected from 127.0.0.1 (socket 5)
Connected! Listening for STP messages...

TRADE,50,57950000,BUY
TRADE,25,57940000,SELL
TRADE,50,57950000,BUY
...
```

---

## Option 3: Using Standard Unix Tools

### Using netcat

Terminal 1:
```bash
./build/bin/exchange_simulator_demo
```

Terminal 2:
```bash
nc localhost 10001
```

### Using telnet

Terminal 1:
```bash
./build/bin/exchange_simulator_demo
```

Terminal 2:
```bash
telnet localhost 10001
```

---

## Message Format

Each trade message has the format:
```
TRADE,<size>,<price>,<side>
```

**Example:**
```
TRADE,100,58000000,BUY    → 100 shares bought at $5800.00
TRADE,50,57950000,SELL    → 50 shares sold at $5795.00
```

**Price Conversion:**
The price is in integer format. Divide by 10000 to get the decimal price:
- `58000000 / 10000 = 5800.00`
- `57950000 / 10000 = 5795.00`

---

## Troubleshooting

### "Connection failed" Error

**Problem:** The STP client can't connect to port 10001.

**Solution:** Make sure the exchange simulator is running FIRST:
1. Start exchange simulator in Terminal 1
2. Wait for message: `[STP] TCP server started on port 10001`
3. Then start client in Terminal 2

### "Port already in use" Error

**Problem:** Another process is using port 10001.

**Solution:** Kill the process:
```bash
lsof -ti:10001 | xargs kill -9
```

Or use a different port in your code:
```cpp
sim.startSTPFeed(10002);  // Use port 10002 instead
```

### No Messages Appearing

**Problem:** Client is connected but not receiving messages.

**Solution:** The exchange needs to process orders that generate trades:
- Non-crossing limit orders → No trade (no STP message)
- Market orders → Trade (STP message broadcast)
- Crossing limit orders → Trade (STP message broadcast)

---

## Example Session

```bash
# Terminal 1
$ ./build/bin/exchange_simulator_demo
[STP] TCP server started on port 10001

>> User Input: limit,100,58000000,S,maker
[OrderHandler] ACK: Order accepted, 100 shares @ $5800
[MarketData] INSERT: OrderID=1000, Size=100, Price=$5800, Side=ASK

>> User Input: market,50,0,B,taker
[OrderHandler] FILL: Complete fill, 50 shares @ $5800
[STP] TRADE: 50 shares @ $5800 (Aggressor: BUY)
```

```bash
# Terminal 2
$ ./build/bin/stp_client 127.0.0.1 10001
Connecting to STP feed at 127.0.0.1:10001...
Connected! Listening for STP messages...

TRADE,50,58000000,BUY
```

---

## Building From Scratch

If the binaries don't exist:

```bash
cmake --build build
```

This creates:
- `build/bin/exchange_simulator_demo` - Exchange simulator
- `build/bin/stp_client` - STP feed client

---

## Next Steps

- See `TCP_FEEDS_README.md` for detailed documentation
- Check `exchange_simulator_example.cpp` for API usage examples
- Modify the demo to test your own trading scenarios
