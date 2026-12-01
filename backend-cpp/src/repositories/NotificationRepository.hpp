#pragma once
#include <memory>
#include <vector>
#include "BaseRepository.hpp"
#include "../models/Notification.hpp"

class NotificationRepository final : public BaseRepository {
 public:
  explicit NotificationRepository(NoSqlDatabase& db) : BaseRepository(db, "notifications") {}
  std::string entityName() const override { return "Notification"; }

  std::vector<std::unique_ptr<Notification>> getForUser(long long userId) {
    auto docs = collection_.find(
      [userId](const Json& n) { return n.value("user_id", 0LL) == userId; },
      [](const Json& a, const Json& b) { return a.value("id", 0LL) > b.value("id", 0LL); },
      50
    );
    std::vector<std::unique_ptr<Notification>> out;
    for (const auto& r : docs) {
      out.push_back(NotificationFactory::create(r));
    }
    return out;
  }

  void create(long long userId, const std::string& type, long long actorId, Json tweetId = nullptr) {
    auto actor = db_.collection("users").findById(actorId);
    std::string actorName = actor ? actor->value("name", "") : "Unknown";
    std::string actorHandle = actor ? actor->value("handle", "") : "unknown";

    Json doc = {
      {"user_id", userId},
      {"type", type},
      {"actor_id", actorId},
      {"actor_name", actorName},
      {"actor_handle", actorHandle},
      {"tweet_id", tweetId},
      {"read", 0},
      {"created_at", nosql::currentTimestamp()}
    };
    collection_.insertOne(std::move(doc));
  }

  void markAllRead(long long userId) {
    collection_.updateMany(
      [userId](const Json& n) { return n.value("user_id", 0LL) == userId; },
      [](Json& n) { n["read"] = 1; }
    );
  }
};
