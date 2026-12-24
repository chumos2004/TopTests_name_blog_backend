#include "db.hpp"
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#include <sstream>
#include <ctime>
#include <iomanip>
#include <algorithm>
#include <iostream>

static std::string colStr(SQLHSTMT stmt, int col) {
    char buf[4096];
    SQLLEN len = 0;
    SQLGetData(stmt, col, SQL_C_CHAR, buf, sizeof(buf), &len);
    if (len == SQL_NULL_DATA || len < 0) return std::string();
    return std::string(buf, (size_t)len);
}

static int colInt(SQLHSTMT stmt, int col) {
    int v = 0;
    SQLLEN len = 0;
    SQLGetData(stmt, col, SQL_C_SLONG, &v, sizeof(v), &len);
    return v;
}

Database::Database(std::string cs) : connStr_(std::move(cs)) { connect(); }
Database::~Database() { close(); }

void Database::connect() {
    SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv_);
    SQLSetEnvAttr(henv_, SQL_ATTR_ODBC_VERSION, (void*)SQL_OV_ODBC3, 0);
    SQLAllocHandle(SQL_HANDLE_DBC, henv_, &hdbc_);

    SQLSetConnectAttrA(hdbc_, SQL_ATTR_LOGIN_TIMEOUT, (SQLPOINTER)5, 0);

    SQLCHAR out[1024];
    SQLSMALLINT outLen = 0;
    SQLRETURN r = SQLDriverConnectA(
        hdbc_,
        nullptr,
        (SQLCHAR*)connStr_.c_str(),
        SQL_NTS,
        out,
        sizeof(out),
        &outLen,
        SQL_DRIVER_NOPROMPT
    );

    connected_ = (r == SQL_SUCCESS || r == SQL_SUCCESS_WITH_INFO);

    if (!connected_) {
        SQLCHAR sqlState[6] = { 0 }, msg[1024] = { 0 };
        SQLINTEGER nativeError = 0;
        SQLSMALLINT msgLen = 0;
        SQLGetDiagRecA(SQL_HANDLE_DBC, hdbc_, 1,
            sqlState, &nativeError, msg, sizeof(msg), &msgLen);

        std::ostringstream os;
        os << "ODBC connect failed";
        if (sqlState[0]) os << " [" << (char*)sqlState << "]";
        if (nativeError) os << " native=" << nativeError;
        if (msg[0]) os << " | " << (char*)msg;
        lastError_ = os.str();
    }
}

void Database::close() {
    if (hdbc_) {
        SQLDisconnect(hdbc_);
        SQLFreeHandle(SQL_HANDLE_DBC, hdbc_);
        hdbc_ = nullptr;
    }
    if (henv_) {
        SQLFreeHandle(SQL_HANDLE_ENV, henv_);
        henv_ = nullptr;
    }
    connected_ = false;
}

std::string Database::now() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    std::ostringstream os;
    os << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    return os.str();
}

bool Database::usernameExists(const std::string& username) {
    if (!connected_) return false;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql = "SELECT COUNT(*) FROM dbo.users WHERE username = ?";
    SQLPrepareA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 200, 0,
        (SQLPOINTER)username.c_str(), 0, nullptr);
    SQLExecute(stmt);
    int cnt = 0;
    if (SQLFetch(stmt) == SQL_SUCCESS) cnt = colInt(stmt, 1);
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return cnt > 0;
}

bool Database::phoneExists(const std::string& phone) {
    if (!connected_) return false;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql = "SELECT COUNT(*) FROM dbo.users WHERE phone = ?";
    SQLPrepareA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 50, 0,
        (SQLPOINTER)phone.c_str(), 0, nullptr);
    SQLExecute(stmt);
    int cnt = 0;
    if (SQLFetch(stmt) == SQL_SUCCESS) cnt = colInt(stmt, 1);
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return cnt > 0;
}

