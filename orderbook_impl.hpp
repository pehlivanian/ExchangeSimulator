#ifndef __ORDERBOOK_IMPL_HPP__
#define __ORDERBOOK_IMPL_HPP__

template <typename Container>
std::pair<ack, std::optional<TradesType>> BookSide<Container>::processEvent(const order& o, int l,
                                                                            char msgType) {
  switch (msgType) {
    case ('I'): {
      auto a = this->insert(o);
      return std::make_pair(a, std::nullopt);
      ;
      break;
    }
    case ('D'): {
      auto a = this->remove(o);
      return std::make_pair(a, std::nullopt);
      break;
    }
    case ('U'): {
      auto a = this->update(o);
      return std::make_pair(a, std::nullopt);
      break;
    }
    case ('E'): {
      return this->execute(o);
      break;
    }
  }
}

template <typename BidContainer, typename AskContainer>
OrderBook<BidContainer, AskContainer>::OrderBook(const OrderBook& rhs)
    : bidSide_{rhs.bidSide_}, askSide_{rhs.askSide_} {}

template <typename BidContainer, typename AskContainer>
OrderBook<BidContainer, AskContainer>::OrderBook(OrderBook&& rhs)
    : bidSide_{std::move(rhs.bidSide_)}, askSide_{std::move(rhs.askSide_)} {}

template <typename BidContainer, typename AskContainer>
OrderBook<BidContainer, AskContainer>::OrderBook() {
  bidSide_.reset(new BookSide<BidContainer>{});
  askSide_.reset(new BookSide<AskContainer>{});
}

template <typename BidContainer, typename AskContainer>
std::optional<long> OrderBook<BidContainer, AskContainer>::getBestBidPrice() const {
  return bidSide_->getBBOPrice();
}

template <typename BidContainer, typename AskContainer>
std::optional<unsigned long> OrderBook<BidContainer, AskContainer>::getBestBidSize() const {
  return bidSide_->getBBOSize();
}

template <typename BidContainer, typename AskContainer>
std::optional<long> OrderBook<BidContainer, AskContainer>::getBestAskPrice() const {
  return askSide_->getBBOPrice();
}

template <typename BidContainer, typename AskContainer>
std::optional<unsigned long> OrderBook<BidContainer, AskContainer>::getBestAskSize() const {
  return askSide_->getBBOSize();
}

template <typename BidContainer, typename AskContainer>
std::optional<unsigned long> OrderBook<BidContainer, AskContainer>::sizeAtPrice(long price,
                                                                                bool isBid) const {
  return isBid ? bidSide_->sizeAtPrice(price) : askSide_->sizeAtPrice(price);
}

template <typename BidContainer, typename AskContainer>
std::optional<long> OrderBook<BidContainer, AskContainer>::getBestPrice(bool isBid) const {
  return isBid ? getBestBidPrice() : getBestAskPrice();
}

template <typename BidContainer, typename AskContainer>
std::optional<unsigned long> OrderBook<BidContainer, AskContainer>::getBestSize(bool isBid) const {
  return isBid ? getBestBidSize() : getBestAskSize();
}

template <typename BidContainer, typename AskContainer>
void OrderBook<BidContainer, AskContainer>::replay(std::string input_file) {
  namespace ranges = std::ranges;
  namespace views = std::views;

  boost::filesystem::path path = boost::filesystem::current_path();
  path /= input_file;

  auto eventstream = EventStream(path.string());

  for (auto e : eventstream)
    std::cout << "From replay: " << e << std::endl;
}

template <typename BidContainer, typename AskContainer>
BookSnapshot OrderBook<BidContainer, AskContainer>::getBook() const {
  return {bidSide_->getBook(), askSide_->getBook()};
}

template <typename BidContainer, typename AskContainer>
AckTrades OrderBook<BidContainer, AskContainer>::processUndersizedCross(
    const Message::order& order_, bool isBid) {
  auto tradeOrder = order{order_};
  tradeOrder.orderType_ = 4;
  tradeOrder.side_ = isBid ? 'S' : 'B';

  if (isBid) {
    return askSide_->processEvent(tradeOrder, 0, 'E');
  } else {
    return bidSide_->processEvent(tradeOrder, 0, 'E');
  }
}

