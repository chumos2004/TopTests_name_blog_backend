#pragma once
#include <string>
#include <optional>
#include "json.hpp"

using json = nlohmann::json;

class Database {
public:
    explicit Database(std::string connectionString);
    ~Database();

    bool isConnected() const { return connected_; }
    std::string lastError() const { return lastError_; }

    bool usernameExists(const std::string& username);
    bool phoneExists(const std::string& phone);
    std::optional<json> findUserByUsername(const std::string& username);
    std::optional<std::string> getPasswordHash(const std::string& username);
    std::optional<json> findUserById(int id);
    int createUser(const json& u);

    json listPosts();
    std::optional<json> getPost(int id);
    int createPost(int authorId, const json& p);

private:
    std::string connStr_;
    bool connected_ = false;
    std::string lastError_;
    void* henv_ = nullptr;
    void* hdbc_ = nullptr;

    void connect();
    void close();
    static std::string now();
};