// ClubRepository against a real PostgreSQL (issue #53).
#include <gtest/gtest.h>

#include "DatabaseTest.hpp"
#include "repository/ClubRepository.hpp"

namespace matchday::testing {
namespace {

class ClubRepositoryTest : public DatabaseTest {
protected:
    void SetUp() override {
        DatabaseTest::SetUp();
        if (!IsSkipped()) {
            clubs_.emplace(db());
        }
    }
    [[nodiscard]] const repository::ClubRepository& clubs() const {
        return *clubs_;
    }

private:
    std::optional<repository::ClubRepository> clubs_;
};

TEST_F(ClubRepositoryTest, CreateReturnsTheStoredClub) {
    const auto club = run(clubs().create("SV Grün-Weiß Weimar", "Weimar"));

    ASSERT_TRUE(club.has_value());
    EXPECT_GT(club->id, 0);
    EXPECT_EQ(club->name, "SV Grün-Weiß Weimar");  // UTF-8 survives the round trip
    EXPECT_EQ(club->city, "Weimar");

    const auto loaded = run(clubs().findById(club->id));
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->name, club->name);
}

TEST_F(ClubRepositoryTest, CityIsOptional) {
    const auto club = run(clubs().create("FC Ohne Stadt", std::nullopt));

    ASSERT_TRUE(club.has_value());
    EXPECT_FALSE(club->city.has_value());  // SQL NULL -> std::nullopt, not ""
}

// Requirement: duplicate name -> 409 in the API. The repository signals it with
// std::nullopt (ON CONFLICT DO NOTHING) instead of throwing.
TEST_F(ClubRepositoryTest, DuplicateNameReturnsNulloptAndKeepsTheFirstClub) {
    ASSERT_TRUE(run(clubs().create("FC Doppelt", "Erfurt")).has_value());

    EXPECT_FALSE(run(clubs().create("FC Doppelt", "Jena")).has_value());

    EXPECT_EQ(count("SELECT count(*) FROM club"), 1);
    EXPECT_EQ(run(clubs().findAll()).front().city, "Erfurt");
}

TEST_F(ClubRepositoryTest, FindAllIsSortedByName) {
    (void)run(clubs().create("Zebra FC", std::nullopt));
    (void)run(clubs().create("Adler SV", std::nullopt));
    (void)run(clubs().create("Mitte 04", std::nullopt));

    const auto all = run(clubs().findAll());

    ASSERT_EQ(all.size(), 3U);
    EXPECT_EQ(all[0].name, "Adler SV");
    EXPECT_EQ(all[1].name, "Mitte 04");
    EXPECT_EQ(all[2].name, "Zebra FC");
}

TEST_F(ClubRepositoryTest, UnknownIdGivesNullopt) {
    EXPECT_FALSE(run(clubs().findById(424242)).has_value());
}

}  // namespace
}  // namespace matchday::testing
