#include <httplib.h>
#include <libpq-fe.h>
#include <nlohmann/json.hpp>
#include <qrcodegen.hpp>

#include <chrono>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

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
                "created_at TIMESTAMPTZ NOT NULL DEFAULT NOW(), "
                "token UUID NOT NULL DEFAULT gen_random_uuid(), "
                "expires_at TIMESTAMPTZ)");
        execute("ALTER TABLE qr_codes ADD COLUMN IF NOT EXISTS token UUID");
        execute("ALTER TABLE qr_codes ADD COLUMN IF NOT EXISTS expires_at TIMESTAMPTZ");
        execute("UPDATE qr_codes SET token = gen_random_uuid() WHERE token IS NULL");
        execute("ALTER TABLE qr_codes ALTER COLUMN token SET DEFAULT gen_random_uuid()");
        execute("ALTER TABLE qr_codes ALTER COLUMN token SET NOT NULL");
        execute("CREATE UNIQUE INDEX IF NOT EXISTS qr_codes_token_idx ON qr_codes (token)");
    }

    json save(const std::string &content, const std::optional<int> &expiration_days) {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::string days = expiration_days.has_value()
            ? std::to_string(expiration_days.value())
            : std::string();
        const char *values[] = {content.c_str(), expiration_days.has_value() ? days.c_str() : nullptr};
        Result result(PQexecParams(
            connection_,
            "INSERT INTO qr_codes (content, expires_at) "
            "VALUES ($1, CASE WHEN $2::integer IS NULL THEN NULL "
            "ELSE NOW() + ($2::integer * INTERVAL '1 day') END) "
            "RETURNING id, content, created_at::text, token::text, "
            "CASE WHEN expires_at IS NULL THEN NULL ELSE "
            "to_char(expires_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') END",
            2, nullptr, values, nullptr, nullptr, 0
        ), PQclear);
        require_tuples(result.get());

        json item = {
            {"id", PQgetvalue(result.get(), 0, 0)},
            {"content", PQgetvalue(result.get(), 0, 1)},
            {"created_at", PQgetvalue(result.get(), 0, 2)},
            {"token", PQgetvalue(result.get(), 0, 3)}
        };
        item["expires_at"] = PQgetisnull(result.get(), 0, 4)
            ? json(nullptr)
            : json(PQgetvalue(result.get(), 0, 4));
        return item;
    }

    json list() {
        std::lock_guard<std::mutex> lock(mutex_);
        Result result(PQexec(
            connection_,
            "SELECT id, content, created_at::text, "
            "CASE WHEN expires_at IS NULL THEN NULL ELSE "
            "to_char(expires_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') END "
            "FROM qr_codes "
            "ORDER BY created_at DESC, id DESC LIMIT 50"
        ), PQclear);
        require_tuples(result.get());

        json items = json::array();
        for (int row = 0; row < PQntuples(result.get()); ++row) {
            json item = {
                {"id", PQgetvalue(result.get(), row, 0)},
                {"content", PQgetvalue(result.get(), row, 1)},
                {"created_at", PQgetvalue(result.get(), row, 2)}
            };
            item["expires_at"] = PQgetisnull(result.get(), row, 3)
                ? json(nullptr)
                : json(PQgetvalue(result.get(), row, 3));
            items.push_back(std::move(item));
        }
        return items;
    }

    json find_by_id(const std::string &id) {
        std::lock_guard<std::mutex> lock(mutex_);
        const char *values[] = {id.c_str()};
        Result result(PQexecParams(
            connection_,
            "SELECT content, token::text, "
            "CASE WHEN expires_at IS NULL THEN NULL ELSE "
            "to_char(expires_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') END "
            "FROM qr_codes WHERE id = $1",
            1, nullptr, values, nullptr, nullptr, 0
        ), PQclear);
        require_tuples(result.get());
        if (PQntuples(result.get()) == 0) {
            return nullptr;
        }

        json item = {
            {"content", PQgetvalue(result.get(), 0, 0)},
            {"token", PQgetvalue(result.get(), 0, 1)}
        };
        item["expires_at"] = PQgetisnull(result.get(), 0, 2)
            ? json(nullptr)
            : json(PQgetvalue(result.get(), 0, 2));
        return item;
    }

    json find_by_token(const std::string &token) {
        std::lock_guard<std::mutex> lock(mutex_);
        const char *values[] = {token.c_str()};
        Result result(PQexecParams(
            connection_,
            "SELECT content, expires_at IS NOT NULL AND expires_at <= NOW(), "
            "expires_at IS NULL "
            "FROM qr_codes WHERE token = $1::uuid",
            1, nullptr, values, nullptr, nullptr, 0
        ), PQclear);
        require_tuples(result.get());
        if (PQntuples(result.get()) == 0) {
            return nullptr;
        }

        return {
            {"content", PQgetvalue(result.get(), 0, 0)},
            {"expired", std::string(PQgetvalue(result.get(), 0, 1)) == "t"},
            {"never_expires", std::string(PQgetvalue(result.get(), 0, 2)) == "t"}
        };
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

bool starts_with_case_insensitive(const std::string &value, const std::string &prefix) {
    if (value.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(value[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

bool has_control_characters(const std::string &value) {
    for (const unsigned char character : value) {
        if (std::iscntrl(character)) {
            return true;
        }
    }
    return false;
}

bool is_redirectable_url(const std::string &value) {
    const bool https = starts_with_case_insensitive(value, "https://") && value.size() > 8;
    const bool http = starts_with_case_insensitive(value, "http://") && value.size() > 7;
    return (https || http) && !has_control_characters(value);
}

std::string normalize_destination_url(const std::string &value) {
    if (is_redirectable_url(value)) {
        return value;
    }
    if (value.empty() || value.find("://") != std::string::npos ||
        has_control_characters(value)) {
        return {};
    }
    for (const unsigned char character : value) {
        if (std::isspace(character)) {
            return {};
        }
    }

    const std::size_t authority_end = value.find_first_of("/?#");
    const std::string authority = value.substr(0, authority_end);
    if (authority.find('.') == std::string::npos || authority.front() == '.' ||
        authority.back() == '.' || authority.find("..") != std::string::npos) {
        return {};
    }
    for (const unsigned char character : authority) {
        if (!std::isalnum(character) && character != '.' && character != '-' &&
            character != ':') {
            return {};
        }
    }
    return "https://" + value;
}

std::string html_escape(const std::string &value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character : value) {
        switch (character) {
            case '&': escaped += "&amp;"; break;
            case '<': escaped += "&lt;"; break;
            case '>': escaped += "&gt;"; break;
            case '"': escaped += "&quot;"; break;
            case '\'': escaped += "&#39;"; break;
            default: escaped += character; break;
        }
    }
    return escaped;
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

    std::string public_base_url = environment_or("PUBLIC_BASE_URL", "http://localhost:8080");
    while (!public_base_url.empty() && public_base_url.back() == '/') {
        public_base_url.pop_back();
    }
    if (!is_redirectable_url(public_base_url)) {
        std::cerr << "PUBLIC_BASE_URL trebuie să înceapă cu http:// sau https://.\n";
        return 1;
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

    server.Get(R"(/q/([0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}))",
        [&](const httplib::Request &request, httplib::Response &response) {
            try {
                const json item = database->find_by_token(request.matches[1]);
                if (item.is_null()) {
                    response.status = 404;
                    response.set_content(
                        "<!doctype html><html lang=\"ro\"><meta charset=\"utf-8\">"
                        "<title>Cod QR inexistent</title><p>Acest cod QR nu există.</p></html>",
                        "text/html; charset=utf-8"
                    );
                    return;
                }

                if (item["expired"].get<bool>()) {
                    response.status = 410;
                    response.set_header("Cache-Control", "no-store");
                    response.set_content(
                        "<!doctype html><html lang=\"ro\"><meta charset=\"utf-8\">"
                        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                        "<title>Cod QR expirat</title><h1>Acest cod QR a expirat</h1>"
                        "<p>Linkul nu mai este disponibil.</p></html>",
                        "text/html; charset=utf-8"
                    );
                    return;
                }

                const std::string content = item["content"].get<std::string>();
                const std::string destination = normalize_destination_url(content);
                if (!destination.empty()) {
                    response.status = 302;
                    response.set_header("Location", destination);
                    response.set_header("Cache-Control", "no-store");
                    return;
                }

                response.set_header("Cache-Control", "no-store");
                response.set_content(
                    "<!doctype html><html lang=\"ro\"><meta charset=\"utf-8\">"
                    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
                    "<title>Conținut QR</title><main><h1>Conținutul codului QR</h1><p>" +
                        html_escape(content) + "</p></main></html>",
                    "text/html; charset=utf-8"
                );
            } catch (const std::exception &error) {
                send_server_error(response, error);
            }
        });

    server.Get(R"(/api/qr/([0-9]+))",
        [&](const httplib::Request &request, httplib::Response &response) {
            try {
                const json item = database->find_by_id(request.matches[1]);
                if (item.is_null()) {
                    send_json(response, 404, {{"error", "Codul QR nu a fost găsit."}});
                    return;
                }
                const std::string content = item["content"].get<std::string>();
                const std::string normalized_content = normalize_destination_url(content);
                const std::string qr_target = normalized_content.empty() ? content : normalized_content;
                json result = {
                    {"content", item["content"]},
                    {"expires_at", item["expires_at"]},
                    {"qr_target", qr_target},
                    {"qr_svg", make_qr_svg(qr_target)}
                };
                send_json(response, 200, result);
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

            std::optional<int> expiration_days;
            if (body.contains("expiration_days") && !body["expiration_days"].is_null()) {
                if (!body["expiration_days"].is_number_integer()) {
                    send_json(response, 400, {{"error", "Alege o perioadă validă de expirare."}});
                    return;
                }
                const int days = body["expiration_days"].get<int>();
                if (days != 1 && days != 3 && days != 5 && days != 7) {
                    send_json(response, 400, {{"error", "Perioada trebuie să fie 1, 3, 5 sau 7 zile."}});
                    return;
                }
                expiration_days = days;
            }

            std::string svg;
            json item = database->save(content, expiration_days);
            const std::string normalized_content = normalize_destination_url(content);
            const std::string qr_target = normalized_content.empty() ? content : normalized_content;
            try {
                svg = make_qr_svg(qr_target);
            } catch (const std::length_error &) {
                send_json(response, 400, {{"error", "Nu s-a putut genera codul QR."}});
                return;
            }
            item.erase("token");
            item["qr_target"] = qr_target;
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
