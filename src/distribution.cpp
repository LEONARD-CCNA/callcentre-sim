#include "distribution.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <sstream>

namespace sim {

namespace {

template <class... F>
struct Overload : F... {
    using F::operator()...;
};

/// The inverse of the normal curve: Acklam's formula, then one step of Halley's method, which takes it to full precision.
double normal_quantile(double p) {
    static constexpr double a[] = {-3.969683028665376e+01, 2.209460984245205e+02, -2.759285104469687e+02, 1.383577518672690e+02, -3.066479806614716e+01, 2.506628277459239e+00};
    static constexpr double b[] = {-5.447609879822406e+01, 1.615858368580409e+02, -1.556989798598866e+02, 6.680131188771972e+01, -1.328068155288572e+01};
    static constexpr double c[] = {-7.784894002430293e-03, -3.223964580411365e-01, -2.400758277161838e+00, -2.549732539343734e+00, 4.374664141464968e+00, 2.938163982698783e+00};
    static constexpr double d[] = {7.784695709041462e-03, 3.224671290700398e-01, 2.445134137142996e+00, 3.754408661907416e+00};
    p = std::clamp(p, 1e-15, 1 - 1e-15);
    double x;
    if (p < 0.02425 || p > 1 - 0.02425) {
        const double q = std::sqrt(-2 * std::log(std::min(p, 1 - p)));
        x = (((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) / ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1);
        x = p < 0.5 ? x : -x;
    } else {
        const double q = p - 0.5, r = q * q;
        x = (((((a[0] * r + a[1]) * r + a[2]) * r + a[3]) * r + a[4]) * r + a[5]) * q / (((((b[0] * r + b[1]) * r + b[2]) * r + b[3]) * r + b[4]) * r + 1);
    }
    const double error = 0.5 * std::erfc(-x / std::numbers::sqrt2) - p;
    const double step = error * std::sqrt(2 * std::numbers::pi) * std::exp(x * x / 2);
    return x - step / (1 + x * step / 2);
}

}  // namespace

std::uint64_t mix(std::uint64_t seed, std::uint64_t number) {
    std::uint64_t z = seed + 0x9e3779b97f4a7c15ULL * (number + 1);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

double Stream::next() {  // splitmix64
    const std::uint64_t z = mix(state_, 0);
    state_ += 0x9e3779b97f4a7c15ULL;
    return static_cast<double>(z >> 11) * 0x1.0p-53;
}

double Distribution::at(double u, std::size_t index) const {
    return std::visit(Overload{
        [](const Constant& d) { return d.value; },
        [&](const Exponential& d) { return -d.mean * std::log1p(-u); },
        [&](const Uniform& d) { return d.low + (d.high - d.low) * u; },
        [&](const LogNormal& d) {
            const double spread = std::log1p(d.deviation * d.deviation / (d.mean * d.mean));
            return std::exp(std::log(d.mean) - spread / 2 + std::sqrt(spread) * normal_quantile(u));
        },
        [&](const Table& d) {
            const auto it = std::upper_bound(d.up_to.begin(), d.up_to.end(), u);
            return d.values[static_cast<std::size_t>(std::min(it - d.up_to.begin(), std::ssize(d.values) - 1))];
        },
        [&](const List& d) { return d.values[index % d.values.size()]; },
    }, kind_);
}

double Distribution::mean() const {
    return std::visit(Overload{
        [](const Constant& d) { return d.value; },
        [](const Exponential& d) { return d.mean; },
        [](const Uniform& d) { return (d.low + d.high) / 2; },
        [](const LogNormal& d) { return d.mean; },
        [](const Table& d) {
            double sum = 0, before = 0;
            for (std::size_t i = 0; i < d.values.size(); ++i) {
                sum += d.values[i] * (d.up_to[i] - before);
                before = d.up_to[i];
            }
            return sum;
        },
        [](const List& d) { return std::accumulate(d.values.begin(), d.values.end(), 0.0) / static_cast<double>(d.values.size()); },
    }, kind_);
}

std::vector<std::string> words(const std::string& text) {
    std::istringstream in(text);
    std::vector<std::string> found;
    for (std::string word; in >> word;) {
        found.push_back(word);
    }
    return found;
}

double parse_number(const std::string& text) {
    try {
        std::size_t used = 0;
        const double value = std::stod(text, &used);
        if (used == text.size() && std::isfinite(value) && value >= 0) {
            return value;
        }
    } catch (const std::logic_error&) {
        // reported below
    }
    throw BadInput{"\"" + text + "\" is not a number of 0 or more"};
}

double parse_duration(const std::string& text) {
    const char unit = text.empty() ? ' ' : text.back();
    const double scale = unit == 'h' ? 3600 : unit == 'm' ? 60 : 1;
    if (unit != 'h' && unit != 'm' && unit != 's') {
        return parse_number(text);
    }
    try {
        return parse_number(text.substr(0, text.size() - 1)) * scale;
    } catch (const BadInput&) {
        throw BadInput{"\"" + text + "\" is not a length of time, such as 90s, 3m or 1.5h"};
    }
}

Distribution Distribution::parse(const std::string& text) {
    const auto parts = words(text);
    const std::string name = parts.empty() ? "" : parts[0];
    const auto need = [&](std::size_t count) {
        if (parts.size() != count + 1) {
            throw BadInput{"\"" + name + "\" needs " + std::to_string(count) + (count == 1 ? " time" : " times") + " after it"};
        }
    };
    const auto time = [&](std::size_t i) { return parse_duration(parts[i]); };
    const auto above_zero = [&](double value) {
        if (value <= 0) {
            throw BadInput{"the times in \"" + text + "\" have to be above 0"};
        }
        return value;
    };
    if (name == "constant") {
        need(1);
        return Distribution(Constant{time(1)});
    }
    if (name == "exponential") {
        need(1);
        return Distribution(Exponential{above_zero(time(1))});
    }
    if (name == "uniform") {
        need(2);
        if (time(1) > time(2)) {
            throw BadInput{"in \"" + text + "\" the shorter time comes first"};
        }
        return Distribution(Uniform{time(1), time(2)});
    }
    if (name == "lognormal") {
        need(2);
        return Distribution(LogNormal{above_zero(time(1)), above_zero(time(2))});
    }
    if (name == "list" && parts.size() > 1) {
        List list;
        for (std::size_t i = 1; i < parts.size(); ++i) {
            list.values.push_back(time(i));
        }
        return Distribution(list);
    }
    if (name == "table" && parts.size() > 1) {
        Table table;
        double sum = 0;
        for (std::size_t i = 1; i < parts.size(); ++i) {
            const auto colon = parts[i].find(':');
            if (colon == std::string::npos || parts[i].back() != '%') {
                throw BadInput{"\"" + parts[i] + "\" should be a time and its chance, such as 2m:30%"};
            }
            table.values.push_back(parse_duration(parts[i].substr(0, colon)));
            sum += parse_number(parts[i].substr(colon + 1, parts[i].size() - colon - 2)) / 100;
            table.up_to.push_back(sum);
        }
        if (std::abs(sum - 1) > 1e-6) {
            throw BadInput{"the chances in a table have to add up to 100%"};
        }
        return Distribution(table);
    }
    throw BadInput{"\"" + text + "\" should be constant, exponential, uniform, lognormal, table or list, with times after it"};
}

}  // namespace sim
