#pragma once

#include <exception>

#include "api/Problem.hpp"

namespace matchday::api {

struct MappedError {
    Problem problem;
    bool unexpected = false;  // true -> log the details (they are NOT sent to the client)
};

// Turns an exception that escaped a handler into the response a client gets.
//
//   NotFoundError / ConflictError / UnprocessableError -> 404 / 409 / 422, our message
//   SqlError, SQLSTATE class 23 (FK, UNIQUE, CHECK)    -> 409, generic message
//   BrokenConnection, TimeoutError                     -> 503 "try again" (DB unreachable)
//   anything else (SQL bugs, conversion errors, ...)   -> 500
//
// Only the database being unreachable is a 503: that tells clients and monitoring
// "temporary, retry". A constraint violation or a bug would never fix itself.
[[nodiscard]] MappedError mapException(const std::exception& error);

}  // namespace matchday::api
