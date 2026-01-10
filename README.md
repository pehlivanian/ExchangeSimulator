# ExchangeSimulator

Exchange Simulator (internal order book manager, matching engine) and accompanying TCP/IP endpoints: STP, OrderHandler, MarketData. For students of IEOR4733.

## Overview

This project contains:
- **Order Book Implementation**: A high-performance limit order book with multiple container adaptors
- **LOBSTER File Parser**: Reads and processes LOBSTER market data files
- **Tests**: Google Test suite for order book functionality

## Project Structure

### Core Order Book Files
- `orderbook.hpp` / `orderbook_impl.hpp` / `orderbook.cpp` - Main order book implementation
- `utils.hpp` - Message types, Book types, LOBSTER parsing utilities
- `eventstream.hpp` - Stream-based LOBSTER file reader
- `tradejournal.hpp` - Order book wrapper with trade journaling

### Container Adaptors
Different data structure implementations for the order book:
- `forwardlistadaptor.hpp` / `forwardlistadaptor_impl.hpp` / `forwardlistadaptor.cpp` - Forward list based implementation
- `orderstatisticstreeadaptor.hpp` / `orderstatisticstreeadaptor_impl.hpp` / `orderstatisticstreeadaptor.cpp` - Order statistics tree implementation
- `priorityqueueadaptor.hpp` / `priorityqueueadaptor_impl.hpp` / `priorityqueueadaptor.cpp` - Priority queue based implementation

### Test Files
- `tests.cpp` - Google Test suite for order book

### Data Files
- `GOOG_2012-06-21_34200000_57600000_message_1.csv` - Full LOBSTER data file for Google
- `GOOG_message_short.csv` - Shorter version for quick testing

## Building

### Prerequisites
- CMake 3.22+
- C++20 compatible compiler (GCC 10+, Clang 12+)
- Boost (filesystem, system, thread, chrono)
- Google Test

### Build Commands

```bash
# Create build directory
mkdir build && cd build

# Configure
cmake ..

# Build
make

# Run demo driver
./bin/driver

# Run driver with custom file and display interval
./bin/driver GOOG_2012-06-21_34200000_57600000_message_1.csv 5000

# Run tests
./tests/tests
```

## Demo Application

The `driver` executable provides an interactive demonstration of the order book processing LOBSTER files.

### Running the Driver

```bash
# Run with default settings (GOOG_message_short.csv, display every 1000 events)
./bin/driver

# Run with full LOBSTER file
./bin/driver GOOG_2012-06-21_34200000_57600000_message_1.csv

# Run with custom display interval (show book every 5000 events)
./bin/driver GOOG_message_short.csv 5000
```

### Driver Features

The driver application:
- Reads LOBSTER format CSV files
- Processes all events through the orderbook
- Displays the orderbook state periodically with:
  - Top 10 price levels (bid and ask sides)
  - Best bid/ask prices and spread
  - Recent trades
  - Event statistics (insertions, cancellations, executions, etc.)
- Pauses for user input between displays
- Shows final summary with performance metrics

### Example Output

```
========== Order Book ==========
    BID SIZE |  BID PRICE |  ASK PRICE |     ASK SIZE
------------------------------------------------------------
         100 |    50.0000 |    50.0100 |          150
          50 |    49.9900 |    50.0200 |           75
          75 |    49.9800 |    50.0300 |          100
================================
Best Bid: $50.0000 | Best Ask: $50.0100
Spread: $0.0100 (2.00 bps)
Midpoint: $50.0050
================================

========== Recent Trades ==========
    SeqNum | Side |     Price |       Size
--------------------------------------------------
      1245 |    B |   50.0100 |         50
      1246 |    S |   50.0100 |         50
===================================

========== Statistics ==========
Total Events:    1000
  Insertions:    450
  Cancellations: 200
  Deletions:     150
  Executions:    150
  Updates:       50
Trades Generated: 300
Rejections:       5
================================
```

## Usage

### Order Book Usage

```cpp
#include "orderbook.hpp"
#include "forwardlistadaptor.hpp"
#include "tradejournal.hpp"

// Create order book with specific container types
using BidContainer = ForwardListAdaptor<std::greater<Message::order>, 10>;
using AskContainer = ForwardListAdaptor<std::less<Message::order>, 10>;
OrderBook<BidContainer, AskContainer> book;

// Process LOBSTER event
Message::eventLOBSTER event = {
    .seqNum_ = 1,
    .time_ = 34200.123,
    .eventType_ = 1,  // Insert
    .orderId_ = 1001234567,
    .size_ = 100,
    .price_ = 500000,  // $50.00 in LOBSTER format
    .direction_ = 'B'  // Buy
};
auto [ack, trades] = book.processEvent(event);

// Query book state
auto bestBid = book.getBestBidPrice();
auto bestAsk = book.getBestAskPrice();
auto snapshot = book.getBook();

// Access specific levels
auto bidSize = book.getBestBidSize();
auto askSize = book.getBestAskSize();
```

