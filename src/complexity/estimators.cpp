#include <algorithm>
#include <iterator>
#include <cctype>
#include <stdexcept>
#include <string>

#include "ir/complexity/estimator_factory.hpp"
#include "ir/complexity/heuristic_estimator.hpp"
#include "ir/complexity/length_estimator.hpp"

namespace ir {
namespace {

double saturate(double value, double full_scale) {
  if (full_scale <= 0.0) return 0.0;
  return std::clamp(value / full_scale, 0.0, 1.0);
}

std::string lowercase(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

std::size_t count_occurrences(const std::string& haystack, const std::string& needle) {
  std::size_t count = 0;
  for (auto pos = haystack.find(needle); pos != std::string::npos;
       pos = haystack.find(needle, pos + needle.size())) {
    ++count;
  }
  return count;
}

bool looks_like_code(const std::string& text) {
  if (text.find("```") != std::string::npos) return true;
  const auto symbols = std::count_if(text.begin(), text.end(),
                                     [](char c) { return c == ';' || c == '{' || c == '}'; });
  return symbols >= 6;
}

}  // namespace

LengthEstimator::LengthEstimator(std::size_t saturation_chars)
    : saturation_chars_(saturation_chars) {}

double LengthEstimator::estimate(const ChatRequest& request) const {
  return saturate(static_cast<double>(prompt_text(request).size()),
                  static_cast<double>(saturation_chars_));
}

HeuristicEstimator::HeuristicEstimator() : HeuristicEstimator(Weights{}, default_keywords()) {}

HeuristicEstimator::HeuristicEstimator(Weights weights, std::vector<std::string> reasoning_keywords)
    : weights_(weights), keywords_(std::move(reasoning_keywords)) {
  for (auto& keyword : keywords_) keyword = lowercase(keyword);
}

std::vector<std::string> HeuristicEstimator::default_keywords() {
  return {"explain",   "why",       "prove",    "derive",    "analyze",   "analyse",
          "compare",   "design",    "architect", "refactor", "optimize",  "step by step",
          "trade-off", "tradeoff",  "implement", "debug",    "algorithm", "complexity",
          "evaluate",  "reasoning"};
}

double HeuristicEstimator::estimate(const ChatRequest& request) const {
  const std::string text = lowercase(prompt_text(request));

  std::size_t hits = 0;
  for (const auto& keyword : keywords_) hits += count_occurrences(text, keyword);

  const double length = saturate(static_cast<double>(text.size()), 2000.0);
  const double reasoning = saturate(static_cast<double>(hits), 2.0);
  const double code = looks_like_code(text) ? 1.0 : 0.0;
  const double depth =
      saturate(static_cast<double>(request.messages.empty() ? 0 : request.messages.size() - 1), 8.0);
  const double output = saturate(static_cast<double>(request.max_tokens.value_or(0)), 2048.0);

  const double score = weights_.length * length + weights_.reasoning * reasoning +
                       weights_.code * code + weights_.depth * depth + weights_.output * output;
  return std::clamp(score, 0.0, 1.0);
}

namespace {

// One row per strategy: the name used in the configuration and its maker.
struct Entry {
  std::string_view name;
  std::unique_ptr<ComplexityEstimator> (*make)();
};

constexpr Entry kEntries[] = {
    {HeuristicEstimator::kName,
     [] { return std::unique_ptr<ComplexityEstimator>(new HeuristicEstimator); }},
    {LengthEstimator::kName, [] { return std::unique_ptr<ComplexityEstimator>(new LengthEstimator); }},
};

}  // namespace

std::unique_ptr<ComplexityEstimator> make_estimator(std::string_view name) {
  for (const auto& entry : kEntries) {
    if (entry.name == name) return entry.make();
  }
  throw std::invalid_argument("unknown complexity estimator: " + std::string(name));
}

bool is_estimator(std::string_view name) noexcept {
  return std::any_of(std::begin(kEntries), std::end(kEntries),
                     [name](const Entry& entry) { return entry.name == name; });
}

}  // namespace ir
