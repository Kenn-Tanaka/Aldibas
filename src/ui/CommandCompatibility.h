#pragma once
#include <array>
#include <optional>
namespace aldibas {
// Native Dibas preset IDs. Earlier Aldibas builds exposed 930..938 instead.
inline constexpr std::array<float,13> commandZooms{.06f,.13f,.25f,.5f,.75f,1.f,1.33f,1.5f,2.f,3.f,4.f,8.f,16.f};
inline constexpr std::array<int,9> earlierZoomIds{145,146,147,148,150,153,155,156,157};
inline constexpr int canonicalCommand(int id){
    if(id==201)return 900;
    if(id==802||id==804)return 905;
    if(id>=930&&id<=938)return earlierZoomIds[size_t(id-930)];
    return id;
}
inline constexpr std::optional<float> commandZoom(int id){
    if(id==931)return .12f; // Preserve the earlier Aldibas command's exact value.
    id=canonicalCommand(id);
    if(id>=145&&id<=157)return commandZooms[size_t(id-145)];
    return {};
}
}
