// Embedded fonts and artwork (see assets.cpp).
#pragma once
#include <cstddef>
namespace sf::assets {
struct Blob { const unsigned char* data; size_t size; };
Blob fontDisplay(); Blob fontText(); Blob fontSemi(); Blob fontIcons();
Blob art(const char* layer, int width);   // "body" | "glow" | "core", 240 | 600 | 1200
}
