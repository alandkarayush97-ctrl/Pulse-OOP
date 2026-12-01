#pragma once
#include <set>
#include <vector>
#include "BaseRepository.hpp"
#include "../core/Crypto.hpp"

class UserRepository final : public BaseRepository {
 public:
  explicit UserRepository(NoSqlDatabase& db) : BaseRepository(db, "users") {}
  std::string entityName() const override { return "User"; }

  std::optional<Json> findByEmail(const std::string& e) {
    return collection_.findOne([&e](const Json& u) {
      return u.value("email", "") == e;
    });
  }

  std::optional<Json> findByHandle(const std::string& h) {
    return collection_.findOne([&h](const Json& u) {
      return u.value("handle", "") == h;
    });
  }

  Json create(const std::string& name, const std::string& handle, const std::string& email, const std::string& hash) {
    Json userDoc = {
      {"name", name},
      {"handle", handle},
      {"email", email},
      {"password", hash},
      {"bio", ""},
      {"avatar_url", nullptr},
      {"is_guest", 0},
      {"created_at", nosql::currentTimestamp()},
      {"followers", Json::array()},
      {"following", Json::array()}
    };
    return collection_.insertOne(std::move(userDoc));
  }

  std::optional<std::string> avatarOf(long long id) {
    auto r = findById(id);
    if (!r || !(*r).contains("avatar_url") || !(*r)["avatar_url"].is_string()) return std::nullopt;
    return (*r)["avatar_url"].get<std::string>();
  }

  long long avatarLength(long long id) {
    auto r = findById(id);
    if (!r || !(*r).contains("avatar_url") || !(*r)["avatar_url"].is_string()) return 0;
    return static_cast<long long>((*r)["avatar_url"].get<std::string>().size());
  }

  bool isGuest(long long id) {
    auto r = findById(id);
    if (!r) return false;
    return (*r).value("is_guest", 0) != 0;
  }

  Json ensureGuest(const std::string& passwordHash) {
    if (auto g = findByEmail("guest@pulse.local")) return *g;
    Json guestDoc = {
      {"name", "Guest"},
      {"handle", "guest"},
      {"email", "guest@pulse.local"},
      {"password", passwordHash},
      {"bio", "Browsing as a guest"},
      {"avatar_url", nullptr},
      {"is_guest", 1},
      {"created_at", nosql::currentTimestamp()},
      {"followers", Json::array()},
      {"following", Json::array()}
    };
    return collection_.insertOne(std::move(guestDoc));
  }

  void setPassword(long long id, const std::string& hash) {
    collection_.updateOne([id](const Json& u) { return u.value("id", 0LL) == id; },
      [&hash](Json& u) { u["password"] = hash; });
  }

  // --- password reset codes (hashed, expiring, attempt-limited) ---
  void saveResetCode(long long userId, const std::string& codeHash, long long expiresAt) {
    collection_.updateOne([userId](const Json& u) { return u.value("id", 0LL) == userId; },
      [&codeHash, expiresAt](Json& u) {
        u["reset_code"] = {
          {"code_hash", codeHash},
          {"expires_at", expiresAt},
          {"attempts", 0}
        };
      });
  }

  // returns true if code is valid; counts failed attempts (max 5)
  bool consumeResetCode(long long userId, const std::string& codeHash, long long now) {
    auto r = findById(userId);
    if (!r || !(*r).contains("reset_code") || (*r)["reset_code"].is_null()) return false;
    const auto& rc = (*r)["reset_code"];
    long long expires = rc.value("expires_at", 0LL);
    long long attempts = rc.value("attempts", 0LL);
    std::string expectedHash = rc.value("code_hash", "");

    if (expires < now || attempts >= 5) {
      collection_.updateOne([userId](const Json& doc) { return doc.value("id", 0LL) == userId; },
        [](Json& doc) { doc["reset_code"] = nullptr; });
      return false;
    }
    if (expectedHash != codeHash) {
      collection_.updateOne([userId](const Json& doc) { return doc.value("id", 0LL) == userId; },
        [](Json& doc) {
          if (doc.contains("reset_code") && !doc["reset_code"].is_null()) {
            doc["reset_code"]["attempts"] = doc["reset_code"].value("attempts", 0LL) + 1;
          }
        });
      return false;
    }
    collection_.updateOne([userId](const Json& doc) { return doc.value("id", 0LL) == userId; },
      [](Json& doc) { doc["reset_code"] = nullptr; });
    return true;
  }

  std::vector<Json> search(const std::string& query) {
    auto docs = collection_.find(
      [&query](const Json& u) {
        if (u.value("is_guest", 0) != 0) return false;
        return nosql::icontains(u.value("name", ""), query) || nosql::icontains(u.value("handle", ""), query);
      },
      nullptr,
      20
    );
    std::vector<Json> out;
    for (const auto& u : docs) {
      out.push_back({
        {"id", u.value("id", 0LL)},
        {"name", u.value("name", "")},
        {"handle", u.value("handle", "")},
        {"bio", u.value("bio", "")}
      });
    }
    return out;
  }

