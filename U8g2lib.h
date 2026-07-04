#ifndef U8G2LIB_H
#define U8G2LIB_H
#include <Arduino.h>
#define U8G2_WITH_UNICODE
#ifndef U8G2_FONT_SECTION
#define U8G2_FONT_SECTION(name) __attribute__((section(".rodata." name)))
#endif
#endif