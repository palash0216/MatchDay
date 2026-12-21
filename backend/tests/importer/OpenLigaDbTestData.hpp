#pragma once

#include <json/json.h>

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

// Access to the RECORDED OpenLigaDB responses in tests/data/openligadb, and a way to
// change them: load as JSON, break exactly one thing, write back.
namespace matchday::importer::testdata {

inline std::string readFile(const std::string& name) {
    std::ifstream in(std::string(MATCHDAY_TEST_DATA_DIR) + "/openligadb/" + name, std::ios::binary);
    if (!in) {
        throw std::runtime_error("missing test data file " + name);
    }
    std::ostringstream content;
    content << in.rdbuf();
    return content.str();
}

inline std::string teamsJson() {
    return readFile("bl1-2024-teams.json");
}
inline std::string matchesJson() {
    return readFile("bl1-2024-matchday1.json");
}

inline Json::Value parse(const std::string& text) {
    Json::Value root;
    std::string errors;
    std::istringstream stream(text);
    if (!Json::parseFromStream(Json::CharReaderBuilder{}, stream, &root, &errors)) {
        throw std::runtime_error("test data is not JSON: " + errors);
    }
    return root;
}

inline std::string write(const Json::Value& value) {
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString(builder, value);
}

}  // namespace matchday::importer::testdata