static json rowToUser(SQLHSTMT stmt) {
    return {
        { "id", colInt(stmt, 1) },
        { "username", colStr(stmt, 2) },
        { "firstName", colStr(stmt, 3) },
        { "lastName", colStr(stmt, 4) },
        { "phone", colStr(stmt, 5) },
        { "birthDay", colStr(stmt, 6) },
        { "imageUrl", colStr(stmt, 7) },
        { "status", colStr(stmt, 8) },
        { "createdAt", colStr(stmt, 9) }
    };
}

std::optional<json> Database::findUserByUsername(const std::string& username) {
    if (!connected_) return std::nullopt;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql =
        "SELECT id, username, first_name, last_name, phone, "
        "CONVERT(varchar(10), birth_date, 23), avatar_url, status, "
        "CONVERT(varchar(33), created_at, 126) "
        "FROM dbo.users WHERE username = ?";
    SQLPrepareA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 200, 0,
        (SQLPOINTER)username.c_str(), 0, nullptr);
    if (SQLExecute(stmt) != SQL_SUCCESS) {
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        return std::nullopt;
    }
    if (SQLFetch(stmt) == SQL_SUCCESS) {
        json j = rowToUser(stmt);
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        return j;
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return std::nullopt;
}

std::optional<std::string> Database::getPasswordHash(const std::string& username) {
    if (!connected_) return std::nullopt;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql = "SELECT password_hash FROM dbo.users WHERE username = ?";
    SQLPrepareA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 200, 0,
        (SQLPOINTER)username.c_str(), 0, nullptr);
    if (SQLExecute(stmt) != SQL_SUCCESS) {
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        return std::nullopt;
    }
    if (SQLFetch(stmt) == SQL_SUCCESS) {
        std::string p = colStr(stmt, 1);
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        return p;
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return std::nullopt;
}

std::optional<json> Database::findUserById(int id) {
    if (!connected_) return std::nullopt;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql =
        "SELECT id, username, first_name, last_name, phone, "
        "CONVERT(varchar(10), birth_date, 23), avatar_url, status, "
        "CONVERT(varchar(33), created_at, 126) "
        "FROM dbo.users WHERE id = ?";
    SQLPrepareA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &id, 0, nullptr);
    if (SQLExecute(stmt) != SQL_SUCCESS) {
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        return std::nullopt;
    }
    if (SQLFetch(stmt) == SQL_SUCCESS) {
        json j = rowToUser(stmt);
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        return j;
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return std::nullopt;
}

int Database::createUser(const json& u) {
    if (!connected_) return -1;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql =
        "INSERT INTO dbo.users (username, first_name, last_name, phone, birth_date, "
        "avatar_url, password_hash, status, created_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?); SELECT SCOPE_IDENTITY();";
    SQLPrepareA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);

    std::string username = u.value("username", "");
    std::string firstName = u.value("firstName", "");
    std::string lastName = u.value("lastName", "");
    std::string phone = u.value("phone", "");
    std::string birthDay = u.value("birthDay", "");
    std::string imageUrl = u.value("imageUrl", "");
    std::string password = u.value("password", "");
    std::string status = u.value("status", "active");
    std::string created = now();

    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 200, 0, (SQLPOINTER)username.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 2, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 200, 0, (SQLPOINTER)firstName.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 3, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 200, 0, (SQLPOINTER)lastName.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 4, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 100, 0, (SQLPOINTER)phone.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 5, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 20, 0, (SQLPOINTER)birthDay.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 6, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 1000, 0, (SQLPOINTER)imageUrl.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 7, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 200, 0, (SQLPOINTER)password.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 8, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 50, 0, (SQLPOINTER)status.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 9, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 50, 0, (SQLPOINTER)created.c_str(), 0, nullptr);

    SQLRETURN r = SQLExecute(stmt);

    if (r != SQL_SUCCESS && r != SQL_SUCCESS_WITH_INFO) {
        SQLCHAR state[6] = { 0 }, msg[1024] = { 0 };
        SQLINTEGER native = 0;
        SQLSMALLINT len = 0;
        SQLGetDiagRecA(SQL_HANDLE_STMT, stmt, 1, state, &native, msg, sizeof(msg), &len);
        std::cerr << "createUser SQL error: " << (char*)state << " | "
            << native << " | " << (char*)msg << std::endl;
    }

    int id = -1;
    if (r == SQL_SUCCESS || r == SQL_SUCCESS_WITH_INFO) {
        SQLMoreResults(stmt);
        if (SQLFetch(stmt) == SQL_SUCCESS) id = colInt(stmt, 1);
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return id;
}

