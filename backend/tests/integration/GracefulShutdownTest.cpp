// SIGTERM against the REAL server binary, started as its own process: exactly what
// Docker (docker stop) and Kubernetes do. In-process tests cannot send a signal to
// the server without killing the test run itself.
#include <drogon/HttpClient.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <trantor/net/EventLoopThread.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <future>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "ApiTestBase.hpp"

namespace matchday::testing {
namespace {

using namespace std::chrono_literals;

// The matchday binary in its own process, with its own config file and log file
class ServerProcess {
public:
    explicit ServerProcess(const std::string& databaseUrl,
                           const std::vector<std::string>& extraEnv = {})
        : port_(findFreePort()) {
        const auto base =
            std::filesystem::temp_directory_path() /
            ("matchday-shutdown-" + std::to_string(::getpid()) + "-" + std::to_string(port_));
        config_ = base.string() + ".json";
        log_ = base.string() + ".log";
        std::ofstream(config_) << R"({"listeners":[{"address":"127.0.0.1","port":)" << port_
                               << R"(}],"app":{"number_of_threads":2,"log":{"log_level":"INFO"}}})";

        std::vector<std::string> env{"MATCHDAY_DATABASE_URL=" + databaseUrl,
                                     std::string("MATCHDAY_JWT_SECRET=") + kTestJwtSecret};
        env.insert(env.end(), extraEnv.begin(), extraEnv.end());
        std::vector<char*> envp;
        envp.reserve(env.size() + 1);
        for (auto& entry : env) {
            envp.push_back(entry.data());
        }
        envp.push_back(nullptr);
        std::string binary = MATCHDAY_SERVER_BINARY;
        std::array<char*, 3> argv{binary.data(), config_.data(), nullptr};

        posix_spawn_file_actions_t actions{};
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, log_.c_str(),
                                         O_WRONLY | O_CREAT | O_TRUNC, 0600);
        posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
        const int error =
            ::posix_spawn(&pid_, binary.c_str(), &actions, nullptr, argv.data(), envp.data());
        posix_spawn_file_actions_destroy(&actions);
        if (error != 0) {
            throw std::runtime_error("could not start " + binary);
        }
    }
    ServerProcess(const ServerProcess&) = delete;
    ServerProcess& operator=(const ServerProcess&) = delete;
    ServerProcess(ServerProcess&&) = delete;
    ServerProcess& operator=(ServerProcess&&) = delete;

    ~ServerProcess() {
        if (!exitStatus_) {
            ::kill(pid_, SIGKILL);  // a failed test must not leave a server behind
            ::waitpid(pid_, nullptr, 0);
        }
        std::filesystem::remove(config_);
        std::filesystem::remove(log_);
    }

    [[nodiscard]] std::string url() const {
        return "http://127.0.0.1:" + std::to_string(port_);
    }

    void signal(int sig) const {
        ::kill(pid_, sig);
    }

    // The exit code, or nullopt if it is still running after `timeout`
    std::optional<int> waitForExit(std::chrono::milliseconds timeout) {
        const auto until = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < until) {
            int status = 0;
            if (::waitpid(pid_, &status, WNOHANG) == pid_) {
                exitStatus_ = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
                return exitStatus_;
            }
            std::this_thread::sleep_for(20ms);
        }
        return std::nullopt;
    }

    [[nodiscard]] std::string log() const {
        std::ifstream in(log_);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }

private:
    std::uint16_t port_;
    std::string config_;
    std::string log_;
    pid_t pid_ = 0;
    std::optional<int> exitStatus_;
};

class GracefulShutdownTest : public ApiTest {
protected:
    void SetUp() override {
        ApiTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        loop_.run();
        server_.emplace(TestDatabase::instance().url(), extraEnv());
        for (int i = 0; i < 200 && call(drogon::Get, "/api/v1/health").first != 200; ++i) {
            std::this_thread::sleep_for(50ms);
        }
        ASSERT_EQ(call(drogon::Get, "/api/v1/health/ready").first, 200) << server_->log();
    }

    void TearDown() override {
        if (HasFailure() && server_) {
            std::cout << "--- server log ---\n" << server_->log();
        }
        server_.reset();
    }

