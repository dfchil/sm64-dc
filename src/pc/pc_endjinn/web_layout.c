// web-endjinn build only (web_endjinn.mk): where the zeroed data (.bss) starts, from the first
// link's map; the second link compiles it in. A constant of fixed size in .rodata, so the second
// link lays out the data exactly as the first (web_endjinn.mk checks).
#ifndef WEB_BSS_START
#define WEB_BSS_START 0
#endif
const unsigned long gWebBssStart = WEB_BSS_START;
