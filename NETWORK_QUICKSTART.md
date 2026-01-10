# Network-Enabled Exchange - Quick Start Guide

The Exchange Simulator now has full TCP/IP networking support with two feeds:

- **Port 10000** - OrderHandler (submit orders, receive responses)
- **Port 10001** - STP Feed (receive trade broadcasts)

## Simple 3-Terminal Demo

This is the clearest way to see how it works:

### Terminal 1: Start Exchange Server

```bash
./build/bin/exchange_server
```

You'll see:
```
============================================
     EXCHANGE SIMULATOR - LIVE MODE
============================================

Starting network feeds...
  OrderHandler: Port 10000 (order submission)
  STP Feed:     Port 10001 (trade broadcast)

[OrderHandler] TCP server started on port 10000
[STP] TCP server started on port 10001

============================================
  Exchange is running!
============================================

Clients can connect to:
  • Port 10000 - Submit orders
  • Port 10001 - Receive trade feed

Press Ctrl+C to stop the exchange...
```

### Terminal 2: Connect Order Client

```bash
./build/bin/order_client
```

Now submit some orders:
```
Connected! Enter orders (or 'quit' to exit):

Format: orderType,size,price,side,user
Example: limit,100,58000000,S,trader1
Example: market,50,0,B,trader2

>> limit,200,58000000,S,maker1
<< ACK,200,58000000

>> market,75,0,B,taker1
<< FILL,75,58000000

>> limit,100,57950000,B,maker2
<< ACK,100,57950000

>> market,50,0,S,taker2
<< FILL,50,57950000
```

### Terminal 3: Monitor STP Feed (Optional)

```bash
./build/bin/stp_client
```

You'll see all trades:
```
Connected! Listening for STP messages...

[STP] TRADE,75,58000000,BUY
[STP] TRADE,50,57950000,SELL
```

---

## Message Formats

### OrderHandler (Port 10000)

**Client Sends:**
```
orderType,size,price,side,user
```

Examples:
- `limit,100,58000000,S,trader1` - Limit sell 100 @ $5800
- `market,50,0,B,trader2` - Market buy 50 shares
- `limit,200,57950000,B,trader3` - Limit buy 200 @ $5795

**Exchange Responds:**
```
ACK,<size>,<price>                      - Order accepted
FILL,<size>,<price>                     - Complete fill
PARTIAL_FILL,<size>,<price>,<remainder> - Partial fill
REJECT,<reason>                         - Order rejected
```

Examples:
- `ACK,100,58000000` - Order posted to book
- `FILL,50,58000000` - 50 shares filled @ $5800
- `PARTIAL_FILL,75,58000000,125` - 75 filled, 125 posted
- `REJECT,No liquidity on ask side` - Order rejected

### STP Feed (Port 10001)

**Exchange Broadcasts:**
```
TRADE,<size>,<price>,<side>
```

Examples:
- `TRADE,50,58000000,BUY` - 50 shares bought @ $5800
- `TRADE,100,57950000,SELL` - 100 shares sold @ $5795

---

## Multiple Clients

You can connect multiple order clients and STP clients simultaneously:

```bash
# Terminal 1: Exchange
./build/bin/exchange_server

# Terminal 2: Trader 1
./build/bin/order_client

# Terminal 3: Trader 2
./build/bin/order_client

# Terminal 4: STP Monitor 1
./build/bin/stp_client

# Terminal 5: STP Monitor 2
./build/bin/stp_client
```

All clients receive all relevant messages.

---

## Using Standard Unix Tools

You can also use `nc` or `telnet`:

### Submit Orders with netcat

```bash
nc localhost 10000
limit,100,58000000,S,trader1
ACK,100,58000000
market,50,0,B,trader2
FILL,50,58000000
```

### Monitor STP Feed with netcat

```bash
nc localhost 10001
TRADE,50,58000000,BUY
TRADE,100,57950000,SELL
```

---

## Example Trading Session

```bash
# Terminal 1: Start exchange
$ ./build/bin/exchange_server
[OrderHandler] TCP server started on port 10000
[STP] TCP server started on port 10001

# Terminal 2: Trader makes market
$ ./build/bin/order_client
>> limit,500,58000000,S,marketmaker
<< ACK,500,58000000

>> limit,500,57950000,B,marketmaker
<< ACK,500,57950000

# Terminal 3: Another trader crosses the spread
$ ./build/bin/order_client
>> market,200,0,B,trader1
<< FILL,200,58000000

>> limit,300,57975000,B,trader1
<< ACK,300,57975000

# Terminal 4: Monitor sees the trade
$ ./build/bin/stp_client
[STP] TRADE,200,58000000,BUY
```

---

## Custom Ports

Start exchange on different ports:

```bash
./build/bin/exchange_server 20000 20001
```

Connect clients:

```bash
./build/bin/order_client 127.0.0.1 20000
./build/bin/stp_client 127.0.0.1 20001
```

---

## Troubleshooting

### "Connection failed" Error

**Problem:** Exchange is not running.

**Solution:** Start the exchange server first in Terminal 1, then connect clients.

### "Port already in use" Error

**Problem:** Another process is using the port.

**Solution:**
```bash
# Kill process on port 10000
lsof -ti:10000 | xargs kill -9

# Or use different ports
./build/bin/exchange_server 10002 10003
```

### Orders Not Executing

**Problem:** No liquidity on the opposite side.

**Check:**
- For market **BUY** orders, there must be **SELL** orders (asks) on the book
- For market **SELL** orders, there must be **BUY** orders (bids) on the book
- Add liquidity first with limit orders, then send market orders

---

## Architecture Summary

```
┌─────────────────────────────────────┐
│    Exchange Server (LIVE MODE)      │
│                                     │
│  Port 10000  ←  OrderHandler        │
│  Port 10001  →  STP Feed            │
└─────────────────────────────────────┘
         ↑                    ↓
    Orders                 Trades
         │                    │
    ┌────┴────────────────────┴────┐
    │                               │
    │     Multiple Clients          │
    │                               │
    │  • Traders (send orders)      │
    │  • Monitors (watch trades)    │
    │  • Algorithms (both)          │
    └───────────────────────────────┘
```

---

## API Summary (C++)

```cpp
// Create exchange in LIVE mode
ExchangeSimulator<BidContainer, AskContainer, SimulatorMode::LIVE> exchange;

// Start both feeds
exchange.startNetworkFeeds();  // Defaults: 10000, 10001

// Or start individually
exchange.startOrderHandlerFeed(10000);
exchange.startSTPFeed(10001);

// Stop everything
exchange.stopNetworkFeeds();
```

---

## Next Steps

- See `TCP_FEEDS_README.md` for detailed technical documentation
- Check `exchange_server.cpp` for server implementation
- Review `order_client_example.cpp` for client code
- Explore building your own custom clients

The exchange is now ready for distributed trading system development! 🚀
