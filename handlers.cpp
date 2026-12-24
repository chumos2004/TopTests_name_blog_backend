#include "handlers.hpp"
#include "models.hpp"
#include <regex>
#include <unordered_map>
#include <mutex>
#include <random>
#include <fstream>
#include <filesystem>

static std::unordered_map<std::string, int> g_tokens;
static std::mutex g_tokenMutex;

static std::string makeToken() {
    static const char* cs = "0123456789abcdef";
    std::string t;
    std::mt19937 rng(std::random_device{}());
    for (int i = 0; i < 32; ++i) t.push_back(cs[rng() % 16]);
    return t;
}

static int authUser(const httplib::Request& req) {
    auto it = req.headers.find("X-Auth-Token");
    if (it == req.headers.end()) return -1;
    std::lock_guard<std::mutex> lk(g_tokenMutex);
    auto f = g_tokens.find(it->second);
    return f == g_tokens.end() ? -1 : f->second;
}

static void sendError(httplib::Response& res, int status, const std::string& msg) {
    res.status = status;
    res.set_content(
        json{ { "error", "error" },{ "code", status },{ "message", msg } }.dump(),
        "application/json"
    );
}

static void sendValidationError(httplib::Response& res, const std::string& msg, const std::string& path = "") {
    json errs = json::array();
    errs.push_back({ { "message", msg },{ "path", path },{ "code", "validation" } });
    res.status = 400;
    res.set_content(
        json{ { "error", "validation unsuccessful" },{ "code", 400 },{ "message", errs } }.dump(),
        "application/json"
    );
}

static bool validUsername(const std::string& s) {
    static std::regex re("^[A-Za-z0-9]{3,20}$");
    return std::regex_match(s, re);
}

static bool validPassword(const std::string& s) {
    if (s.size() < 8 || s.size() > 12) return false;
    bool upper = false, lower = false, digit = false, special = false;
    for (unsigned char c : s) {
        if (c >= 'A' && c <= 'Z') upper = true;
        else if (c >= 'a' && c <= 'z') lower = true;
        else if (c >= '0' && c <= '9') digit = true;
        else special = true;
    }
    return upper && lower && digit && special;
}

static bool validPhone(const std::string& s) {
    static std::regex re("^\\+[0-9]{11}$");
    return std::regex_match(s, re);
}

static bool validBirth(const std::string& s, std::string& err) {
    static std::regex re("^\\d{4}-\\d{2}-\\d{2}$");
    if (!std::regex_match(s, re)) {
        err = "birthDay format YYYY-MM-DD";
        return false;
    }
    int y = std::stoi(s.substr(0, 4));
    int m = std::stoi(s.substr(5, 2));
    int d = std::stoi(s.substr(8, 2));
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    int age = tm.tm_year + 1900 - y;
    if (tm.tm_mon + 1 < m || (tm.tm_mon + 1 == m && tm.tm_mday < d)) age--;
    if (age < 18 || age > 100) {
        err = "age must be 18-100";
        return false;
    }
    return true;
}

