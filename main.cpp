#include "httplib.h"
#include "db.hpp"
#include "handlers.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <filesystem>

int main() {
    setlocale(LC_ALL, "ru");
    std::cout << "Working dir: " << std::filesystem::current_path() << std::endl;
    std::string conn =
        "DRIVER={ODBC Driver 18 for SQL Server};"
        "SERVER=localhost,1433;"
        "DATABASE=TopTestDB;"
        "Trusted_Connection=yes;"
        "TrustServerCertificate=yes;"
        "Encrypt=no;";

    Database db(conn);
    if (!db.isConnected()) {
        std::cerr << "DB connection failed: " << db.lastError() << std::endl;
        std::cerr << "Check: Get-Service MSSQLSERVER; netstat -ano | findstr :1433" << std::endl;
    }
    else {
        std::cout << "DB connected" << std::endl;
    }

    httplib::Server svr;

    // CORS
    svr.set_pre_routing_handler([](const httplib::Request& req, httplib::Response& res) {
        res.set_header("Access-Control-Allow-Origin", "*");
        res.set_header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
        res.set_header("Access-Control-Allow-Headers", "Content-Type, X-Auth-Token, Authorization");
        if (req.method == "OPTIONS") {
            res.status = 204;
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
        });

    registerHandlers(svr, db);

    svr.set_mount_point("/uploads", "./uploads");

    svr.Get("/swagger.yaml", [](const httplib::Request&, httplib::Response& res) {
        std::ifstream f("./swagger.yaml");
        if (!f) { res.status = 404; return; }
        std::stringstream ss;
        ss << f.rdbuf();
        res.set_content(ss.str(), "application/yaml");
        });

    svr.Get("/docs", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(R"HTML(<!DOCTYPE html>
<html>
<head>
  <title>TopTest Blog API</title>
  <link rel="stylesheet" href="https://unpkg.com/swagger-ui-dist@5/swagger-ui.css">
</head>
<body>
  <div id="swagger-ui"></div>
  <script src="https://unpkg.com/swagger-ui-dist@5/swagger-ui-bundle.js"></script>
  <script>
    window.onload = () => {
      SwaggerUIBundle({ url: "/swagger.yaml", dom_id: "#swagger-ui" });
    };
  </script>
</body>
</html>)HTML", "text/html");
        });

    svr.set_logger([](const httplib::Request& req, const httplib::Response& res) {
        std::cout << "[" << req.method << "] " << req.path << " -> " << res.status << std::endl;
        });

    std::cout << "Server: http://localhost:3000" << std::endl;
    std::cout << "Swagger UI: http://localhost:3000/docs" << std::endl;
    svr.listen("0.0.0.0", 3000);
    return 0;
}