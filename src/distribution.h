#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace sim {

/// Something wrong in a scenario or a command. The message is for the person who wrote it.
struct BadInput {
    std::string message;
};

/// A stream of numbers between 0 and 1. The same seed gives the same numbers with every compiler, which the
/// distributions in the standard library don't promise.
class Stream {
public:
    explicit Stream(std::uint64_t seed) : state_(seed) {}
    double next();

private:
    std::uint64_t state_;
};

/// Mixes a seed with a number, so that each day and each purpose gets a stream of its own.
std::uint64_t mix(std::uint64_t seed, std::uint64_t number);

struct Constant { double value; };
struct Exponential { double mean; };
struct Uniform { double low, high; };
struct LogNormal { double mean, deviation; };
/// Values with their chances, as in a table of past calls.
struct Table { std::vector<double> values, up_to; };
/// Values used one after the other, for checking a table that was worked out by hand.
struct List { std::vector<double> values; };

/// A length of time, in seconds.
class Distribution {
public:
    using Kind = std::variant<Constant, Exponential, Uniform, LogNormal, Table, List>;

    explicit Distribution(Kind kind) : kind_(std::move(kind)) {}

    /// Reads words such as "exponential 3m", "uniform 1m 4m" or "table 1m:30% 2m:70%".
    static Distribution parse(const std::string& text);

    /// The value that a share `u` of all values are below. `index` counts the draws, and only a List looks at it.
    /// Drawing this way means that a faster agent takes the same call and is faster at it, not a different call.
    double at(double u, std::size_t index) const;
    double mean() const;
    const Kind& kind() const { return kind_; }

private:
    Kind kind_;
};

/// Reads "90s", "3m", "1.5h", or a plain number of seconds.
double parse_duration(const std::string& text);
double parse_number(const std::string& text);
std::vector<std::string> words(const std::string& text);

}  // namespace sim