void registerHandlers(httplib::Server& svr, Database& db) {

    svr.Post("/api/registration", [&db](const httplib::Request& req, httplib::Response& res) {
        try {
            std::string firstName = req.form.get_field("firstName");
            std::string lastName = req.form.get_field("lastName");
            std::string username = req.form.get_field("username");
            std::string phone = req.form.get_field("phone");
            std::string birthDay = req.form.get_field("birthDay");
            std::string password = req.form.get_field("password");

            if (firstName.empty()) return sendValidationError(res, "firstName required", "firstName");
            if (lastName.empty())  return sendValidationError(res, "lastName required", "lastName");
            if (username.empty())  return sendValidationError(res, "username required", "username");
            if (phone.empty())     return sendValidationError(res, "phone required", "phone");
            if (birthDay.empty())  return sendValidationError(res, "birthDay required", "birthDay");
            if (password.empty())  return sendValidationError(res, "password required", "password");

            if (firstName.size() < 3 || firstName.size() > 20)
                return sendValidationError(res, "firstName 3-20", "firstName");
            if (lastName.size() < 3 || lastName.size() > 20)
                return sendValidationError(res, "lastName 3-20", "lastName");
            if (!validUsername(username))
                return sendValidationError(res, "username latin+digits 3-20", "username");
            if (!validPhone(phone))
                return sendValidationError(res, "phone + and 11 digits", "phone");
            if (!validPassword(password))
                return sendValidationError(res, "password 8-12 upper+lower+digit+special", "password");

            std::string err;
            if (!validBirth(birthDay, err))
                return sendValidationError(res, err, "birthDay");

            if (db.usernameExists(username))
                return sendValidationError(res, "username already taken", "username");
            if (db.phoneExists(phone))
                return sendValidationError(res, "phone already taken", "phone");

            std::string imageUrl;
            if (req.form.has_file("image")) {
                const auto& file = req.form.get_file("image");
                std::filesystem::create_directories("./uploads");
                std::string path = "./uploads/" + file.filename;
                std::ofstream ofs(path, std::ios::binary);
                ofs.write(file.content.data(), (std::streamsize)file.content.size());
                imageUrl = "/uploads/" + file.filename;
            }

            json u = {
                { "username", username },
                { "firstName", firstName },
                { "lastName", lastName },
                { "phone", phone },
                { "birthDay", birthDay },
                { "imageUrl", imageUrl },
                { "password", password },
                { "status", "active" }
            };
            int id = db.createUser(u);
            if (id < 0) return sendError(res, 500, "server error");

            json out = { { "item",{ { "id", id },{ "username", username },{ "status", "active" } } } };
            res.status = 200;
            res.set_content(out.dump(), "application/json");
        }
        catch (...) {
            sendValidationError(res, "bad request");
        }
        });

    svr.Post("/api/login", [&db](const httplib::Request& req, httplib::Response& res) {
        try {
            auto j = json::parse(req.body);
            std::string username = j.value("username", "");
            std::string password = j.value("password", "");
            if (username.empty() || password.empty())
                return sendError(res, 400, "username or password missing");
            if (!validUsername(username))
                return sendError(res, 400, "username latin+digits 3-20");

            auto user = db.findUserByUsername(username);
            auto stored = db.getPasswordHash(username);
            if (!user || !stored || *stored != password)
                return sendError(res, 401, "invalid credentials");

            std::string token = makeToken();
            {
                std::lock_guard<std::mutex> lk(g_tokenMutex);
                g_tokens[token] = (*user)["id"].get<int>();
            }
            json out = {
                { "id", (*user)["id"] },
                { "username", username },
                { "token", token },
                { "roles", json::array({ "R_USER" }) }
            };
            res.status = 200;
            res.set_content(out.dump(), "application/json");
        }
        catch (...) {
            sendError(res, 400, "bad json");
        }
        });

    svr.Post("/api/createPost", [&db](const httplib::Request& req, httplib::Response& res) {
        int uid = authUser(req);
        if (uid < 0) return sendError(res, 403, "unauthorized");
        try {
            std::string title = req.form.get_field("title");
            std::string description = req.form.get_field("description");
            std::string content = req.form.get_field("content");

            if (title.empty() || description.empty() || content.empty())
                return sendError(res, 400, "fill all fields");
            if (title.size() > 40)
                return sendError(res, 400, "title max 40");
            if (description.size() > 100)
                return sendError(res, 400, "description max 100");
            if (content.size() > 1000)
                return sendError(res, 400, "content max 1000");

            std::string imageUrl;
            if (req.form.has_file("image")) {
                const auto& file = req.form.get_file("image");
                std::filesystem::create_directories("./uploads");
                std::string path = "./uploads/" + file.filename;
                std::ofstream ofs(path, std::ios::binary);
                ofs.write(file.content.data(), (std::streamsize)file.content.size());
                imageUrl = "/uploads/" + file.filename;
            }

            json p = {
                { "title", title },
                { "description", description },
                { "content", content },
                { "imageUrl", imageUrl },
                { "status", "published" }
            };
            int id = db.createPost(uid, p);
            if (id < 0) return sendError(res, 500, "server error");

            auto post = db.getPost(id);
            json out = { { "item", post.value_or(json{ { "id", id } }) } };
            res.status = 200;
            res.set_content(out.dump(), "application/json");
        }
        catch (...) {
            sendError(res, 400, "bad request");
        }
        });

    svr.Get("/api/posts", [&db](const httplib::Request& req, httplib::Response& res) {
        int uid = authUser(req);
        if (uid < 0) return sendError(res, 403, "unauthorized");
        auto arr = db.listPosts();
        res.status = 200;
        res.set_content(arr.dump(), "application/json");
        });

    svr.Get(R"(/api/posts/(\d+))", [&db](const httplib::Request& req, httplib::Response& res) {
        int uid = authUser(req);
        if (uid < 0) return sendError(res, 403, "unauthorized");
        int id = std::stoi(req.matches[1]);
        auto p = db.getPost(id);
        if (!p) return sendError(res, 404, "post not found");
        res.status = 200;
        res.set_content(p->dump(), "application/json");
        });
}