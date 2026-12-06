#pragma once
#include <string>
#include <string_view>

namespace bolt::native_backend {
struct PortableTarget {
    std::string_view alias, platform, architecture, triple;
};
inline constexpr PortableTarget portable_targets[] = {
    {"android-arm64", "Android", "ARM64", "aarch64-unknown-linux-android29"},
    {"android-x64", "Android", "X64", "x86_64-unknown-linux-android29"},
    {"android-armv7", "Android", "ARM32", "armv7a-unknown-linux-androideabi29"},
    {"android-x86", "Android", "X86", "i686-unknown-linux-android29"},
    {"ios-arm64", "IOS", "ARM64", "arm64-apple-ios15.0"},
    {"ios-sim-arm64", "IOS", "ARM64", "arm64-apple-ios15.0-simulator"},
    {"ios-sim-x64", "IOS", "X64", "x86_64-apple-ios15.0-simulator"},
    {"web", "Web", "WASM64", "wasm64-unknown-emscripten"}
};
inline bool ios_version(std::string_view text) {
    unsigned parts=0;
    while(!text.empty()){
        const auto end=text.find('.');
        const auto part=text.substr(0,end);
        if(part.empty() || part.size()>(parts==0?3:2) || part.find_first_not_of("0123456789")!=part.npos)return false;
        ++parts;
        if(end==text.npos)return parts==2 || parts==3;
        text.remove_prefix(end+1);
    }
    return false;
}
inline const PortableTarget* portable_target(std::string_view value) {
    for(const auto& target : portable_targets){
        if(value==target.alias || value==target.triple)return &target;
        if(target.platform=="Android"){
            // The NDK clang driver also accepts triples without a vendor.
            constexpr std::string_view vendor="unknown-";
            const auto arch=target.triple.substr(0,target.triple.find('-')+1);
            if(value.starts_with(arch) && value.substr(arch.size())==target.triple.substr(arch.size()+vendor.size()))return &target;
        }
        if(target.platform!="IOS")continue;
        const auto prefix=target.triple.substr(0,target.triple.find("ios")+3);
        if(!value.starts_with(prefix))continue;
        auto version=value.substr(prefix.size());
        if(target.triple.ends_with("-simulator")){
            if(!version.ends_with("-simulator"))continue;
            version.remove_suffix(std::string_view("-simulator").size());
        }
        if(ios_version(version))return &target;
    }
    return nullptr;
}
}
