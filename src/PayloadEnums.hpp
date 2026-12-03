#pragma once
#include <bolt/Ast.hpp>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace bolt::payload_enum {

inline constexpr char tag_field[] = "@case";

inline ExprPtr member(const Token& token, const std::string& object, const std::string& field) {
    auto result = std::make_unique<Expr>(Expr::Kind::Member, token, field);
    result->args.push_back(std::make_unique<Expr>(Expr::Kind::Name, token, object));
    return result;
}

inline ExprPtr tag_literal(Token token, std::size_t tag) {
    token.kind = Token::Kind::Number;
    token.text = std::to_string(tag);
    return std::make_unique<Expr>(Expr::Kind::Literal, token, token.text);
}

struct Declaration {
    Token token;
    std::vector<Parameter> parameters;
};

// Use the existing value ABI and lifetime operations for payload storage.
// Mutually exclusive cases reuse each typed slot. An optional protects a
// user-defined value from construction and destruction in an inactive case.
inline void define(Class& type, std::vector<Declaration>& cases) {
    auto unit = std::find_if(cases.begin(), cases.end(), [](const auto& c) { return c.parameters.empty(); });
    if (unit != cases.end()) std::rotate(cases.begin(), unit, unit + 1);

    auto add_field = [&](std::string name, std::string storage, const Token& token) {
        auto& field = type.fields.emplace_back();
        field.name = std::move(name);
        field.type = std::move(storage);
        field.token = token;
        field.is_public = true; // Internal field names cannot be spelled in Bolt.
    };
    add_field(tag_field, cases.size() <= 256 ? "byte" : cases.size() <= 65536 ? "ushort" : "uint", type.token);
    std::unordered_set<std::string> names;
    std::unordered_map<std::string, std::vector<std::string>> storage;
    for (auto& item : cases) {
        const auto& token = item.token;
        if (!names.insert(token.text).second) throw Error(token.at, "duplicate enum case '" + token.text + "'", "BLT2000");
        const auto tag = type.payload_cases.size();
        auto& variant = type.payload_cases.emplace_back(PayloadCase{token.text, {}});
        auto& factory = type.methods.emplace_back();
        factory.name = token.text;
        factory.token = token;
        factory.type = generic_name(type.name, type.generic_parameters);
        factory.parameters = std::move(item.parameters);
        factory.is_static = factory.is_public = true;
        if (factory.parameters.empty()) {
            auto& property = type.properties.emplace_back();
            property.token = token;
            property.name = token.text;
            property.type = factory.type;
            property.is_static = property.is_public = true;
            property.getter = "@get." + token.text;
            factory.name = property.getter;
            factory.is_getter = true;
            factory.property_name = property.name;
        }
        factory.body = std::make_unique<Stmt>(Stmt::Kind::Block, token);
        auto& body = factory.body->statements;
        auto local = std::make_unique<Stmt>(Stmt::Kind::Variable, token);
        local->name = "@result";
        local->name_token = token;
        local->type = factory.type;
        body.push_back(std::move(local));
        auto assign = [&](const std::string& field, ExprPtr value) {
            auto set = std::make_unique<Expr>(Expr::Kind::Assign, token, "=");
            set->args.push_back(member(token, "@result", field));
            set->args.push_back(std::move(value));
            auto statement = std::make_unique<Stmt>(Stmt::Kind::Expression, token);
            statement->expression = std::move(set);
            body.push_back(std::move(statement));
        };
        if (tag) assign(tag_field, tag_literal(token, tag));
        std::unordered_map<std::string, std::size_t> used;
        for (const auto& p : factory.parameters) {
            const auto& t = p.type;
            if (t == "void" || t == "Arena" || is_reference(t))
                throw Error(p.token.at, "enum payloads must be storable values", "BLT2000");
            const bool unwrap = !is_primitive(t) && !is_array(t) && !is_pointer(t) && !is_optional(t);
            const auto storage_type = unwrap ? t + "?" : t;
            auto& slots = storage[storage_type];
            const auto index = used[storage_type]++;
            if (index == slots.size()) {
                slots.push_back("@payload" + std::to_string(type.fields.size()));
                add_field(slots.back(), storage_type, p.token);
            }
            variant.slots.push_back({slots[index], unwrap});
            assign(slots[index], std::make_unique<Expr>(Expr::Kind::Name, p.name_token, p.name));
        }
        auto ret = std::make_unique<Stmt>(Stmt::Kind::Return, token);
        ret->expression = std::make_unique<Expr>(Expr::Kind::Name, token, "@result");
        body.push_back(std::move(ret));
    }
}
} // namespace bolt::payload_enum
