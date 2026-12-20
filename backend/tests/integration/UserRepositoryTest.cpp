// UserRepository + matchday-admin CLI against a real PostgreSQL (issue #62).
#include <gtest/gtest.h>
#include <sys/wait.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>

#include "DatabaseTest.hpp"
#include "repository/UserRepository.hpp"
#include "security/PasswordHasher.hpp"

namespace matchday::testing {
namespace {

using security::Role;

class UserRepositoryTest : public DatabaseTest {
protected:
    void SetUp() override {
        DatabaseTest::SetUp();
        if (!IsSkipped()) {
            users_.emplace(db());
        }
    }
    [[nodiscard]] const repository::UserRepository& users() const {
        return *users_;
    }

    [[nodiscard]] static repository::NewUser newUser(const std::string& email) {
        return {.email = email,
                .displayName = "Test User",
                .passwordHash = "$argon2id$placeholder",
                .roles = {Role::Admin, Role::Coach}};
    }

private:
    std::optional<repository::UserRepository> users_;
};

TEST_F(UserRepositoryTest, CreatedUserIsFoundWithRoles) {
    const auto id = run(users().create(newUser("anna@example.org")));
    ASSERT_TRUE(id.has_value());

    const auto user = run(users().findByEmail("anna@example.org"));

    ASSERT_TRUE(user.has_value());
    EXPECT_EQ(user->id, *id);
    EXPECT_EQ(user->displayName, "Test User");
    EXPECT_EQ(user->roles, (std::vector<Role>{Role::Admin, Role::Coach}));
}

TEST_F(UserRepositoryTest, EmailIsCaseInsensitive) {
    ASSERT_TRUE(run(users().create(newUser("Anna@Example.org"))).has_value());

    EXPECT_TRUE(run(users().findByEmail("anna@EXAMPLE.ORG")).has_value());
    EXPECT_FALSE(run(users().create(newUser("ANNA@example.org"))).has_value());
    EXPECT_EQ(count("SELECT count(*) FROM app_user"), 1);
}

TEST_F(UserRepositoryTest, UnknownEmailGivesNullopt) {
    EXPECT_FALSE(run(users().findByEmail("nobody@example.org")).has_value());
}

TEST_F(UserRepositoryTest, UserWithoutRolesHasEmptyRoleList) {
    auto user = newUser("plain@example.org");
    user.roles.clear();
    const auto id = run(users().create(user));
    ASSERT_TRUE(id.has_value());

    EXPECT_TRUE(run(users().findRoles(*id)).empty());
}

// ---------------------------------------------------------------- the CLI binary

// Runs matchday-admin like a person would, password piped into stdin.
// Returns the exit code; output goes to the test log.
int runAdminCli(const std::string& arguments, const std::string& password) {
    const std::string command = "printf '%s\\n' '" + password + "' | MATCHDAY_DATABASE_URL='" +
                                TestDatabase::instance().url() + "' " + MATCHDAY_ADMIN_BINARY +
                                " " + arguments + " 2>&1";
    FILE* pipe = ::popen(command.c_str(), "r");
    if (pipe == nullptr) {
        return -1;
    }
    std::array<char, 256> buffer{};
    std::string output;
    while (::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        output += buffer.data();
    }
    const int status = ::pclose(pipe);  // waits for the process, returns its status
    std::cout << "[matchday-admin] " << output;
    return WEXITSTATUS(status);
}

TEST_F(UserRepositoryTest, CliCreatesAdminWithHashedPassword) {
    const std::string password = "a-long-admin-password";

    const int exitCode = runAdminCli(
        "create-user --email admin@example.org --name 'First Admin' --role ADMIN", password);

    ASSERT_EQ(exitCode, 0);
    const auto user = run(users().findByEmail("admin@example.org"));
    ASSERT_TRUE(user.has_value());
    EXPECT_EQ(user->roles, std::vector<Role>{Role::Admin});
    // Stored as Argon2id, never in plain text — and it really verifies
    EXPECT_TRUE(user->passwordHash.starts_with("$argon2id$"));
    EXPECT_EQ(user->passwordHash.find(password), std::string::npos);
    EXPECT_TRUE(security::PasswordHasher().verify(password, user->passwordHash));
}

TEST_F(UserRepositoryTest, CliRejectsBadInputAndCreatesNothing) {
    EXPECT_NE(runAdminCli("create-user --email a@example.org --name A", "short"), 0);
    EXPECT_NE(runAdminCli("create-user --email not-an-email --name A", "long enough password"), 0);
    EXPECT_NE(runAdminCli("create-user --email a@example.org --name A --role KING",
                          "long enough password"),
              0);
    EXPECT_NE(runAdminCli("create-user --name A", "long enough password"), 0);
    EXPECT_EQ(count("SELECT count(*) FROM app_user"), 0);
}

TEST_F(UserRepositoryTest, CliRefusesDuplicateEmail) {
    ASSERT_EQ(runAdminCli("create-user --email dup@example.org --name A", "long enough password"),
              0);
    EXPECT_NE(runAdminCli("create-user --email DUP@example.org --name B", "long enough password"),
              0);
    EXPECT_EQ(count("SELECT count(*) FROM app_user"), 1);
}

}  // namespace
}  // namespace matchday::testing
