/* Frame channel between altos-texts (which draws its own screens in pixels, AltOS 2.0) and altos-term, which shows them in
   the page area (below the bar, above the keyboard) only while Texts is the app on screen. Fixed sizes; nothing negotiated.
   Texts connects to TF_SOCK (root only, checked by altos-term), sends TF_HELLO with its frame buffer (a memfd of TF_SIZE,
   sealed so it can never shrink or grow), and gets back TF_GEOM (the page area) and TF_BG (a read-only copy of the dimmed
   wallpaper and its blur, so its frosted glass matches the call screen). Then for each frame: TF_FRAME, answered by TF_DONE
   once altos-term has copied it; Texts draws the next frame only after that. Pixels are R, G, B, X bytes (X ignored). */
#ifndef ALTOS_TFRAME_H
#define ALTOS_TFRAME_H
#include <stdint.h>
#ifndef TF_SOCK
#define TF_SOCK "/run/altos-tframe.sock"
#endif
#define TF_MAGIC 0x31465454u
#define TF_W 1080
#define TF_HMAX 2160
#define TF_SIZE ((size_t)TF_W * 4 * TF_HMAX)
#define TF_BGSIZE (TF_SIZE * 2) /* the dimmed wallpaper, then its blur, whole screens (row 0 is the top of the screen) */
struct tfmsg { uint32_t magic, type, a, b; };
enum { TF_HELLO = 1, TF_FRAME = 2, TF_HIDE = 3 };     /* texts to term; TF_FRAME a = pixel rows drawn */
enum { TF_GEOM = 1, TF_BG = 2, TF_DONE = 3, TF_CELL = 4, TF_SHOWN = 5 }; /* term to texts: */
/* TF_GEOM a = top of the page area, b = its height; TF_BG a = 1 with a wallpaper (fd attached), 0 plain; TF_CELL a = cell width
   | left margin << 16, b = cell height (taps come as mouse reports in cells); TF_SHOWN a = 1 while Texts' picture is (or, at its
   next frame, will be) on screen, 0 when it is not: then Texts draws in terminal cells, which are what shows. */
#endif
