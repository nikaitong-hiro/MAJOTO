#include "Diagnostics.hpp"
#include <iostream>
#include <syncstream>
#include <string>

namespace ge {
void log(Level level, std::string_view text) {
    auto& sink = level == Level::info ? std::cout : std::cerr;
    const auto tag = level == Level::info ? "info" : level == Level::warning ? "warn" : "error";
    std::osyncstream(sink) << '[' << tag << "] " << text << '\n';
}

void invariant_failed(std::string_view expression, std::source_location where) {
    throw std::logic_error(std::string(where.file_name()) + ":" + std::to_string(where.line()) +
                           " " + where.function_name() + " | " + std::string(expression));
}
} // namespace ge