static json rowToPost(SQLHSTMT stmt) {
    return {
        { "id", colInt(stmt, 1) },
        { "authorId", colInt(stmt, 2) },
        { "title", colStr(stmt, 3) },
        { "description", colStr(stmt, 4) },
        { "content", colStr(stmt, 5) },
        { "mainImage",{ { "id", 0 },{ "cdnUrl", colStr(stmt, 6) } } },
        { "createdAt", colStr(stmt, 7) }
    };
}

json Database::listPosts() {
    json arr = json::array();
    if (!connected_) return arr;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql =
        "SELECT id, author_id, title, description, content, image_url, "
        "CONVERT(varchar(33), created_at, 126) "
        "FROM dbo.posts ORDER BY created_at DESC";
    SQLExecDirectA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);
    while (SQLFetch(stmt) == SQL_SUCCESS) arr.push_back(rowToPost(stmt));
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return arr;
}

std::optional<json> Database::getPost(int id) {
    if (!connected_) return std::nullopt;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql =
        "SELECT id, author_id, title, description, content, image_url, "
        "CONVERT(varchar(33), created_at, 126) "
        "FROM dbo.posts WHERE id = ?";
    SQLPrepareA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);
    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &id, 0, nullptr);
    if (SQLExecute(stmt) == SQL_SUCCESS && SQLFetch(stmt) == SQL_SUCCESS) {
        json j = rowToPost(stmt);
        SQLFreeHandle(SQL_HANDLE_STMT, stmt);
        return j;
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return std::nullopt;
}

int Database::createPost(int authorId, const json& p) {
    if (!connected_) return -1;
    SQLHSTMT stmt = nullptr;
    SQLAllocHandle(SQL_HANDLE_STMT, hdbc_, &stmt);
    std::string sql =
        "INSERT INTO dbo.posts (author_id, title, description, content, image_url, status, created_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?); SELECT SCOPE_IDENTITY();";
    SQLPrepareA(stmt, (SQLCHAR*)sql.c_str(), SQL_NTS);

    std::string title = p.value("title", "");
    std::string description = p.value("description", "");
    std::string content = p.value("content", "");
    std::string imageUrl = p.value("imageUrl", "");
    std::string status = p.value("status", "published");
    std::string created = now();

    SQLBindParameter(stmt, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &authorId, 0, nullptr);
    SQLBindParameter(stmt, 2, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 200, 0, (SQLPOINTER)title.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 3, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 500, 0, (SQLPOINTER)description.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 4, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 4000, 0, (SQLPOINTER)content.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 5, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 1000, 0, (SQLPOINTER)imageUrl.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 6, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 50, 0, (SQLPOINTER)status.c_str(), 0, nullptr);
    SQLBindParameter(stmt, 7, SQL_PARAM_INPUT, SQL_C_CHAR, SQL_VARCHAR, 50, 0, (SQLPOINTER)created.c_str(), 0, nullptr);

    SQLRETURN r = SQLExecute(stmt);

    if (r != SQL_SUCCESS && r != SQL_SUCCESS_WITH_INFO) {
        SQLCHAR state[6] = { 0 }, msg[1024] = { 0 };
        SQLINTEGER native = 0;
        SQLSMALLINT len = 0;
        SQLGetDiagRecA(SQL_HANDLE_STMT, stmt, 1, state, &native, msg, sizeof(msg), &len);
        std::cerr << "createPost SQL error: " << (char*)state << " | "
            << native << " | " << (char*)msg << std::endl;
    }

    int id = -1;
    if (r == SQL_SUCCESS || r == SQL_SUCCESS_WITH_INFO) {
        SQLMoreResults(stmt);
        if (SQLFetch(stmt) == SQL_SUCCESS) id = colInt(stmt, 1);
    }
    SQLFreeHandle(SQL_HANDLE_STMT, stmt);
    return id;
}