    // Each call on its OWN connection: on one connection HTTP/1.1 answers in order, so
    // a quick request would wait behind the slow one and prove nothing
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): path, body like every client
    std::pair<int, Json::Value> call(drogon::HttpMethod method, const std::string& path,
                                     const std::string& body = "", const Bearer& auth = {}) {
        auto client = drogon::HttpClient::newHttpClient(server_->url(), loop_.getLoop());
        auto request = drogon::HttpRequest::newHttpRequest();
        request->setMethod(method);
        request->setPath(path);
        if (!body.empty()) {
            request->setBody(body);
            request->setContentTypeCode(drogon::CT_APPLICATION_JSON);
        }
        if (!auth.token.empty()) {
            request->addHeader("Authorization", "Bearer " + auth.token);
        }
        const auto [result, response] = client->sendRequest(request, 30.0);
        if (result != drogon::ReqResult::Ok || !response) {
            return {0, {}};  // connection refused: not (yet / any more) listening
        }
        Json::Value json;
        if (const auto parsed = response->getJsonObject()) {
            json = *parsed;
        }
        return {static_cast<int>(response->statusCode()), json};
    }

    // Generous by default, so a slow machine finishes the work instead of hitting the
    // deadline; ShutdownDeadlineTest overrides it
    [[nodiscard]] virtual std::vector<std::string> extraEnv() const {
        return {"MATCHDAY_SHUTDOWN_TIMEOUT_SECONDS=30"};
    }

    // A forecast that keeps the simulation thread busy for a while
    std::future<std::pair<int, Json::Value>> startForecast(int iterations) {
        const auto season = playedSeason(18);
        const auto admin = asAdmin();  // same JWT secret and database as the test server
        const auto path = seasonPath(season.seasonId, "/simulations");
        const auto body = R"({"iterations": )" + std::to_string(iterations) + R"(, "seed": 7})";
        return std::async(std::launch::async, [this, path, body, admin] {
            return call(drogon::Post, path, body, admin);
        });
    }

    trantor::EventLoopThread loop_{"shutdown-test-client"};
    std::optional<ServerProcess> server_;
};

TEST_F(GracefulShutdownTest, AnIdleServerStopsAtOnce) {
    server_->signal(SIGTERM);
    EXPECT_EQ(server_->waitForExit(2s), 0) << server_->log();
}

// docker stop during a forecast: the forecast is finished and answered, the server
// says "not ready" in the meantime, and then exits cleanly
TEST_F(GracefulShutdownTest, ARunningRequestIsFinishedBeforeTheServerExits) {
    auto slow = startForecast(300000);   // seconds on a debug build, also on fast machines
    std::this_thread::sleep_for(300ms);  // the forecast is running now
    ASSERT_EQ(slow.wait_for(0s), std::future_status::timeout) << "forecast too fast to test";

    server_->signal(SIGTERM);
    std::this_thread::sleep_for(100ms);

    const auto [readyStatus, ready] = call(drogon::Get, "/api/v1/health/ready");
    EXPECT_EQ(readyStatus, 503) << "a load balancer must stop sending traffic";
    EXPECT_EQ(ready["status"].asString(), "shutting-down");
    EXPECT_EQ(call(drogon::Get, "/api/v1/health").first, 200) << "still alive while draining";

    const auto [status, forecast] = slow.get();
    EXPECT_EQ(status, 201) << "the running forecast must be completed and answered";
    EXPECT_EQ(forecast["iterations"].asInt(), 300000);

    EXPECT_EQ(server_->waitForExit(10s), 0);
    EXPECT_NE(server_->log().find("all requests and imports finished"), std::string::npos)
        << "it finished the work, it did not hit the deadline";
}

// Ctrl+C twice: "I really mean it". No waiting for the forecast; exit code 1 says
// the stop was forced.
TEST_F(GracefulShutdownTest, ASecondSignalExitsAtOnce) {
    auto slow = startForecast(1000000);
    std::this_thread::sleep_for(500ms);
    server_->signal(SIGTERM);
    std::this_thread::sleep_for(200ms);
    server_->signal(SIGINT);
    EXPECT_EQ(server_->waitForExit(2s), 1) << server_->log();
    EXPECT_NE(server_->log().find("second stop signal"), std::string::npos);
    EXPECT_EQ(slow.get().first, 0) << "its connection was closed without an answer";
}

class ShutdownDeadlineTest : public GracefulShutdownTest {
protected:
    [[nodiscard]] std::vector<std::string> extraEnv() const override {
        return {"MATCHDAY_SHUTDOWN_TIMEOUT_SECONDS=1"};
    }
};

// Work that does not finish in time must not keep the process alive until SIGKILL
TEST_F(ShutdownDeadlineTest, AfterTheDeadlineTheServerExitsAnyway) {
    auto slow = startForecast(1000000);
    std::this_thread::sleep_for(500ms);
    const auto signalled = std::chrono::steady_clock::now();
    server_->signal(SIGTERM);
    EXPECT_EQ(server_->waitForExit(3s), 1) << server_->log();
    EXPECT_GE(std::chrono::steady_clock::now() - signalled, 900ms) << "it did wait first";
    EXPECT_NE(server_->log().find("deadline reached"), std::string::npos);
    (void)slow.get();
}

}  // namespace
}  // namespace matchday::testing
