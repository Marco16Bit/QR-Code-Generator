#include <httplib.h>
#include <libpq-fe.h>
#include <nlohmann/json.hpp>
#include <qrcodegen.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

using json = nlohmann::json;
using qrcodegen::QrCode;

std::string environment_or(const char *name, const char *fallback) {
    const char *value = std::getenv(name);
    return value == nullptr || value[0] == '\0' ? fallback : value;
}

class Database {
public:
    Database() {
        const char *keys[] = {"host", "port", "dbname", "user", "password", nullptr};
        const std::string host = environment_or("PGHOST", "localhost");
        const std::string port = environment_or("PGPORT", "5432");
        const std::string database = environment_or("PGDATABASE", "qrcode");
        const std::string user = environment_or("PGUSER", "qrcode");
        const std::string password = environment_or("PGPASSWORD", "qrcode_dev_password");
        const char *values[] = {
            host.c_str(), port.c_str(), database.c_str(), user.c_str(), password.c_str(), nullptr
        };

        connection_ = PQconnectdbParams(keys, values, 0);
        if (connection_ == nullptr || PQstatus(connection_) != CONNECTION_OK) {
            const std::string message = connection_ == nullptr
                ? "Nu s-a putut aloca conexiunea PostgreSQL."
                : PQerrorMessage(connection_);
            if (connection_ != nullptr) {
                PQfinish(connection_);
                connection_ = nullptr;
            }
            throw std::runtime_error(message);
        }
    }

    ~Database() {
        if (connection_ != nullptr) {
            PQfinish(connection_);
        }
    }

    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    void initialize() {
        std::lock_guard<std::mutex> lock(mutex_);
        execute("CREATE TABLE IF NOT EXISTS qr_codes ("
                "id BIGSERIAL PRIMARY KEY, "
                "content TEXT NOT NULL, "
                "created_at TIMESTAMPTZ NOT NULL DEFAULT NOW())");
    }

    json save(const std::string &content) {
        std::lock_guard<std::mutex> lock(mutex_);
        const char *values[] = {content.c_str()};
        Result result(PQexecParams(
            connection_,
            "INSERT INTO qr_codes (content) VALUES ($1) "
            "RETURNING id, content, created_at::text",
            1, nullptr, values, nullptr, nullptr, 0
        ), PQclear);
        require_tuples(result.get());

        return {
            {"id", PQgetvalue(result.get(), 0, 0)},
            {"content", PQgetvalue(result.get(), 0, 1)},
            {"created_at", PQgetvalue(result.get(), 0, 2)}
        };
    }

    json list() {
        std::lock_guard<std::mutex> lock(mutex_);
        Result result(PQexec(
            connection_,
            "SELECT id, content, created_at::text FROM qr_codes "
            "ORDER BY created_at DESC, id DESC LIMIT 50"
        ), PQclear);
        require_tuples(result.get());

        json items = json::array();
        for (int row = 0; row < PQntuples(result.get()); ++row) {
            items.push_back({
                {"id", PQgetvalue(result.get(), row, 0)},
                {"content", PQgetvalue(result.get(), row, 1)},
                {"created_at", PQgetvalue(result.get(), row, 2)}
            });
        }
        return items;
    }

    std::string find_content(const std::string &id) {
        std::lock_guard<std::mutex> lock(mutex_);
        const char *values[] = {id.c_str()};
        Result result(PQexecParams(
            connection_,
            "SELECT content FROM qr_codes WHERE id = $1",
            1, nullptr, values, nullptr, nullptr, 0
        ), PQclear);
        require_tuples(result.get());
        if (PQntuples(result.get()) == 0) {
            return {};
        }
        return PQgetvalue(result.get(), 0, 0);
    }

    bool healthy() {
        std::lock_guard<std::mutex> lock(mutex_);
        Result result(PQexec(connection_, "SELECT 1"), PQclear);
        return result != nullptr && PQresultStatus(result.get()) == PGRES_TUPLES_OK;
    }

private:
    using Result = std::unique_ptr<PGresult, decltype(&PQclear)>;

    void execute(const char *query) {
        Result result(PQexec(connection_, query), PQclear);
        if (result == nullptr || PQresultStatus(result.get()) != PGRES_COMMAND_OK) {
            throw std::runtime_error(PQerrorMessage(connection_));
        }
    }

    void require_tuples(PGresult *result) const {
        if (result == nullptr || PQresultStatus(result) != PGRES_TUPLES_OK) {
            throw std::runtime_error(PQerrorMessage(connection_));
        }
    }

    PGconn *connection_ = nullptr;
    std::mutex mutex_;
};

