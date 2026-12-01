#pragma once
#include <functional>
#include <optional>
#include <string>
#include "../core/NoSqlDatabase.hpp"

// Abstract base repository for NoSQL collections (pure virtual entityName makes it non-instantiable).
class BaseRepository {
 protected:
  NoSqlDatabase& db_;
  std::string collectionName_;
  Collection& collection_;

  BaseRepository(NoSqlDatabase& db, std::string collectionName)
      : db_(db), collectionName_(std::move(collectionName)), collection_(db_.collection(collectionName_)) {}

 public:
  virtual ~BaseRepository() = default;
  virtual std::string entityName() const = 0;

  std::optional<Json> findById(long long id) {
    return collection_.findById(id);
  }

  virtual void remove(long long id) {
    collection_.deleteOne([id](const Json& doc) {
      return doc.value("id", 0LL) == id;
    });
  }

  long long count(std::function<bool(const Json&)> predicate = nullptr) {
    return collection_.count(predicate);
  }
};
