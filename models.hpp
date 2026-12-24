#pragma once
#include <string>
#include "json.hpp"

using json = nlohmann::json;

struct RegisterForm {
    std::string firstName, lastName, username, phone, birthDay, password;
    std::string imageUrl;
};

struct LoginRequest {
    std::string username, password;
};

struct CreatePostForm {
    std::string title, description, content, imageUrl;
};