template <typename BidContainer, typename AskContainer>
AckTrades OrderBook<BidContainer, AskContainer>::processUndersizedCross(
    const Message::eventLOBSTER& event, bool isBid) {
  auto tradeEvent = eventLOBSTER{event};
  tradeEvent.eventType_ = 4;
  tradeEvent.direction_ = isBid ? 'S' : 'B';

  Message::order tradeOrder = Utils::eventLOBSTERToOrder(tradeEvent);

  if (isBid) {
    return askSide_->processEvent(tradeOrder, 0, 'E');
  } else {
    return bidSide_->processEvent(tradeOrder, 0, 'E');
  }
}

template <typename BidContainer, typename AskContainer>
AckTrades OrderBook<BidContainer, AskContainer>::processOversizedCross(const Message::order& order_,
                                                                       bool isBid) {
  AckTrades res1, res2;

  unsigned remainder = order_.size_;
  TradesType allTrades;

  using SideType = std::variant<std::reference_wrapper<BookSide<BidContainer>>,
                                std::reference_wrapper<BookSide<AskContainer>>>;
  using CompType =
      std::variant<typename BidContainer::CompareLong, typename AskContainer::CompareLong>;

  SideType execSide = isBid ? static_cast<SideType>(std::ref(*askSide_))
                            : static_cast<SideType>(std::ref(*bidSide_));
  SideType orderSide = isBid ? static_cast<SideType>(std::ref(*bidSide_))
                             : static_cast<SideType>(std::ref(*askSide_));
  CompType comparer = isBid ? static_cast<CompType>(typename AskContainer::CompareLong())
                            : static_cast<CompType>(typename BidContainer::CompareLong());

  while (!std::visit(
             [&order_, &execSide](auto& comp) {
               auto bboPrice = std::visit([](auto& side) { return side.get().getBBOPrice(); }, execSide);
               return bboPrice.has_value() && comp(order_.price_, *bboPrice);
             },
             comparer) &&
         remainder) {
    auto tradeOrder = Message::order{order_};

    auto bboSize = std::visit([](auto& side) { return side.get().getBBOSize(); }, execSide);
    unsigned bookSize = bboSize.has_value() ? *bboSize : 0;
    unsigned tradeSize = bookSize > remainder ? remainder : bookSize;

    if (tradeSize) {
      tradeOrder.orderType_ = 4;
      tradeOrder.side_ = isBid ? 'S' : 'B';
      tradeOrder.size_ = tradeSize;

      res1 = std::visit(
          [&tradeOrder](auto& side) { return side.get().processEvent(tradeOrder, 0, 'E'); },
          execSide);
      // res1 = execSide->processEvent(tradeOrder, 0, 'E');
      for (auto& trade : *res1.second)
        allTrades.push_back(trade);

      // Inside has been executed against
      remainder -= tradeSize;

    } else {
      // No more liquidity available - break out of loop to post remainder
      break;
    }
  }

  // Now remainder of order is smaller than current BBO size

  // Post order

  if (remainder) {
    auto remainderOrder = Message::order{order_};
    remainderOrder.size_ = remainder;

    res2 = std::visit(
        [&remainderOrder](auto& side) { return side.get().processEvent(remainderOrder, 0, 'I'); },
        orderSide);
    // res2 = bidSide_->processEvent(remainderOrder, 0, 'I');
    return {res2.first, allTrades};
  }

  return {res1.first, allTrades};
}

