#pragma once
#include <algorithm>
#include <map>
#include <vector>
#include "BaseRepository.hpp"
#include "../models/Tweet.hpp"

class TweetRepository final : public BaseRepository {
  Tweet hydrate(const Json& doc, long long viewer) {
    long long id = doc.value("id", 0LL);

    // Likes
    const auto& likesArr = (doc.contains("likes") && doc["likes"].is_array()) ? doc["likes"] : Json::array();
    long long likesCount = static_cast<long long>(likesArr.size());
    bool likedByMe = false;
    for (const auto& u : likesArr) {
      if (u.is_number_integer() && u.get<long long>() == viewer) {
        likedByMe = true;
        break;
      }
    }

    // Retweets
    const auto& retweetsArr = (doc.contains("retweets") && doc["retweets"].is_array()) ? doc["retweets"] : Json::array();
    long long retweetsCount = static_cast<long long>(retweetsArr.size());

    // Replies count: count in tweets collection where reply_to == id
    long long repliesCount = collection_.count([id](const Json& t) {
      return t.contains("reply_to") && t["reply_to"].is_number_integer() && t["reply_to"].get<long long>() == id;
    });

    // Reactions
    const auto& reactionsArr = (doc.contains("reactions") && doc["reactions"].is_array()) ? doc["reactions"] : Json::array();
    std::map<std::string, long long> counts;
    Json myReaction = nullptr;
    for (const auto& r : reactionsArr) {
      if (r.contains("emoji") && r["emoji"].is_string()) {
        std::string emoji = r["emoji"].get<std::string>();
        counts[emoji]++;
        if (r.contains("user_id") && r["user_id"].is_number_integer() && r["user_id"].get<long long>() == viewer) {
          myReaction = emoji;
        }
      }
    }
    Json reactionSummary = Json::array();
    for (const auto& [emoji, c] : counts) {
      reactionSummary.push_back({{"emoji", emoji}, {"count", c}});
    }

    // Co-authors
    Json coAuthors = (doc.contains("co_authors") && doc["co_authors"].is_array()) ? doc["co_authors"] : Json::array();

    // Row representation for Tweet constructor
    Json row = doc;
    if (doc.contains("image_url") && doc["image_url"].is_string()) {
      std::string img = doc["image_url"].get<std::string>();
      row["image_len"] = static_cast<long long>(img.size());
      row["image_url"] = img.substr(0, std::min<size_t>(40, img.size()));
    } else {
      row["image_url"] = nullptr;
      row["image_len"] = 0;
    }

    return Tweet(row, likesCount, retweetsCount, repliesCount, likedByMe, reactionSummary, myReaction, coAuthors);
  }

  std::vector<Tweet> visible(const std::vector<Json>& rows, long long viewer) {
    std::vector<Tweet> out;
    for (const auto& r : rows) {
      Tweet t = hydrate(r, viewer);
      if (t.isVisibleTo(viewer)) out.push_back(std::move(t));
    }
    return out;
  }

 public:
  explicit TweetRepository(NoSqlDatabase& db) : BaseRepository(db, "tweets") {}
  std::string entityName() const override { return "Tweet"; }

  std::vector<Json> getCoAuthors(long long id) {
    auto doc = findById(id);
    if (!doc || !(*doc).contains("co_authors") || !(*doc)["co_authors"].is_array()) return {};
    return (*doc)["co_authors"].get<std::vector<Json>>();
  }

  std::vector<Json> getReactionSummary(long long id) {
    auto doc = findById(id);
    if (!doc || !(*doc).contains("reactions") || !(*doc)["reactions"].is_array()) return {};
    std::map<std::string, long long> counts;
    for (const auto& r : (*doc)["reactions"]) {
      if (r.contains("emoji") && r["emoji"].is_string()) {
        counts[r["emoji"].get<std::string>()]++;
      }
    }
    std::vector<Json> summary;
    for (const auto& [emoji, c] : counts) {
      summary.push_back({{"emoji", emoji}, {"count", c}});
    }
    return summary;
  }

