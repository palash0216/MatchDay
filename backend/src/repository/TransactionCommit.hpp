#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/orm/Exception.h>
#include <drogon/utils/coroutine.h>

#include <coroutine>
#include <memory>
#include <utility>

namespace matchday::repository {

// Why this exists:
// A Drogon transaction commits when its LAST shared_ptr is destroyed, and the COMMIT is
// sent asynchronously. Returning from a repository function therefore does NOT mean the
// data is committed: a query that runs right after (on another pool connection) may not
// see it yet. `co_await commit(std::move(transaction))` waits until COMMIT is done.
//
// Usage: the transaction variable must be the only owner and be moved in.
class CommitAwaiter : public drogon::CallbackAwaiter<bool> {
public:
    explicit CommitAwaiter(std::shared_ptr<drogon::orm::Transaction> transaction)
        : transaction_(std::move(transaction)) {}

    void await_suspend(std::coroutine_handle<> handle) {
        transaction_->setCommitCallback([this, handle](bool committed) {
            if (committed) {
                setValue(true);
            } else {
                setException(
                    std::make_exception_ptr(drogon::orm::Failure("Transaction commit failed")));
            }
            handle.resume();
        });
        transaction_.reset();  // last owner gone -> Drogon sends COMMIT now
    }

private:
    std::shared_ptr<drogon::orm::Transaction> transaction_;
};

[[nodiscard]] inline CommitAwaiter commit(std::shared_ptr<drogon::orm::Transaction> transaction) {
    return CommitAwaiter(std::move(transaction));
}

}  // namespace matchday::repository
