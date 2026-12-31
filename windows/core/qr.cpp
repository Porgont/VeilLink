#include "qrcodegen.hpp"
#include <cstring>
#include <cstdint>
extern "C" __declspec(dllexport) int vl_qr(const char* text, uint8_t* image, int cap) {
    using namespace qrcodegen;
    try {
        auto qr = QrCode::encodeText(text, QrCode::Ecc::MEDIUM);
        int n = qr.getSize();
        if (!image || n*n > cap) return 0;
        for (int y=0; y<n; ++y)
            for (int x=0; x<n; ++x) image[y*n+x] = qr.getModule(x,y);
        return n;
    } catch (...) { return 0; }
}
