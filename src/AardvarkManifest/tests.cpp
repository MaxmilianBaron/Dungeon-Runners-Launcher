#include <aardvark_manifest/json.h>

#include <iostream>
#include <limits>

using aardvark::manifest::ParseError;
using aardvark::manifest::Value;

int main() {
    const auto document = Value::parse(R"({"version":"1","files":[{"size":18446744073709551615}],"text":"\uD83D\uDC22","min":-9223372036854775808,"ratio":1.25})");
    const auto& files = document.at("files");
    if (files.rbegin()->at("size").get<std::uint64_t>() != (std::numeric_limits<std::uint64_t>::max)() ||
        document.at("min").get<std::int64_t>() != (std::numeric_limits<std::int64_t>::min)() ||
        document.at("text").get<std::string>() != "\xf0\x9f\x90\xa2" ||
        document.at("ratio").get<double>() != 1.25 || Value::parse(document.dump(2)) != document) {
        std::cerr << "JSON round trip changed payload values.\n";
        return 1;
    }
    for (const auto* invalid : {"01", "1.", "1e+", "1e600", "18446744073709551616", "[null,]",
            R"({"path":1,"path":2})", R"("\uD800")", "\"\xc0\xaf\"", "true false", "[[[]]]"}) {
        try {
            Value::parse(invalid, 2);
            std::cerr << "Invalid or too deeply nested JSON was accepted: " << invalid << '\n';
            return 1;
        } catch (const ParseError&) {}
    }
    try {
        files.at(0).at("size").get<int>();
        std::cerr << "Out-of-range conversion was accepted.\n";
        return 1;
    } catch (const std::out_of_range&) {}

    for (const std::size_t limit : {std::size_t{0}, std::size_t{1}, std::size_t{32},
            Value::default_maximum_depth, std::size_t{512}}) {
        const auto text = std::string(limit, '[') + "0" + std::string(limit, ']');
        const auto boundary = Value::parse(text, limit);
        if (boundary.dump(-1, limit) != text ||
            (limit == Value::default_maximum_depth && Value::parse(boundary.dump()) != boundary)) {
            std::cerr << "JSON at the nesting limit failed to round trip.\n";
            return 1;
        }

        Value too_deep = Value::Object{};
        for (std::size_t depth = 0; depth < limit; ++depth) {
            Value::Array outer;
            outer.push_back(std::move(too_deep));
            too_deep = std::move(outer);
        }
        try {
            const auto overflow = std::string(limit, '[') + "{}" + std::string(limit, ']');
            if (limit == Value::default_maximum_depth) Value::parse(overflow);
            else Value::parse(overflow, limit);
            std::cerr << "Parser accepted an extra empty object.\n";
            return 1;
        } catch (const ParseError&) {}
        try {
            if (limit == Value::default_maximum_depth) too_deep.dump();
            else too_deep.dump(-1, limit);
            std::cerr << "Writer accepted an extra empty object.\n";
            return 1;
        } catch (const std::runtime_error&) {}
    }
    try {
        Value().dump(-1, 513);
        std::cerr << "Writer accepted an unsupported nesting limit.\n";
        return 1;
    } catch (const std::invalid_argument&) {}
}
