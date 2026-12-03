#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace tex {
bool isPcCompressed(int unityFormat);                       // formats Android GPUs cannot use directly
bool toRGBA(int unityFormat, const uint8_t* data, size_t len, int w, int h, std::vector<uint8_t>& rgba, std::string& err);
}
