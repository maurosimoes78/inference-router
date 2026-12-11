#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include "ir/config/config.hpp"

namespace ir {
namespace {

using nlohmann::json;

json minimal() {
  return json::parse(R"({"backends":[
    {"name":"small","tier":"light","url":"http://127.0.0.1:9001","model":"qwen"},
    {"name":"big","tier":"heavy","url":"http://127.0.0.1:9002"}]})");
}

TEST(Config, AppliesDefaults) {
  const auto config = parse_config(minimal());
  EXPECT_EQ(config.host, "127.0.0.1");
  EXPECT_EQ(config.port, 8080);
  EXPECT_EQ(config.telemetry_mode, "auto");
  EXPECT_EQ(config.routing.estimator, "heuristic");
  ASSERT_EQ(config.backends.size(), 2U);
  EXPECT_EQ(config.backends[0].model, "qwen");
  EXPECT_EQ(config.backends[1].model, "big");  // model defaults to the name
  EXPECT_EQ(config.backends[1].tier, Tier::Heavy);
}

TEST(Config, DropsTrailingSlashFromBackendUrl) {
  auto document = minimal();
  document["backends"][0]["url"] = "http://127.0.0.1:9001/";
  EXPECT_EQ(parse_config(document).backends[0].base_url, "http://127.0.0.1:9001");
}

TEST(Config, ReadsEverySection) {
  auto document = minimal();
  document["listen"] = {{"host", "0.0.0.0"}, {"port", 9000}};
  document["routing"] = {{"estimator", "length"},
                         {"complexity_threshold", 0.6},
                         {"gpu_pressure", {{"enabled", false}, {"max_vram_ratio", 0.8}, {"max_temperature_c", 70}}}};
  document["telemetry"] = {{"mode", "mock"}, {"interval_ms", 250}};
  document["upstream"] = {{"connect_timeout_ms", 100}, {"read_timeout_ms", 200}};
  document["dashboard_dir"] = "dashboard/dist";

  const auto config = parse_config(document);
  EXPECT_EQ(config.host, "0.0.0.0");
  EXPECT_EQ(config.port, 9000);
  EXPECT_EQ(config.routing.estimator, "length");
  EXPECT_DOUBLE_EQ(config.routing.complexity_threshold, 0.6);
  EXPECT_FALSE(config.routing.gpu_pressure_enabled);
  EXPECT_DOUBLE_EQ(config.routing.max_vram_ratio, 0.8);
  EXPECT_EQ(config.routing.max_temperature_c, 70U);
  EXPECT_EQ(config.telemetry_mode, "mock");
  EXPECT_EQ(config.telemetry_interval.count(), 250);
  EXPECT_EQ(config.connect_timeout.count(), 100);
  EXPECT_EQ(config.read_timeout.count(), 200);
  EXPECT_EQ(config.dashboard_dir, "dashboard/dist");
}

struct InvalidCase {
  const char* name;
  const char* patch;  // JSON merged into the minimal document
};

std::ostream& operator<<(std::ostream& out, const InvalidCase& c) { return out << c.name; }

class InvalidConfig : public ::testing::TestWithParam<InvalidCase> {};

TEST_P(InvalidConfig, IsRejected) {
  auto document = minimal();
  document.merge_patch(json::parse(GetParam().patch));
  EXPECT_THROW(parse_config(document), ConfigError) << GetParam().name;
}

