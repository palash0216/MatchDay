#include "importer/SafeHttpClient.hpp"

#include <drogon/HttpRequest.h>
#include <trantor/utils/Logger.h>

#include <algorithm>
#include <cctype>
#include <optional>
#include <thread>
#include <utility>

namespace matchday::importer {

namespace {

constexpr std::size_t kMaxPathLength = 200;

std::string lowercase(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// Why one attempt failed, and whether another attempt makes sense
struct Failure {
    FetchError::Kind kind;
    std::string reason;
    bool retryable;
    int status = 0;
    std::optional<std::chrono::seconds> retryAfter = std::nullopt;
};

Failure failureFor(drogon::ReqResult result) {
    switch (result) {
        case drogon::ReqResult::Timeout:
            return {FetchError::Kind::Timeout, "timeout", true};
        case drogon::ReqResult::NetworkFailure:  // refused, reset, closed early
        case drogon::ReqResult::BadResponse:     // garbage instead of HTTP
            return {FetchError::Kind::Network, "network error", true};
        // Drogon reports BOTH "connection refused" and DNS failures this way. Both can be
        // temporary (server restarting, DNS hiccup), so: retry.
        case drogon::ReqResult::BadServerAddress:
            return {FetchError::Kind::Network, "cannot connect", true};
        default:  // HandshakeError, InvalidCertificate, EncryptionFailure: maybe an attack
            return {FetchError::Kind::Tls, "TLS error", false};
    }
}

}  // namespace

SafeHttpClient::SafeHttpClient(HttpClientConfig config, RetryPolicy::Jitter jitter, Sleep sleep)
    : config_(std::move(config)),
      retry_(config_.retry, std::move(jitter)),
      sleep_(std::move(sleep)) {
    loopThread_.run();
    resetConnection();
}

void SafeHttpClient::resetConnection() {
    client_ = drogon::HttpClient::newHttpClient(config_.baseUrl, loopThread_.getLoop());
    client_->setUserAgent(config_.userAgent);
    client_->enableCookies(false);
}

SafeHttpClient::~SafeHttpClient() {
    client_.reset();
}

bool SafeHttpClient::isSafePath(std::string_view path) {
    if (path.empty() || path.size() > kMaxPathLength || path.front() != '/') {
        return false;
    }
    if (path.find("//") != std::string_view::npos) {
        return false;  // "//evil.example/x" would be read as another host by some clients
    }
    // Letters, digits, '/', '-', '_' only. No '.', so no "..", and no '%', '?', '#',
    // '@', ':' or spaces: nothing that could change the host or smuggle a query.
    return std::ranges::all_of(path, [](unsigned char c) {
        return std::isalnum(c) != 0 || c == '/' || c == '-' || c == '_';
    });
}

void SafeHttpClient::realSleep(std::chrono::milliseconds duration) {
    std::this_thread::sleep_for(duration);
}

FetchResponse SafeHttpClient::getJson(const std::string& path) {
    if (!isSafePath(path)) {
        throw FetchError(FetchError::Kind::InvalidPath, "refused unsafe path", 0);
    }
    const double timeoutSeconds = std::chrono::duration<double>(config_.timeout).count();

    for (int attempt = 1;; ++attempt) {
        auto request = drogon::HttpRequest::newHttpRequest();
        request->setMethod(drogon::Get);
        request->setPath(path);
        request->addHeader("Accept", "application/json");

        const auto [result, response] = client_->sendRequest(request, timeoutSeconds);

        Failure failure{FetchError::Kind::Network, "no response", true};
        if (result != drogon::ReqResult::Ok || !response) {
            failure = failureFor(result);
        } else {
            const int status = static_cast<int>(response->statusCode());
            const auto body = response->body();
            if (status == 200) {
                // Not retried: the same request would get the same answer
                if (body.size() > config_.maxBodyBytes) {
                    throw FetchError(
                        FetchError::Kind::TooLarge,
                        "response larger than " + std::to_string(config_.maxBodyBytes) + " bytes",
                        attempt, status);
                }
                if (lowercase(response->getHeader("content-type")).find("json") ==
                    std::string::npos) {
                    throw FetchError(FetchError::Kind::NotJson, "response is not JSON", attempt,
                                     status);
                }
                return FetchResponse{.body = std::string(body), .attempts = attempt};
            }
            failure = {FetchError::Kind::HttpStatus, "HTTP " + std::to_string(status),
                       RetryPolicy::isRetryableStatus(status), status,
                       RetryPolicy::parseRetryAfter(response->getHeader("retry-after"))};
        }

        const auto delay =
            failure.retryable ? retry_.nextDelay(attempt, failure.retryAfter) : std::nullopt;
        if (!delay) {
            throw FetchError(failure.kind,
                             failure.reason + " for " + path + " after " + std::to_string(attempt) +
                                 (attempt == 1 ? " attempt" : " attempts"),
                             attempt, failure.status);
        }
        // A timed-out request is still waiting on its connection, and Drogon would queue
        // the next request BEHIND it, so every retry would time out too (found by
        // TimesOutASlowServerAndRetries). After any failure: start with a fresh connection.
        resetConnection();
        LOG_WARN << "GET " << path << " failed (" << failure.reason << "), attempt " << attempt
                 << " of " << retry_.config().maxAttempts << ", retrying in " << delay->count()
                 << " ms";
        sleep_(*delay);
    }
}

}  // namespace matchday::importer
