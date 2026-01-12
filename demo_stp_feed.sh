#!/bin/bash

# Demonstration of network-enabled exchange with two clients trading

echo "========================================"
echo "  NETWORK EXCHANGE DEMONSTRATION"
echo "  Two Clients Trading Against Each Other"
echo "========================================"
echo ""

# Check if ports are already in use
if lsof -Pi :10000 -sTCP:LISTEN -t >/dev/null 2>&1; then
    echo "ERROR: Port 10000 is already in use"
    echo "Kill the process with: lsof -ti:10000 | xargs kill -9"
    exit 1
fi

if lsof -Pi :10001 -sTCP:LISTEN -t >/dev/null 2>&1; then
    echo "ERROR: Port 10001 is already in use"
    echo "Kill the process with: lsof -ti:10001 | xargs kill -9"
    exit 1
fi

# Start the exchange server
echo "Starting Exchange Server..."
./build/bin/exchange_server > /tmp/exchange_output.txt 2>&1 &
EXCHANGE_PID=$!

# Wait for exchange to start
echo "Waiting for exchange to start..."
for i in {1..10}; do
    if lsof -Pi :10000 -sTCP:LISTEN -t >/dev/null 2>&1 && \
       lsof -Pi :10001 -sTCP:LISTEN -t >/dev/null 2>&1; then
        echo "Exchange is ready!"
        break
    fi
    sleep 1
done

if ! lsof -Pi :10000 -sTCP:LISTEN -t >/dev/null 2>&1; then
    echo "ERROR: Exchange failed to start"
    cat /tmp/exchange_output.txt
    exit 1
fi

echo ""
echo "Starting STP monitor (to watch trades)..."
./build/bin/stp_client 127.0.0.1 10001 > /tmp/stp_output.txt 2>&1 &
STP_PID=$!
sleep 1

echo ""
echo "========================================"
echo "  TRADING SIMULATION"
echo "========================================"
echo ""

# Client 1: Market Maker (provides liquidity and stays connected)
echo "=== CLIENT 1: Market Maker ==="
echo "Adding liquidity to both sides of the book..."
echo ""

{
    sleep 1
    echo "limit,50,58000000,S,marketmaker"
    sleep 0.5
    echo "limit,200,57950000,B,marketmaker"
    sleep 0.5
    echo "limit,150,58050000,S,marketmaker"
    sleep 0.5
    echo "limit,150,57900000,B,marketmaker"
    # Stay connected to receive passive fills
    sleep 10
} | ./build/bin/order_client_async 127.0.0.1 10000 > /tmp/maker_output.txt 2>&1 &
MAKER_PID=$!

sleep 4

echo "Market Maker Orders (posted to book):"
grep -E "^>>    (limit|market)|^   (limit|market)" /tmp/maker_output.txt | sed 's/^>>    /   /' | sed 's/^   /  Sent:     /'
grep "^>> << ACK" /tmp/maker_output.txt | sed 's/^>> << /  Received: /'
echo ""

# Client 2: Aggressive Trader (crosses the spread)
echo "=== CLIENT 2: Aggressive Trader ==="
echo "Taking liquidity with market orders..."
echo ""

{
    sleep 2
    echo "market,75,0,B,trader1"
    sleep 0.5
    echo "market,50,0,S,trader1"
    sleep 0.5
    echo "limit,100,57975000,B,trader1"
    sleep 0.5
    echo "limit,80,58025000,S,trader1"
    sleep 1
} | ./build/bin/order_client_async 127.0.0.1 10000 > /tmp/trader_output.txt 2>&1 &
TRADER_PID=$!

sleep 3

# Display order book states (captured from exchange log)
echo ""
grep -B 1 -A 13 "ORDER BOOK STATE" /tmp/exchange_output.txt
echo ""

echo "Aggressive Trader Orders:"
grep -E "^>>    (limit|market)|^   (limit|market)" /tmp/trader_output.txt | sed 's/^>>    /   /' | sed 's/^   /  Sent:     /'
grep -E "^>> << |^<< " /tmp/trader_output.txt | sed 's/^>> << /  Received: /' | sed 's/^<< /  Received: /'
echo ""

# Let everything settle
sleep 2

# Stop all processes
echo "========================================"
echo "  RESULTS"
echo "========================================"
echo ""

echo "=== EXCHANGE LOG ==="
grep -E "(OrderHandler|STP|client connected)" /tmp/exchange_output.txt | head -20
echo ""

echo "=== TRADES EXECUTED (STP Feed) ==="
cat /tmp/stp_output.txt | grep "TRADE"
echo ""

echo "=== MARKET MAKER FULL TRANSCRIPT ==="
echo "Orders sent:"
grep -E "^>>    (limit|market)|^   (limit|market)" /tmp/maker_output.txt | sed 's/^>>    /   /' | sed 's/^   /  /'
echo ""
echo "Initial responses (synchronous ACKs):"
grep "^>> << ACK" /tmp/maker_output.txt | sed 's/^>> << /  /'
echo ""
echo "Passive fill notifications (asynchronous):"
grep "^<< PARTIAL_FILL\|^<< FILL" /tmp/maker_output.txt | sed 's/^<< /  /'
echo ""

echo "=== AGGRESSIVE TRADER FULL TRANSCRIPT ==="
echo "Orders sent:"
grep -E "^>>    (limit|market)|^   (limit|market)" /tmp/trader_output.txt | sed 's/^>>    /   /' | sed 's/^   /  /'
echo ""
echo "Responses received:"
grep -E "^>> << |^<< " /tmp/trader_output.txt | sed 's/^>> << /  /' | sed 's/^<< /  /'
echo ""

# Cleanup
echo "Stopping all processes..."
kill $EXCHANGE_PID $STP_PID $MAKER_PID $TRADER_PID 2>/dev/null
wait $EXCHANGE_PID $STP_PID $MAKER_PID $TRADER_PID 2>/dev/null

rm -f /tmp/exchange_output.txt /tmp/stp_output.txt /tmp/maker_output.txt /tmp/trader_output.txt

echo ""
echo "========================================"
echo "  DEMONSTRATION COMPLETE"
echo "========================================"
echo ""
echo "Summary:"
echo "  • Market Maker added liquidity on both sides"
echo "  • Aggressive Trader crossed the spread"
echo "  • STP feed broadcast all trades"
echo "  • Multiple clients traded simultaneously"
echo ""
echo "To run interactively (4 terminals):"
echo "  Terminal 1: ./build/bin/exchange_server"
echo "  Terminal 2: ./build/bin/order_client    (Market Maker)"
echo "  Terminal 3: ./build/bin/order_client    (Trader)"
echo "  Terminal 4: ./build/bin/stp_client      (Monitor)"
echo "========================================"
