#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct ReleaseAsset {
    std::string name;
    std::string url;
    int64_t size = 0;
    std::string contentType;
};

// 按资产名精确匹配（区分大小写，不受 content_type 限制）。
inline bool findAssetByNameExact(const std::vector<ReleaseAsset>& assets,
                                 const std::string& name,
                                 ReleaseAsset& out)
{
    for (const auto& asset : assets) {
        if (asset.name == name) {
            out = asset;
            return true;
        }
    }
    return false;
}