std::string make_qr_svg(const std::string &content) {
    const QrCode qr = QrCode::encodeText(content.c_str(), QrCode::Ecc::MEDIUM);
    constexpr int border = 4;
    const int size = qr.getSize();
    const int dimension = size + border * 2;
    std::ostringstream svg;
    svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 "
        << dimension << ' ' << dimension << "\" shape-rendering=\"crispEdges\">"
        << "<rect width=\"100%\" height=\"100%\" fill=\"#fff\"/>"
        << "<path fill=\"#000\" d=\"";

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size;) {
            if (!qr.getModule(x, y)) {
                ++x;
                continue;
            }

            const int start = x;
            while (x < size && qr.getModule(x, y)) {
                ++x;
            }
            const int run = x - start;
            svg << 'M' << start + border << ' ' << y + border
                << 'h' << run << "v1h-" << run << 'z';
        }
    }

    svg << "\"/></svg>";
    return svg.str();
}

void send_json(httplib::Response &response, int status, const json &body) {
    response.status = status;
    response.set_content(body.dump(), "application/json; charset=utf-8");
}

void send_server_error(httplib::Response &response, const std::exception &error) {
    std::cerr << "Eroare server: " << error.what() << '\n';
    send_json(response, 500, {{"error", "A apărut o eroare internă."}});
}

}  // namespace

int main() {
    std::unique_ptr<Database> database;
    for (int attempt = 1; attempt <= 30; ++attempt) {
        try {
            database = std::make_unique<Database>();
            database->initialize();
            break;
        } catch (const std::exception &error) {
            std::cerr << "Conectare PostgreSQL (" << attempt << "/30): "
                      << error.what() << '\n';
            database.reset();
            if (attempt == 30) {
                return 1;
            }
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }

    httplib::Server server;
    server.set_payload_max_length(16384);
    server.set_mount_point("/", "./public");

    server.Get("/api/health", [&](const httplib::Request &, httplib::Response &response) {
        if (database->healthy()) {
            send_json(response, 200, {{"status", "ok"}});
        } else {
            send_json(response, 503, {{"status", "unavailable"}});
        }
    });

    server.Get("/api/qr", [&](const httplib::Request &, httplib::Response &response) {
        try {
            send_json(response, 200, database->list());
        } catch (const std::exception &error) {
            send_server_error(response, error);
        }
    });

    server.Get(R"(/api/qr/([0-9]+))",
        [&](const httplib::Request &request, httplib::Response &response) {
            try {
                const std::string content = database->find_content(request.matches[1]);
                if (content.empty()) {
                    send_json(response, 404, {{"error", "Codul QR nu a fost găsit."}});
                    return;
                }
                send_json(response, 200, {
                    {"content", content},
                    {"qr_svg", make_qr_svg(content)}
                });
            } catch (const std::exception &error) {
                send_server_error(response, error);
            }
        });

    server.Post("/api/qr", [&](const httplib::Request &request, httplib::Response &response) {
        if (request.body.size() > 16384) {
            send_json(response, 413, {{"error", "Cererea este prea mare."}});
            return;
        }

        try {
            const json body = json::parse(request.body);
            if (!body.is_object() || !body.contains("content") || !body["content"].is_string()) {
                send_json(response, 400, {{"error", "Câmpul «content» este obligatoriu."}});
                return;
            }

            const std::string content = body["content"].get<std::string>();
            if (content.find('\0') != std::string::npos) {
                send_json(response, 400, {{"error", "Textul nu poate conține caracterul NUL."}});
                return;
            }
            if (content.find_first_not_of(" \t\r\n") == std::string::npos) {
                send_json(response, 400, {{"error", "Introdu text sau un URL."}});
                return;
            }
            if (content.size() > 2048) {
                send_json(response, 400, {{"error", "Textul trebuie să aibă cel mult 2048 de octeți."}});
                return;
            }

            std::string svg;
            try {
                svg = make_qr_svg(content);
            } catch (const std::length_error &) {
                send_json(response, 400, {{"error", "Textul este prea lung pentru un cod QR."}});
                return;
            }
            json item = database->save(content);
            item["qr_svg"] = svg;
            send_json(response, 201, item);
        } catch (const json::exception &) {
            send_json(response, 400, {{"error", "Corpul cererii trebuie să fie JSON valid."}});
        } catch (const std::exception &error) {
            send_server_error(response, error);
        }
    });

    const int port = std::stoi(environment_or("PORT", "8080"));
    std::cout << "Serverul QR rulează pe portul " << port << '\n';
    if (!server.listen("0.0.0.0", port)) {
        std::cerr << "Nu s-a putut porni serverul pe portul " << port << ".\n";
        return 1;
    }
    return 0;
}