### Reading LOBSTER Files

```cpp
#include "eventstream.hpp"

// Create event stream from LOBSTER file
EventStream eventstream("GOOG_2012-06-21_34200000_57600000_message_1.csv");

// Process all events
for (auto event : eventstream) {
    auto result = book.processEvent(event);
    // Handle result...
}
```

### Using Trade Journal

```cpp
#include "tradejournal.hpp"

// Wrap order book with trade journaling
using InnerType = OrderBook<BidContainer, AskContainer>;
TradeJournalerOrderBook<BidContainer, AskContainer> journaledBook(InnerType{});

// Process events - trades are automatically journaled
auto result = journaledBook.processEvent(event);

// Retrieve trade journal
auto journal = journaledBook.get_journal();
auto tradeData = journal.get_store();
```

## LOBSTER File Format

LOBSTER (Limit Order Book System for Terminal Exchange Replay) files contain market data with the following CSV format:

### Message File Format
```
Time,EventType,OrderID,Size,Price,Direction
34200.123456,1,1001234567,100,500000,1
```

Where:
- **Time**: Seconds since midnight with nanosecond precision
- **EventType**:
  - 1 = Submission of a new limit order
  - 2 = Cancellation (partial deletion)
  - 3 = Deletion (total deletion)
  - 4 = Execution of a visible limit order
  - 5 = Execution of a hidden limit order (NOT in visible book)
  - 6 = Cross trade (auction trade, NOT in visible book)
  - 7 = Trading halt indicator
- **OrderID**: Unique order identifier (0 for hidden/cross trades)
- **Size**: Order size in shares
- **Price**: Price in 1/10000 of a dollar (500000 = $50.00)
- **Direction**: 1=Buy (-1=Sell)

### Orderbook File Format
```
AskPrice1,AskSize1,BidPrice1,BidSize1,AskPrice2,AskSize2,BidPrice2,BidSize2,...
```

Each line shows the state of the orderbook AFTER processing the corresponding message. Note that LOBSTER orderbook files typically start with a pre-existing book state before the first message.

### Important Notes on Event Types

- **Type 5 (Hidden Execution)**: These are executions against hidden orders that are NOT in the visible orderbook. Our implementation correctly handles these by generating trade records without modifying the visible book state.

- **Type 6 (Cross Trade)**: Auction or crossing trades that occur outside the continuous orderbook. These also generate trades without affecting the visible book.

- **Type 7 (Trading Halt)**: Indicates a trading halt. No book modification or trades generated.

## Testing

The test suite includes comprehensive tests for:
- Order book operations (insert, cancel, update, execute)
- Price-time priority
- Crossing orders (orders that cross the spread)
- Trade generation
- Order ID tracking and duplicate rejection
- Multiple container adaptor implementations

### Running Specific Tests

```bash
# Run all tests
./tests/tests

# Run tests with filter
./tests/tests --gtest_filter="OrderBookTest.EmptyBook*"

# List all tests
./tests/tests --gtest_list_tests
```

## Order Book Features

### Container Adaptors
The order book is templated to support different underlying data structures:
- **ForwardListAdaptor**: Uses std::forward_list, good for sequential access
- **OrderStatisticsTreeAdaptor**: Uses balanced BST, good for rank queries
- **PriorityQueueAdaptor**: Uses priority queue, optimized for BBO access

### Order Types
- Type 1: Insert/Add new order
- Type 2: Cancel order (partial or full)
- Type 3: Delete order
- Type 4: Execute order (generates trades)
- Type 5: Update order (modify size)

### Crossing Orders
The order book automatically handles orders that cross the spread:
- **Undersized cross**: Order size <= BBO size, fully executes against inside
- **Oversized cross**: Order size > BBO size, walks the book until filled or remainder posted

### Order ID Tracking
- Prevents duplicate order IDs on insert
- Tracks active orders
- Allows order ID reuse after deletion/cancellation
- Order ID 0 reserved for anonymous/crossing orders

## Performance Considerations

- The order book uses template-based container adaptors for compile-time optimization
- LOBSTER file reading uses memory-mapped I/O for efficient parsing
- Trade journaling can be toggled via wrapper pattern to avoid overhead when not needed
- Different container adaptors can be selected based on access patterns

## Notes

- The order book enforces price-time priority for orders at the same price level
- All prices in LOBSTER format are represented in 1/10000 of a dollar
- The EventStream class provides an iterator interface for processing LOBSTER files
- Tests cover both normal operations and edge cases like duplicate orders, crossing orders, and complex sequences

## License

See original project for license information.
