#pragma once
#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "nlohmann/json.hpp"

using Json = nlohmann::json;

namespace nosql {

inline std::string currentTimestamp() {
  std::time_t now = std::time(nullptr);
  std::tm t{};
#ifdef _WIN32
  gmtime_s(&t, &now);
#else
  gmtime_r(&now, &t);
#endif
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
  return buf;
}

inline bool icontains(std::string_view str, std::string_view sub) {
  if (sub.empty()) return true;
  if (sub.size() > str.size()) return false;
  auto it = std::search(
    str.begin(), str.end(),
    sub.begin(), sub.end(),
    [](char ch1, char ch2) {
      return std::tolower(static_cast<unsigned char>(ch1)) == std::tolower(static_cast<unsigned char>(ch2));
    }
  );
  return it != str.end();
}

// Thread-safe JSON Document Collection with disk persistence.
class Collection {
  std::string name_;
  std::filesystem::path filePath_;
  mutable std::mutex mu_;
  std::vector<Json> docs_;
  long long nextId_ = 1;

  void saveUnlocked() {
    std::filesystem::path tmpPath = filePath_;
    tmpPath += ".tmp";
    {
      std::ofstream out(tmpPath, std::ios::out | std::ios::trunc);
      if (out.is_open()) {
        Json arr = Json::array();
        for (const auto& d : docs_) {
          arr.push_back(d);
        }
        out << arr.dump(2);
      }
    }
    std::error_code ec;
    std::filesystem::rename(tmpPath, filePath_, ec);
    if (ec) {
      std::ofstream out(filePath_, std::ios::out | std::ios::trunc);
      if (out.is_open()) {
        Json arr = Json::array();
        for (const auto& d : docs_) {
          arr.push_back(d);
        }
        out << arr.dump(2);
      }
      std::filesystem::remove(tmpPath, ec);
    }
  }

  void loadUnlocked() {
    docs_.clear();
    nextId_ = 1;
    if (!std::filesystem::exists(filePath_)) {
      saveUnlocked();
      return;
    }
    std::ifstream in(filePath_);
    if (!in.is_open()) return;
    try {
      Json j;
      in >> j;
      if (j.is_array()) {
        for (auto& item : j) {
          if (item.is_object()) {
            if (item.contains("id") && item["id"].is_number()) {
              long long id = item["id"].get<long long>();
              nextId_ = std::max(nextId_, id + 1);
            }
            docs_.push_back(std::move(item));
          }
        }
      }
    } catch (const std::exception&) {
      // If corrupted or empty, start clean
    }
  }

 public:
  Collection(std::string name, std::filesystem::path filePath)
      : name_(std::move(name)), filePath_(std::move(filePath)) {
    loadUnlocked();
  }

  const std::string& name() const { return name_; }

  std::optional<Json> findById(long long id) const {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& d : docs_) {
      if (d.value("id", 0LL) == id) return d;
    }
    return std::nullopt;
  }

  std::optional<Json> findOne(std::function<bool(const Json&)> pred) const {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& d : docs_) {
      if (!pred || pred(d)) return d;
    }
    return std::nullopt;
  }

  std::vector<Json> find(
      std::function<bool(const Json&)> pred = nullptr,
      std::function<bool(const Json&, const Json&)> sortComp = nullptr,
      long long limit = -1,
      long long offset = 0) const {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<Json> matches;
    for (const auto& d : docs_) {
      if (!pred || pred(d)) matches.push_back(d);
    }
    if (sortComp) {
      std::stable_sort(matches.begin(), matches.end(), sortComp);
    }
    if (offset > 0) {
      if (offset >= static_cast<long long>(matches.size())) return {};
      matches.erase(matches.begin(), matches.begin() + offset);
    }
    if (limit >= 0 && static_cast<long long>(matches.size()) > limit) {
      matches.resize(static_cast<size_t>(limit));
    }
    return matches;
  }

  long long count(std::function<bool(const Json&)> pred = nullptr) const {
    std::lock_guard<std::mutex> lock(mu_);
    if (!pred) return static_cast<long long>(docs_.size());
    long long c = 0;
    for (const auto& d : docs_) {
      if (pred(d)) c++;
    }
    return c;
  }

  Json insertOne(Json doc) {
    std::lock_guard<std::mutex> lock(mu_);
    if (!doc.contains("id") || !doc["id"].is_number() || doc["id"].get<long long>() <= 0) {
      doc["id"] = nextId_++;
    } else {
      nextId_ = std::max(nextId_, doc["id"].get<long long>() + 1);
    }
    if (!doc.contains("created_at") || doc["created_at"].is_null()) {
      doc["created_at"] = currentTimestamp();
    }
    docs_.push_back(doc);
    saveUnlocked();
    return doc;
  }

  bool updateOne(std::function<bool(const Json&)> pred, std::function<void(Json&)> updateFn) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& d : docs_) {
      if (pred(d)) {
        updateFn(d);
        saveUnlocked();
        return true;
      }
    }
    return false;
  }

  size_t updateMany(std::function<bool(const Json&)> pred, std::function<void(Json&)> updateFn) {
    std::lock_guard<std::mutex> lock(mu_);
    size_t count = 0;
    for (auto& d : docs_) {
      if (!pred || pred(d)) {
        updateFn(d);
        count++;
      }
    }
    if (count > 0) saveUnlocked();
    return count;
  }

  bool deleteOne(std::function<bool(const Json&)> pred) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto it = docs_.begin(); it != docs_.end(); ++it) {
      if (pred(*it)) {
        docs_.erase(it);
        saveUnlocked();
        return true;
      }
    }
    return false;
  }

  size_t deleteMany(std::function<bool(const Json&)> pred) {
    std::lock_guard<std::mutex> lock(mu_);
    size_t orig = docs_.size();
    auto it = std::remove_if(docs_.begin(), docs_.end(), pred);
    docs_.erase(it, docs_.end());
    size_t erased = orig - docs_.size();
    if (erased > 0) saveUnlocked();
    return erased;
  }

  void clear() {
    std::lock_guard<std::mutex> lock(mu_);
    docs_.clear();
    nextId_ = 1;
    saveUnlocked();
  }
};

// Top-level NoSQL Database Engine: manages collections and persistence directory.
class NoSqlDatabase {
  std::filesystem::path dataDir_;
  mutable std::mutex mu_;
  std::unordered_map<std::string, std::unique_ptr<Collection>> collections_;

 public:
  explicit NoSqlDatabase(const std::string& path = "data_nosql") {
    if (path.find(".sqlite") != std::string::npos || path.find(".db") != std::string::npos) {
      dataDir_ = "data_nosql";
    } else {
      dataDir_ = path;
    }
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);
  }

  Collection& collection(const std::string& name) {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = collections_.find(name);
    if (it != collections_.end()) return *(it->second);
    auto coll = std::make_unique<Collection>(name, dataDir_ / (name + ".json"));
    auto& ref = *coll;
    collections_[name] = std::move(coll);
    return ref;
  }

  void initSchema() {
    collection("users");
    collection("tweets");
    collection("notifications");
    collection("messages");
  }
};

} // namespace nosql

using NoSqlDatabase = nosql::NoSqlDatabase;
using Collection = nosql::Collection;
using Database = nosql::NoSqlDatabase;
