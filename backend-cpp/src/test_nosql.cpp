#include <cassert>
#include <iostream>
#include <filesystem>
#include "core/NoSqlDatabase.hpp"
#include "core/Crypto.hpp"
#include "repositories/UserRepository.hpp"
#include "repositories/TweetRepository.hpp"
#include "repositories/NotificationRepository.hpp"
#include "repositories/MessageRepository.hpp"

int main() {
  std::cout << "=== Running Pulse NoSQL Test Suite ===" << std::endl;
  std::string testDir = "test_data_nosql";
  std::filesystem::remove_all(testDir);

  NoSqlDatabase db(testDir);
  db.initSchema();

  UserRepository users(db);
  TweetRepository tweets(db);
  NotificationRepository notifications(db);
  MessageRepository messages(db);

  // 1. Test Users
  std::cout << "Testing UserRepository..." << std::endl;
  Json u1 = users.create("Alice", "alice", "alice@test.com", "hash1");
  Json u2 = users.create("Bob", "bob", "bob@test.com", "hash2");
  assert(u1["id"].get<long long>() == 1);
  assert(u2["id"].get<long long>() == 2);
  assert(users.findByEmail("alice@test.com").has_value());
  assert(users.findByHandle("bob").has_value());

  // Test Follow
  assert(!users.isFollowing(1, 2));
  users.follow(1, 2);
  assert(users.isFollowing(1, 2));
  assert(users.followingCount(1) == 1);
  assert(users.followerCount(2) == 1);
  users.unfollow(1, 2);
  assert(!users.isFollowing(1, 2));
  assert(users.followingCount(1) == 0);

  // Test Reset Code
  users.saveResetCode(1, "codehash123", static_cast<long long>(std::time(nullptr)) + 300);
  assert(users.consumeResetCode(1, "codehash123", static_cast<long long>(std::time(nullptr))));
  assert(!users.consumeResetCode(1, "codehash123", static_cast<long long>(std::time(nullptr))));

  std::cout << "UserRepository OK!" << std::endl;

  // 2. Test Tweets
  std::cout << "Testing TweetRepository..." << std::endl;
  auto t1 = tweets.create(1, "First post on NoSQL!", "Wholesome", "Just sharing", nullptr, nullptr, 0, nullptr);
  assert(t1.has_value());
  assert(t1->id() == 1);
  assert(t1->content() == "First post on NoSQL!");

  // Like & Retweet
  assert(tweets.toggleLike(2, 1) == true);
  assert(tweets.toggleLike(2, 1) == false);
  assert(tweets.toggleLike(2, 1) == true); // liked by user 2

  // Reactions
  tweets.setReaction(2, 1, "❤️");
  auto sum = tweets.getReactionSummary(1);
  assert(!sum.empty());
  assert(sum[0]["emoji"] == "❤️");

  // Feed
  auto feed = tweets.getFeed(2, "All", 20, 0);
  assert(feed.size() == 1);
  assert(feed[0].id() == 1);
  assert(feed[0].toJson()["likedByMe"] == true);

  // Reply
  auto reply = tweets.create(2, "Great post!", "Wholesome", "Just sharing", nullptr, 1, 0, nullptr);
  assert(reply.has_value());
  auto replies = tweets.getReplies(1, 2);
  assert(replies.size() == 1);
  assert(replies[0].id() == reply->id());

  std::cout << "TweetRepository OK!" << std::endl;

  // 3. Test Messages
  std::cout << "Testing MessageRepository..." << std::endl;
  messages.send(1, 2, "Hello Bob!");
  auto convos = messages.getConversations(2);
  assert(convos.size() == 1);
  assert(convos[0]["unread_count"].get<long long>() == 1);
  auto thread = messages.getThread(2, 1);
  assert(thread.size() == 1);
  messages.markRead(2, 1);
  assert(messages.unreadTotal(2) == 0);
  std::cout << "MessageRepository OK!" << std::endl;

  // 4. Test Notifications
  std::cout << "Testing NotificationRepository..." << std::endl;
  notifications.create(1, "like", 2, 1);
  auto notifs = notifications.getForUser(1);
  assert(notifs.size() == 1);
  assert(notifs[0]->getMessage() == "Bob liked your post");
  notifications.markAllRead(1);
  std::cout << "NotificationRepository OK!" << std::endl;

  // 5. Test Cascade Delete
  std::cout << "Testing Cascade Delete..." << std::endl;
  tweets.remove(1);
  assert(!tweets.getById(1, 1).has_value());
  assert(!tweets.getById(reply->id(), 1).has_value()); // child reply also removed
  assert(notifications.getForUser(1).empty()); // dependent notification removed

  std::cout << "Cascade Delete OK!" << std::endl;

  // Clean up test dir
  std::filesystem::remove_all(testDir);
  std::cout << "=== ALL NOSQL TESTS PASSED SUCCESSFULLY! ===" << std::endl;
  return 0;
}
