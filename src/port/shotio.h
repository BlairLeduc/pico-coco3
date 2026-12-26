/* shotio.h — screenshots to the card, /coco/shots/SHOTnnnn.BMP (shot.h,
 * design.md §6, Screenshots).
 *
 * Core 1 only, with the guest parked, like the menu's card work. The file
 * is written as SHOTnnnn.NEW and renamed once whole, and takes the number
 * after the highest there, so no picture is ever written over.
 */
#ifndef PICO_COCO3_SHOTIO_H
#define PICO_COCO3_SHOTIO_H

#include "panel.h"
#include "video.h"

#define SHOTIO_DIR "/coco/shots"

/* `f`, as `p` last planned it, onto the card, which this mounts and
 * unmounts. `poll` is called between pieces, for the keyboard. Returns
 * what to tell the user: the file saved, or why not. */
const char *shotio_take(panel_t *p, const video_frame_t *f,
                        uint16_t scratch[2][COCO3_PANEL_W], void (*poll)(void));

#endif /* PICO_COCO3_SHOTIO_H */