  std::vector<Tweet> getFeed(long long viewer, const std::string& vibe, long long limit, long long offset) {
    auto docs = collection_.find(
      [&](const Json& t) {
        if (t.contains("reply_to") && !t["reply_to"].is_null()) return false;
        if (!vibe.empty() && vibe != "All") {
          return t.value("vibe", "") == vibe;
        }
        return true;
      },
      [](const Json& a, const Json& b) {
        return a.value("id", 0LL) > b.value("id", 0LL);
      }
    );

    std::vector<Tweet> out;
    long long skipped = 0;
    for (const auto& doc : docs) {
      Tweet t = hydrate(doc, viewer);
      if (!t.isVisibleTo(viewer)) continue;
      if (skipped < offset) {
        skipped++;
        continue;
      }
      out.push_back(std::move(t));
      if (static_cast<long long>(out.size()) >= limit) break;
    }
    return out;
  }

  long long latestId() {
    long long maxId = 0;
    auto docs = collection_.find([](const Json& t) {
      return !t.contains("reply_to") || t["reply_to"].is_null();
    });
    for (const auto& d : docs) {
      maxId = std::max(maxId, d.value("id", 0LL));
    }
    return maxId;
  }

  std::vector<Tweet> search(const std::string& q, long long viewer) {
    auto docs = collection_.find(
      [&q](const Json& t) {
        if (t.contains("reply_to") && !t["reply_to"].is_null()) return false;
        return nosql::icontains(t.value("content", ""), q);
      },
      [](const Json& a, const Json& b) {
        return a.value("id", 0LL) > b.value("id", 0LL);
      },
      30
    );
    return visible(docs, viewer);
  }

  std::vector<Tweet> getReplies(long long id, long long viewer) {
    auto docs = collection_.find(
      [id](const Json& t) {
        return t.contains("reply_to") && t["reply_to"].is_number_integer() && t["reply_to"].get<long long>() == id;
      },
      [](const Json& a, const Json& b) {
        return a.value("id", 0LL) < b.value("id", 0LL);
      }
    );
    return visible(docs, viewer);
  }

  std::vector<Tweet> getByAuthor(long long author, long long viewer) {
    auto docs = collection_.find(
      [author](const Json& t) {
        if (t.contains("reply_to") && !t["reply_to"].is_null()) return false;
        return t.value("author_id", 0LL) == author;
      },
      [](const Json& a, const Json& b) {
        return a.value("id", 0LL) > b.value("id", 0LL);
      }
    );
    return visible(docs, viewer);
  }

  std::optional<Tweet> getById(long long id, long long viewer) {
    auto doc = findById(id);
    if (!doc) return std::nullopt;
    return hydrate(*doc, viewer);
  }

  std::optional<Tweet> create(long long author, const std::string& content, const std::string& vibe, const std::string& energy,
                              Json publishAt, Json replyTo, long long coAuthorId, Json imageUrl) {
    auto authorUser = db_.collection("users").findById(author);
    std::string authorName = authorUser ? authorUser->value("name", "") : "Unknown";
    std::string authorHandle = authorUser ? authorUser->value("handle", "") : "unknown";

    Json coauthors = Json::array();
    if (coAuthorId > 0) {
      auto coUser = db_.collection("users").findById(coAuthorId);
      if (coUser) {
        coauthors.push_back({
          {"id", coAuthorId},
          {"name", coUser->value("name", "")},
          {"handle", coUser->value("handle", "")},
          {"status", "pending"}
        });
      }
    }

    Json tweetDoc = {
      {"author_id", author},
      {"author_name", authorName},
      {"author_handle", authorHandle},
      {"content", content},
      {"vibe", vibe},
      {"energy", energy},
      {"publish_at", publishAt},
      {"reply_to", replyTo},
      {"image_url", imageUrl},
      {"created_at", nosql::currentTimestamp()},
      {"likes", Json::array()},
      {"retweets", Json::array()},
      {"reactions", Json::array()},
      {"co_authors", coauthors}
    };

    Json inserted = collection_.insertOne(std::move(tweetDoc));
    return getById(inserted["id"].get<long long>(), author);
  }

  void update(long long id, const std::string& content) {
    collection_.updateOne([id](const Json& t) { return t.value("id", 0LL) == id; },
      [&content](Json& t) { t["content"] = content; });
  }

