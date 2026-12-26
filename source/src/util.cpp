#include "core.h"
#include <cstdarg>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

#ifdef _WIN32
static std::wstring widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(n ? n - 1 : 0);
    return w;
}
FILE* openFile(const std::string& p, const char* mode) { return _wfopen(widen(p).c_str(), widen(mode).c_str()); }
static void mkdir1(const std::string& p) { CreateDirectoryW(widen(p).c_str(), nullptr); }
#else
FILE* openFile(const std::string& p, const char* mode) { return fopen(p.c_str(), mode); }
static void mkdir1(const std::string& p) { mkdir(p.c_str(), 0777); }
#endif
void writeFile(const std::string& p, const void* d, size_t n) {
    FILE* f = openFile(p, "wb");
    if (!f) throw std::runtime_error("Cannot write " + p);
    size_t w = n ? fwrite(d, 1, n, f) : 0;
    if (fclose(f) || w != n) throw std::runtime_error("Write failed (disk full?): " + p);
}
void makeDirs(const std::string& p) {
    for (size_t i = 1; i <= p.size(); i++) if (i == p.size() || p[i] == '/' || p[i] == '\\') mkdir1(p.substr(0, i));
}
bool fileExists(const std::string& p) { FILE* f = openFile(p, "rb"); if (f) fclose(f); return f != nullptr; }
static void sink(void* c, void* d, int n) { Bytes& b = *(Bytes*)c; b.insert(b.end(), (u8*)d, (u8*)d + n); }
Bytes encodePNG(const Image& im) {
    Bytes b;
    stbi_write_png_compression_level = 6;
    if (im.alpha) { stbi_write_png_to_func(sink, &b, im.w, im.h, 4, im.rgba.data(), im.w * 4); return b; }
    Bytes rgb(size_t(im.w) * im.h * 3);
    for (size_t i = 0; i < size_t(im.w) * im.h; i++) memcpy(&rgb[i * 3], &im.rgba[i * 4], 3);
    stbi_write_png_to_func(sink, &b, im.w, im.h, 3, rgb.data(), im.w * 3);
    return b;
}
Bytes encodeTGA(const Image& im) {
    int c = im.alpha ? 4 : 3;
    Bytes b(18 + size_t(im.w) * im.h * c);
    b[2] = 2; b[12] = im.w & 255; b[13] = im.w >> 8; b[14] = im.h & 255; b[15] = im.h >> 8; b[16] = c * 8; b[17] = c == 4 ? 8 : 0;
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
        const u8* s = &im.rgba[(size_t(im.h - 1 - y) * im.w + x) * 4];
        u8* d = &b[18 + (size_t(y) * im.w + x) * c];
        d[0] = s[2]; d[1] = s[1]; d[2] = s[0];
        if (c == 4) d[3] = s[3];
    }
    return b;
}
std::string strf(const char* fmt, ...) {
    va_list a, b;
    va_start(a, fmt); va_copy(b, a);
    int n = vsnprintf(nullptr, 0, fmt, a);
    std::string s(n > 0 ? n : 0, 0);
    if (n > 0) vsnprintf(&s[0], n + 1, fmt, b);
    va_end(a); va_end(b);
    return s;
}
std::string safeName(const std::string& s) {
    std::string r;
    for (char c : s) r += isalnum((unsigned char)c) || c == '_' || c == '-' ? c : '_';
    return r.empty() ? "unnamed" : r;
}
std::string baseName(const std::string& p) {
    size_t a = p.find_last_of("/\\"), b = p.find_last_of('.');
    a = a == std::string::npos ? 0 : a + 1;
    return p.substr(a, b != std::string::npos && b > a ? b - a : std::string::npos);
}
