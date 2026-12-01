#pragma once
#include <set>
#include <vector>
#include "BaseRepository.hpp"

class MessageRepository final : public BaseRepository {
 public:
  explicit MessageRepository(NoSqlDatabase& db) : BaseRepository(db, "messages") {}
  std::string entityName() const override { return "Message"; }

  std::vector<Json> getConversations(long long u) {
    auto allMessages = collection_.find([u](const Json& m) {
      return m.value("sender_id", 0LL) == u || m.value("recipient_id", 0LL) == u;
    });

    std::set<long long> otherIds;
    for (const auto& m : allMessages) {
      long long s = m.value("sender_id", 0LL);
      long long r = m.value("recipient_id", 0LL);
      if (s == u && r != u) otherIds.insert(r);
      else if (r == u && s != u) otherIds.insert(s);
    }

    std::vector<Json> conversations;
    for (long long o : otherIds) {
      auto user = db_.collection("users").findById(o);
      if (!user) continue;

      std::string lastMessage = "";
      long long lastMsgId = 0;
      long long unreadCount = 0;

      for (const auto& m : allMessages) {
        long long s = m.value("sender_id", 0LL);
        long long r = m.value("recipient_id", 0LL);
        if ((s == u && r == o) || (s == o && r == u)) {
          if (m.value("id", 0LL) > lastMsgId) {
            lastMsgId = m.value("id", 0LL);
            lastMessage = m.value("content", "");
          }
        }
        if (s == o && r == u && m.value("read", 0) == 0) {
          unreadCount++;
        }
      }

      conversations.push_back({
        {"id", o},
        {"name", user->value("name", "")},
        {"handle", user->value("handle", "")},
        {"last_message", lastMessage},
        {"unread_count", unreadCount}
      });
    }
    return conversations;
  }

  std::vector<Json> getThread(long long u, long long o) {
    return collection_.find(
      [u, o](const Json& m) {
        long long s = m.value("sender_id", 0LL);
        long long r = m.value("recipient_id", 0LL);
        return (s == u && r == o) || (s == o && r == u);
      },
      [](const Json& a, const Json& b) {
        return a.value("id", 0LL) < b.value("id", 0LL);
      }
    );
  }

  void markRead(long long u, long long o) {
    collection_.updateMany(
      [u, o](const Json& m) {
        return m.value("sender_id", 0LL) == o && m.value("recipient_id", 0LL) == u;
      },
      [](Json& m) { m["read"] = 1; }
    );
  }

  long long unreadTotal(long long u) {
    return collection_.count([u](const Json& m) {
      return m.value("recipient_id", 0LL) == u && m.value("read", 0) == 0;
    });
  }

  Json send(long long s, long long r, const std::string& content) {
    Json doc = {
      {"sender_id", s},
      {"recipient_id", r},
      {"content", content},
      {"read", 0},
      {"created_at", nosql::currentTimestamp()}
    };
    return collection_.insertOne(std::move(doc));
  }
};
