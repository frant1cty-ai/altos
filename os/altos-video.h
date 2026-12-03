/* Frame channel between altos-term and the video player. Fixed sizes; nothing here is ever negotiated. */
#ifndef ALTOS_VIDEO_H
#define ALTOS_VIDEO_H
#include <stdint.h>
#define VW 1080
#define VH 608
#define VSLOTS 3
#define VFRAME ((size_t)VW * 4 * VH)
#define VMAGIC 0x31465641u
struct vmsg { uint32_t magic, type, a, epoch; };
enum { V_FRAME = 1, V_HIDE = 2 };                                    /* player to terminal; a = slot */
enum { V_RELEASE = 1, V_PAUSE = 2, V_EPOCH = 3, V_TOGGLE = 4, V_SEEK = 5, V_STOP = 6, V_VOLUME = 7 }; /* V_VOLUME: a = 0..100 */ /* terminal to player; V_SEEK a = seconds + 1000 */
#endif