INSTANTIATE_TEST_SUITE_P(
    Cases, InvalidConfig,
    ::testing::Values(
        InvalidCase{"no backends", R"({"backends":[]})"},
        InvalidCase{"bad tier", R"({"backends":[{"name":"a","tier":"medium","url":"http://x"}]})"},
        InvalidCase{"bad url", R"({"backends":[{"name":"a","tier":"light","url":"ftp://x"}]})"},
        InvalidCase{"https url", R"({"backends":[{"name":"a","tier":"light","url":"https://x"}]})"},
        InvalidCase{"url path", R"({"backends":[{"name":"a","tier":"light","url":"http://x:8000/v1"}]})"},
        InvalidCase{"url empty host", R"({"backends":[{"name":"a","tier":"light","url":"http://"}]})"},
        InvalidCase{"url bad port", R"({"backends":[{"name":"a","tier":"light","url":"http://h:abc"}]})"},
        InvalidCase{"url huge port", R"({"backends":[{"name":"a","tier":"light","url":"http://h:99999"}]})"},
        InvalidCase{"url mapped ipv4", R"({"backends":[{"name":"a","tier":"light","url":"http://[::ffff:127.0.0.1]:9"}]})"},
        InvalidCase{"url query", R"({"backends":[{"name":"a","tier":"light","url":"http://h?x"}]})"},
        InvalidCase{"url userinfo", R"({"backends":[{"name":"a","tier":"light","url":"http://u@h"}]})"},
        InvalidCase{"float port", R"({"listen":{"port":80.5}})"},
        InvalidCase{"bool port", R"({"listen":{"port":true}})"},
        InvalidCase{"wrapping port", R"({"listen":{"port":4294975488}})"},
        InvalidCase{"empty host", R"({"listen":{"host":""}})"},
        InvalidCase{"huge timeout", R"({"upstream":{"read_timeout_ms":1e30}})"},
        InvalidCase{"estimator", R"({"routing":{"estimator":"oracle"}})"},
        InvalidCase{"vram ratio", R"({"routing":{"gpu_pressure":{"max_vram_ratio":1.5}}})"},
        InvalidCase{"temperature", R"({"routing":{"gpu_pressure":{"max_temperature_c":-1}}})"},
        InvalidCase{"telemetry mode", R"({"telemetry":{"mode":"magic"}})"},
        InvalidCase{"no name", R"({"backends":[{"tier":"light","url":"http://x"}]})"},
        InvalidCase{"duplicate", R"({"backends":[{"name":"a","tier":"light","url":"http://x"},
                                                 {"name":"a","tier":"heavy","url":"http://y"}]})"},
        InvalidCase{"wrong type", R"({"listen":{"port":"eighty"}})"},
        InvalidCase{"port range", R"({"listen":{"port":70000}})"},
        InvalidCase{"threshold", R"({"routing":{"complexity_threshold":1.5}})"},
        InvalidCase{"interval", R"({"telemetry":{"interval_ms":0}})"},
        InvalidCase{"section type", R"({"routing":[]})"},
        InvalidCase{"nested section type", R"({"routing":{"gpu_pressure":5}})"}),
    [](const ::testing::TestParamInfo<InvalidCase>& test_case) {
      std::string name = test_case.param.name;
      for (auto& c : name) {
        if (c == ' ') c = '_';
      }
      return name;
    });

TEST(Config, OverridesGoThroughValidation) {
  auto document = minimal();
  override_setting(document, "listen", "port", 9100);
  override_setting(document, "", "dashboard_dir", "dist");
  const auto config = parse_config(document);
  EXPECT_EQ(config.port, 9100);
  EXPECT_EQ(config.dashboard_dir, "dist");

  override_setting(document, "listen", "port", 70000);
  EXPECT_THROW(parse_config(document), ConfigError);

  document["telemetry"] = 5;
  EXPECT_THROW(override_setting(document, "telemetry", "mode", "mock"), ConfigError);
}

TEST(Config, AppliesCommandLineOverrides) {
  auto document = minimal();
  apply_overrides(document, {std::string("0.0.0.0"), 9200, std::string("mock"), std::nullopt});
  const auto config = parse_config(document);
  EXPECT_EQ(config.host, "0.0.0.0");
  EXPECT_EQ(config.port, 9200);
  EXPECT_EQ(config.telemetry_mode, "mock");
  EXPECT_TRUE(config.dashboard_dir.empty());
}

TEST(Config, AcceptsHostPortAndBracketedIpv6) {
  auto document = minimal();
  document["backends"][0]["url"] = "http://[::1]:8081";
  document["backends"][1]["url"] = "http://gpu-box.local";
  EXPECT_NO_THROW(parse_config(document));
}

TEST(Config, ErrorsNameTheFullField) {
  auto document = minimal();
  document["routing"] = {{"gpu_pressure", {{"max_temperature_c", 1.5}}}};
  try {
    (void)parse_config(document);
    FAIL() << "expected ConfigError";
  } catch (const ConfigError& error) {
    EXPECT_NE(std::string(error.what()).find("routing.gpu_pressure.max_temperature_c"),
              std::string::npos)
        << error.what();
  }
}

TEST(Config, LoadReportsMissingFile) {
  EXPECT_THROW(load_config("does-not-exist.json"), ConfigError);
}

}  // namespace
}  // namespace ir
