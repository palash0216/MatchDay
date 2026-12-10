#pragma once

#include <stdexcept>

namespace matchday::service {

// Errors a service can report WITHOUT knowing anything about HTTP.
// The global exception handler in main.cpp turns them into status codes:
//   NotFoundError -> 404, ConflictError -> 409, UnprocessableError -> 422.
// Their messages are written by us and safe to show to API clients.

struct NotFoundError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct ConflictError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct UnprocessableError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

}  // namespace matchday::service