  long long followerCount(long long id) {
    auto u = findById(id);
    if (!u || !(*u).contains("followers") || !(*u)["followers"].is_array()) return 0;
    return static_cast<long long>((*u)["followers"].size());
  }

  long long followingCount(long long id) {
    auto u = findById(id);
    if (!u || !(*u).contains("following") || !(*u)["following"].is_array()) return 0;
    return static_cast<long long>((*u)["following"].size());
  }

  bool isFollowing(long long a, long long b) {
    auto u = findById(a);
    if (!u || !(*u).contains("following") || !(*u)["following"].is_array()) return false;
    for (const auto& f : (*u)["following"]) {
      if (f.is_number_integer() && f.get<long long>() == b) return true;
    }
    return false;
  }

  void updateAvatar(long long id, const std::string& url) {
    collection_.updateOne([id](const Json& u) { return u.value("id", 0LL) == id; },
      [&url](Json& u) { u["avatar_url"] = url; });
  }

  std::vector<Json> listFollowing(long long id) {
    std::vector<Json> out;
    auto user = findById(id);
    if (!user || !(*user).contains("following") || !(*user)["following"].is_array()) return out;
    for (const auto& fidVal : (*user)["following"]) {
      if (!fidVal.is_number_integer()) continue;
      long long fid = fidVal.get<long long>();
      if (auto target = findById(fid)) {
        out.push_back({
          {"id", target->value("id", 0LL)},
          {"name", target->value("name", "")},
          {"handle", target->value("handle", "")}
        });
      }
    }
    return out;
  }

  std::vector<Json> listFollowers(long long id) {
    std::vector<Json> out;
    auto user = findById(id);
    if (!user || !(*user).contains("followers") || !(*user)["followers"].is_array()) return out;
    for (const auto& fidVal : (*user)["followers"]) {
      if (!fidVal.is_number_integer()) continue;
      long long fid = fidVal.get<long long>();
      if (auto target = findById(fid)) {
        out.push_back({
          {"id", target->value("id", 0LL)},
          {"name", target->value("name", "")},
          {"handle", target->value("handle", "")}
        });
      }
    }
    return out;
  }

  std::vector<Json> suggestions(long long exclude, int limit = 3) {
    auto cur = findById(exclude);
    std::set<long long> followingSet;
    if (cur && cur->contains("following") && (*cur)["following"].is_array()) {
      for (const auto& f : (*cur)["following"]) {
        if (f.is_number_integer()) followingSet.insert(f.get<long long>());
      }
    }
    auto candidates = collection_.find([exclude, &followingSet](const Json& u) {
      if (u.value("is_guest", 0) != 0) return false;
      long long uid = u.value("id", 0LL);
      if (uid == exclude) return false;
      if (followingSet.count(uid)) return false;
      return true;
    });
    std::vector<Json> out;
    for (const auto& u : candidates) {
      out.push_back({
        {"id", u.value("id", 0LL)},
        {"name", u.value("name", "")},
        {"handle", u.value("handle", "")}
      });
      if (static_cast<int>(out.size()) >= limit) break;
    }
    return out;
  }

  void follow(long long a, long long b) {
    collection_.updateOne([a](const Json& u) { return u.value("id", 0LL) == a; },
      [b](Json& u) {
        if (!u.contains("following") || !u["following"].is_array()) u["following"] = Json::array();
        auto& arr = u["following"];
        for (const auto& item : arr) {
          if (item.is_number_integer() && item.get<long long>() == b) return;
        }
        arr.push_back(b);
      });
    collection_.updateOne([b](const Json& u) { return u.value("id", 0LL) == b; },
      [a](Json& u) {
        if (!u.contains("followers") || !u["followers"].is_array()) u["followers"] = Json::array();
        auto& arr = u["followers"];
        for (const auto& item : arr) {
          if (item.is_number_integer() && item.get<long long>() == a) return;
        }
        arr.push_back(a);
      });
  }

  void unfollow(long long a, long long b) {
    collection_.updateOne([a](const Json& u) { return u.value("id", 0LL) == a; },
      [b](Json& u) {
        if (!u.contains("following") || !u["following"].is_array()) return;
        auto& arr = u["following"];
        for (auto it = arr.begin(); it != arr.end(); ++it) {
          if (it->is_number_integer() && it->get<long long>() == b) {
            arr.erase(it);
            break;
          }
        }
      });
    collection_.updateOne([b](const Json& u) { return u.value("id", 0LL) == b; },
      [a](Json& u) {
        if (!u.contains("followers") || !u["followers"].is_array()) return;
        auto& arr = u["followers"];
        for (auto it = arr.begin(); it != arr.end(); ++it) {
          if (it->is_number_integer() && it->get<long long>() == a) {
            arr.erase(it);
            break;
          }
        }
      });
  }
};
