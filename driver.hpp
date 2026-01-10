#ifndef __DRIVER_HPP__
#define __DRIVER_HPP__

#include "eventstream.hpp"
#include "forwardlistadaptor.hpp"
#include "orderbook.hpp"
#include "tradejournal.hpp"
#include "utils.hpp"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>

using namespace Message;
using namespace Book;
using namespace Utils;

// Statistics tracker for the orderbook driver
struct OrderBookStats {
  unsigned long totalEvents = 0;
  unsigned long insertions = 0;
  unsigned long cancellations = 0;
  unsigned long deletions = 0;
  unsigned long executions = 0;
  unsigned long hiddenExecutions = 0;
  unsigned long crossTrades = 0;
  unsigned long haltIndicators = 0;
  unsigned long tradesGenerated = 0;
  unsigned long rejections = 0;

  void recordEvent(const eventLOBSTER& event, const AckTrades& result) {
    totalEvents++;

    if (!result.first.acked_) {
      rejections++;
    }

    switch (event.eventType_) {
      case 1:
        insertions++;
        break;
      case 2:
        cancellations++;
        break;
      case 3:
        deletions++;
        break;
      case 4:
        executions++;
        if (result.second.has_value()) {
          tradesGenerated += result.second->size();
        }
        break;
      case 5:
        hiddenExecutions++;
        if (result.second.has_value()) {
          tradesGenerated += result.second->size();
        }
        break;
      case 6:
        crossTrades++;
        if (result.second.has_value()) {
          tradesGenerated += result.second->size();
        }
        break;
      case 7:
        haltIndicators++;
        break;
    }
  }

  void print(std::ostream& os) const {
    os << "\n========== Statistics ==========\n";
    os << "Total Events:    " << totalEvents << "\n";
    os << "  Insertions:    " << insertions << "\n";
    os << "  Cancellations: " << cancellations << "\n";
    os << "  Deletions:     " << deletions << "\n";
    os << "  Executions:    " << executions << "\n";
    os << "  Hidden Execs:  " << hiddenExecutions << "\n";
    os << "  Cross Trades:  " << crossTrades << "\n";
    os << "  Halt Indic.:   " << haltIndicators << "\n";
    os << "Trades Generated: " << tradesGenerated << "\n";
    os << "Rejections:       " << rejections << "\n";
    os << "================================\n";
  }
};

// Display a book snapshot with formatting
// Works with OrderBook or TradeJournalerOrderBook
template <typename BookType>
void displayBook(const BookType& book, std::ostream& os) {
  auto snapshot = book.getBook();

  os << "\n========== Order Book ==========\n";
  os << std::setw(12) << "BID SIZE" << " | " << std::setw(10) << "BID PRICE" << " | "
     << std::setw(10) << "ASK PRICE" << " | " << std::setw(12) << "ASK SIZE" << "\n";
  os << std::string(60, '-') << "\n";

  // Determine how many levels to show
  size_t maxLevels = std::max(snapshot.bids.size(), snapshot.asks.size());

  for (size_t i = 0; i < maxLevels; ++i) {
    // Bid side
    if (i < snapshot.bids.size() && snapshot.bids[i].size_ > 0) {
      os << std::setw(12) << snapshot.bids[i].size_ << " | " << std::setw(10) << std::fixed
         << std::setprecision(4) << (snapshot.bids[i].price_ / 10000.0) << " | ";
    } else {
      os << std::setw(12) << " "
         << " | " << std::setw(10) << " "
         << " | ";
    }

    // Ask side
    if (i < snapshot.asks.size() && snapshot.asks[i].size_ > 0) {
      os << std::setw(10) << std::fixed << std::setprecision(4)
         << (snapshot.asks[i].price_ / 10000.0) << " | " << std::setw(12) << snapshot.asks[i].size_
         << "\n";
    } else {
      os << std::setw(10) << " "
         << " | " << std::setw(12) << " " << "\n";
    }
  }

  os << "================================\n";

  // Display spread
  auto bestBid = book.getBestBidPrice();
  auto bestAsk = book.getBestAskPrice();
  if (bestBid.has_value() && bestAsk.has_value()) {
    double bidPrice = *bestBid / 10000.0;
    double askPrice = *bestAsk / 10000.0;
    double spread = askPrice - bidPrice;
    double midpoint = (bidPrice + askPrice) / 2.0;

    os << "Best Bid: $" << std::fixed << std::setprecision(4) << bidPrice << " | Best Ask: $"
       << askPrice << "\n";
    os << "Spread: $" << spread << " (" << std::setprecision(2)
       << (spread / midpoint * 100.0 * 100.0) << " bps)\n";
    os << "Midpoint: $" << std::setprecision(4) << midpoint << "\n";
  } else if (bestBid.has_value()) {
    os << "Best Bid: $" << std::fixed << std::setprecision(4) << (*bestBid / 10000.0)
       << " | Best Ask: N/A\n";
  } else if (bestAsk.has_value()) {
    os << "Best Bid: N/A | Best Ask: $" << std::fixed << std::setprecision(4)
       << (*bestAsk / 10000.0) << "\n";
  } else {
    os << "Best Bid: N/A | Best Ask: N/A\n";
  }

  os << "================================\n\n";
}

// Display recent trades
void displayTrades(const TradesType& trades, std::ostream& os) {
  if (trades.empty()) {
    return;
  }

  os << "\n========== Recent Trades ==========\n";
  os << std::setw(10) << "SeqNum" << " | " << std::setw(4) << "Side" << " | " << std::setw(10)
     << "Price" << " | " << std::setw(10) << "Size" << "\n";
  os << std::string(50, '-') << "\n";

  for (const auto& trade : trades) {
    os << std::setw(10) << trade.seqNum_ << " | " << std::setw(4) << trade.side_ << " | "
       << std::setw(10) << std::fixed << std::setprecision(4) << (trade.price_ / 10000.0) << " | "
       << std::setw(10) << trade.size_ << "\n";
  }

  os << "===================================\n\n";
}

// Display event details
void displayEvent(const eventLOBSTER& event, std::ostream& os) {
  os << "\n========== Last Event Processed ==========\n";
  os << "Sequence #: " << event.seqNum_ << "\n";
  os << "Time:       " << std::fixed << std::setprecision(6) << event.time_ << " seconds\n";

  // Event type
  os << "Type:       ";
  switch (event.eventType_) {
    case 1: os << "INSERT (New Order)"; break;
    case 2: os << "CANCEL (Partial)"; break;
    case 3: os << "DELETE (Total)"; break;
    case 4: os << "EXECUTE (Visible)"; break;
    case 5: os << "EXECUTE (Hidden)"; break;
    case 6: os << "CROSS (Auction)"; break;
    case 7: os << "HALT (Trading Halt)"; break;
    default: os << "UNKNOWN (" << event.eventType_ << ")"; break;
  }
  os << "\n";

  os << "Order ID:   " << event.orderId_ << "\n";
  os << "Size:       " << event.size_ << " shares\n";
  os << "Price:      $" << std::fixed << std::setprecision(4) << (event.price_ / 10000.0) << "\n";
  os << "Side:       " << (event.direction_ == 'B' ? "BUY" : "SELL") << "\n";
  os << "==========================================\n\n";
}

#endif
