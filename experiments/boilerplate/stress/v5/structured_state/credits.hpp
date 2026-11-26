#pragma once
#include "wire.hpp"
#include <map>

namespace fixture {
struct Credit {
  std::string account;
  std::int32_t amount;
};
struct Account {
  std::string account;
};
struct Balance {
  std::int32_t balance;
};

class Ledger {
public:
  structured_state::Result<Balance> credit(const Credit &request) {
    const auto total = std::int64_t(balance(request.account)) + request.amount;
    if (request.amount <= 0 || total > std::numeric_limits<std::int32_t>::max())
      return structured_state::Failure{"invalid_amount"};
    balances_[request.account] = static_cast<std::int32_t>(total);
    return Balance{balances_.at(request.account)};
  }
  structured_state::Result<Balance> inspect(const Account &request) const {
    return Balance{balance(request.account)};
  }

private:
  std::int32_t balance(const std::string &account) const {
    const auto found = balances_.find(account);
    return found == balances_.end() ? 0 : found->second;
  }
  std::map<std::string, std::int32_t> balances_;
};
} // namespace fixture

namespace structured_state {
using fixture::Account;
using fixture::Balance;
using fixture::Credit;
template <> struct Record<Credit> {
  static constexpr auto fields = std::tuple{field("account", &Credit::account),
                                            field("amount", &Credit::amount)};
};
template <> struct Record<Account> {
  static constexpr auto fields =
      std::tuple{field("account", &Account::account)};
};
template <> struct Record<Balance> {
  static constexpr auto fields =
      std::tuple{field("balance", &Balance::balance)};
};
} // namespace structured_state