template <typename BidContainer, typename AskContainer>
AckTrades OrderBook<BidContainer, AskContainer>::processOversizedCross(
    const Message::eventLOBSTER& event, bool isBid) {
  AckTrades res1, res2;

  unsigned remainder = event.size_;
  TradesType allTrades;

  using SideType = std::variant<std::reference_wrapper<BookSide<BidContainer>>,
                                std::reference_wrapper<BookSide<AskContainer>>>;
  using CompType =
      std::variant<typename BidContainer::CompareLong, typename AskContainer::CompareLong>;

  SideType execSide = isBid ? static_cast<SideType>(std::ref(*askSide_))
                            : static_cast<SideType>(std::ref(*bidSide_));
  SideType orderSide = isBid ? static_cast<SideType>(std::ref(*bidSide_))
                             : static_cast<SideType>(std::ref(*askSide_));
  CompType comparer = isBid ? static_cast<CompType>(typename AskContainer::CompareLong())
                            : static_cast<CompType>(typename BidContainer::CompareLong());

  while (!std::visit(
             [&event, &execSide](auto& comp) {
               auto bboPrice = std::visit([](auto& side) { return side.get().getBBOPrice(); }, execSide);
               return bboPrice.has_value() && comp(event.price_, *bboPrice);
             },
             comparer) &&
         remainder) {
    auto tradeEvent = eventLOBSTER{event};

    auto bboSize = std::visit([](auto& side) { return side.get().getBBOSize(); }, execSide);
    unsigned bookSize = bboSize.has_value() ? *bboSize : 0;
    unsigned tradeSize = bookSize > remainder ? remainder : bookSize;

    if (tradeSize) {
      tradeEvent.eventType_ = 4;
      tradeEvent.direction_ = isBid ? 'S' : 'B';
      tradeEvent.size_ = tradeSize;

      Message::order tradeOrder = Utils::eventLOBSTERToOrder(tradeEvent);

      res1 = std::visit(
          [&tradeOrder](auto& side) { return side.get().processEvent(tradeOrder, 0, 'E'); },
          execSide);
      // res1 = execSide->processEvent(tradeOrder, 0, 'E');
      for (auto& trade : *res1.second)
        allTrades.push_back(trade);

      // Inside has been executed against
      remainder -= tradeSize;

    } else {
      // No more liquidity available - break out of loop to post remainder
      break;
    }
  }

  // Now remainder of order is smaller than current BBO size

  // Post order

  if (remainder) {
    auto orderEvent = eventLOBSTER{event};
    orderEvent.size_ = remainder;

    Message::order remainderOrder = Utils::eventLOBSTERToOrder(orderEvent);

    res2 = std::visit(
        [&remainderOrder](auto& side) { return side.get().processEvent(remainderOrder, 0, 'I'); },
        orderSide);
    // res2 = bidSide_->processEvent(remainderOrder, 0, 'I');
    return {res2.first, allTrades};
  }

  return {res1.first, allTrades};
}

template <typename BidContainer, typename AskContainer>
AckTrades OrderBook<BidContainer, AskContainer>::processOrder(const Message::order& order) {
  char msgType;
  switch (order.orderType_) {
    case 1: msgType = 'I'; break;
    case 2: msgType = 'D'; break;
    case 3: msgType = 'D'; break;
    case 4: msgType = 'E'; break;
    case 5: msgType = 'U'; break;
    default:
      std::cerr << "Unknown order type: " << order.orderType_ << std::endl;
      return {ack{}, std::nullopt};
  }

  // Check for duplicate order ID on insert only (skip order ID 0 - used for anonymous/crossing orders)
  if (msgType == 'I' && order.orderId_ != 0) {
    if (activeOrderIds_.find(order.orderId_) != activeOrderIds_.end()) {
      // Duplicate order ID - reject
      ack rejection{order.seqNum_, order.orderId_, false, "Duplicate order ID"};
      return {rejection, std::nullopt};
    }
    activeOrderIds_.insert(order.orderId_);
  }

  bool isBid = (order.side_ == 'B');
  AckTrades result;

  if (msgType == 'I' && _crossedBook(order)) {
    result = _undersizedCross(order) ? processUndersizedCross(order, isBid)
                                     : processOversizedCross(order, isBid);
  } else {
    result = isBid ? bidSide_->processEvent(order, 0, msgType)
                   : askSide_->processEvent(order, 0, msgType);
  }

  // Remove order ID on delete/cancel
  if (msgType == 'D') {
    activeOrderIds_.erase(order.orderId_);
  }

  return result;
}

template <typename BidContainer, typename AskContainer>
bool OrderBook<BidContainer, AskContainer>::_crossedBook(const Message::order& order) {
  auto askPrice = askSide_->getBBOPrice();
  auto bidPrice = bidSide_->getBBOPrice();
  return ((order.side_ == 'B') && askPrice.has_value() && (order.price_ >= *askPrice)) ||
         ((order.side_ == 'S') && bidPrice.has_value() && (order.price_ <= *bidPrice));
}

