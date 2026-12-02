#pragma once
#include <string_view>

namespace bolt {
struct PrimitiveTypeName {
    std::string_view keyword, declaration;
};
inline constexpr PrimitiveTypeName primitive_type_names[] = {
    {"bool", "System.Boolean"}, {"byte", "System.Byte"}, {"char", "System.Char"},
    {"short", "System.Int16"}, {"ushort", "System.UInt16"}, {"int", "System.Int32"},
    {"uint", "System.UInt32"}, {"long", "System.Int64"}, {"ulong", "System.UInt64"},
    {"float", "System.Single"}, {"double", "System.Double"}, {"string", "System.String"}
};
inline std::string_view primitive_keyword(std::string_view declaration) {
    if(declaration.starts_with("System."))
        for(auto name:primitive_type_names)if(name.declaration==declaration)return name.keyword;
    return {};
}
inline std::string_view primitive_declaration(std::string_view keyword) {
    for(auto name:primitive_type_names)if(name.keyword==keyword)return name.declaration;
    return {};
}
}