  void respondToCoauthor(long long tweet, long long user, bool accept) {
    collection_.updateOne([tweet](const Json& t) { return t.value("id", 0LL) == tweet; },
      [user, accept](Json& t) {
        if (t.contains("co_authors") && t["co_authors"].is_array()) {
          for (auto& c : t["co_authors"]) {
            if (c.value("id", 0LL) == user) {
              c["status"] = accept ? "accepted" : "declined";
              break;
            }
          }
        }
      });
  }

  bool toggleLike(long long u, long long t) {
    bool liked = false;
    collection_.updateOne([t](const Json& doc) { return doc.value("id", 0LL) == t; },
      [u, &liked](Json& doc) {
        if (!doc.contains("likes") || !doc["likes"].is_array()) doc["likes"] = Json::array();
        auto& arr = doc["likes"];
        for (auto it = arr.begin(); it != arr.end(); ++it) {
          if (it->is_number_integer() && it->get<long long>() == u) {
            arr.erase(it);
            liked = false;
            return;
          }
        }
        arr.push_back(u);
        liked = true;
      });
    return liked;
  }

  bool toggleRetweet(long long u, long long t) {
    bool retweeted = false;
    collection_.updateOne([t](const Json& doc) { return doc.value("id", 0LL) == t; },
      [u, &retweeted](Json& doc) {
        if (!doc.contains("retweets") || !doc["retweets"].is_array()) doc["retweets"] = Json::array();
        auto& arr = doc["retweets"];
        for (auto it = arr.begin(); it != arr.end(); ++it) {
          if (it->is_number_integer() && it->get<long long>() == u) {
            arr.erase(it);
            retweeted = false;
            return;
          }
        }
        arr.push_back(u);
        retweeted = true;
      });
    return retweeted;
  }

  // Overrides the base remove(): cascades into replies and dependent notifications.
  void remove(long long id) override {
    auto replies = collection_.find([id](const Json& t) {
      return t.contains("reply_to") && t["reply_to"].is_number_integer() && t["reply_to"].get<long long>() == id;
    });
    for (const auto& r : replies) {
      remove(r.value("id", 0LL));
    }
    db_.collection("notifications").deleteMany([id](const Json& n) {
      return n.contains("tweet_id") && n["tweet_id"].is_number_integer() && n["tweet_id"].get<long long>() == id;
    });
    BaseRepository::remove(id);
  }

  Json setReaction(long long user, long long tweet, const std::string& emoji) {
    Json res = emoji;
    collection_.updateOne([tweet](const Json& doc) { return doc.value("id", 0LL) == tweet; },
      [user, &emoji, &res](Json& doc) {
        if (!doc.contains("reactions") || !doc["reactions"].is_array()) doc["reactions"] = Json::array();
        auto& arr = doc["reactions"];
        for (auto it = arr.begin(); it != arr.end(); ++it) {
          if (it->value("user_id", 0LL) == user) {
            if (it->value("emoji", "") == emoji) {
              arr.erase(it);
              res = nullptr;
              return;
            } else {
              (*it)["emoji"] = emoji;
              res = emoji;
              return;
            }
          }
        }
        arr.push_back({{"user_id", user}, {"emoji", emoji}});
        res = emoji;
      });
    return res;
  }

  std::optional<std::string> mediaOf(long long id) {
    auto doc = findById(id);
    if (!doc || !(*doc).contains("image_url") || !(*doc)["image_url"].is_string()) return std::nullopt;
    return (*doc)["image_url"].get<std::string>();
  }

  std::vector<Json> trendingVibes() {
    std::map<std::string, long long> counts;
    auto docs = collection_.find([](const Json& t) {
      return !t.contains("reply_to") || t["reply_to"].is_null();
    });
    for (const auto& d : docs) {
      std::string v = d.value("vibe", "");
      if (!v.empty()) counts[v]++;
    }
    std::vector<std::pair<std::string, long long>> sorted(counts.begin(), counts.end());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
      return a.second > b.second;
    });
    std::vector<Json> out;
    for (size_t i = 0; i < std::min<size_t>(5, sorted.size()); ++i) {
      out.push_back({{"vibe", sorted[i].first}, {"count", sorted[i].second}});
    }
    return out;
  }
};