template <typename BidContainer, typename AskContainer>
bool OrderBook<BidContainer, AskContainer>::_undersizedCross(const Message::order& order) {
  auto askSize = askSide_->getBBOSize();
  auto bidSize = bidSide_->getBBOSize();
  return ((order.side_ == 'B') && askSize.has_value() && (order.size_ <= *askSize)) ||
         ((order.side_ == 'S') && bidSize.has_value() && (order.size_ <= *bidSize));
}

template <typename BidContainer, typename AskContainer>
bool OrderBook<BidContainer, AskContainer>::_crossedBook(const Message::eventLOBSTER& event) {
  auto askPrice = askSide_->getBBOPrice();
  auto bidPrice = bidSide_->getBBOPrice();
  return ((event.direction_ == 'B') && askPrice.has_value() && (event.price_ >= *askPrice)) ||
         ((event.direction_ == 'S') && bidPrice.has_value() && (event.price_ <= *bidPrice));
}

template <typename BidContainer, typename AskContainer>
bool OrderBook<BidContainer, AskContainer>::_undersizedCross(const Message::eventLOBSTER& event) {
  auto askSize = askSide_->getBBOSize();
  auto bidSize = bidSide_->getBBOSize();
  return ((event.direction_ == 'B') && askSize.has_value() && (event.size_ <= *askSize)) ||
         ((event.direction_ == 'S') && bidSize.has_value() && (event.size_ <= *bidSize));
}

template <typename BidContainer, typename AskContainer>
AckTrades OrderBook<BidContainer, AskContainer>::processEvent(const Message::eventLOBSTER& event) {

  // Handle special event types that don't modify the book
  if (event.eventType_ == 5) {
    // Type 5: Execution of hidden limit order
    // Hidden orders are not in the visible book, so we just record the trade
    // without modifying the book state
    TradesType trades;
    trades.emplace_back(event.seqNum_, 0, event.orderId_, event.direction_,
                        event.price_, event.size_);
    return {ack{event.seqNum_, event.orderId_, true, ""}, trades};
  }

  if (event.eventType_ == 6) {
    // Type 6: Cross trade (auction trade)
    // Cross trades occur outside the continuous book, so we record the trade
    // but don't modify the book
    TradesType trades;
    trades.emplace_back(event.seqNum_, 0, event.orderId_, event.direction_,
                        event.price_, event.size_);
    return {ack{event.seqNum_, event.orderId_, true, ""}, trades};
  }

  if (event.eventType_ == 7) {
    // Type 7: Trading halt indicator
    // Just acknowledge, no book modification
    return {ack{event.seqNum_, event.orderId_, true, "Trading halt"}, std::nullopt};
  }

  // Create order from event
  Message::order order = Utils::eventLOBSTERToOrder(event);

  // Convert LOBSTER event type to message type
  char msgType;
  switch (event.eventType_) {
  case 1:
    msgType = 'I';
    break;  // Add order
  case 2:
    msgType = 'D';
    break;  // Cancel order (partial deletion)
  case 3:
    msgType = 'D';
    break;  // Delete order (total deletion)
  case 4:
    msgType = 'E';
    break;  // Execute visible order
  default:
    std::cerr << "Unknown event type: " << event.eventType_ << std::endl;
    return {ack{}, std::nullopt};
  }

  // Check for duplicate order ID on insert only (skip order ID 0 - used for anonymous/crossing orders)
  if (msgType == 'I' && event.orderId_ != 0) {
    if (activeOrderIds_.find(event.orderId_) != activeOrderIds_.end()) {
      // Duplicate order ID - reject
      ack rejection{event.seqNum_, event.orderId_, false, "Duplicate order ID"};
      return {rejection, std::nullopt};
    }
    activeOrderIds_.insert(event.orderId_);
  }

  bool isBid = (event.direction_ == 'B');
  AckTrades result;

  if (msgType == 'I' && _crossedBook(event)) {
    result = _undersizedCross(event) ? processUndersizedCross(event, isBid)
                                     : processOversizedCross(event, isBid);
  } else {
    result = isBid ? bidSide_->processEvent(order, 0, msgType)
                   : askSide_->processEvent(order, 0, msgType);
  }

  // Remove order ID on delete/cancel
  if (msgType == 'D') {
    activeOrderIds_.erase(event.orderId_);
  }

  return result;
}

template <typename Container>
std::vector<Book::PriceLevel> BookSide<Container>::getBook() const {
  return side_.getBook();
}

#endif
