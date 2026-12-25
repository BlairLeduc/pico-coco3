/* keymatrix.c — the held-key set and the matrix it drives (design.md
 * §11.1), adapted from pico-oric's. */

#include "keymatrix.h"

#include <string.h>

void keymatrix_init(keymatrix_t *k) {
    memset(k, 0, sizeof(*k));
}

void keymatrix_set_layout(keymatrix_t *k, const keylayout_t *l) {
    k->layout = l;
    bool analog = l && l->analog;
    if (k->analog == analog) return;
    k->analog = analog;
    memset(k->run, 0, sizeof k->run);
}

/* The distance is the speed's integral, in places times ticks: V0 a
 * second rising linearly over the ramp to V1 (picocalc-quest's pointer,
 * config.h). Past four seconds a run has long crossed. */
unsigned keymatrix_run_places(unsigned fields) {
    const uint64_t hz = COCO3_TICK_HZ;
    const uint64_t ramp = (uint64_t)COCO3_JOY_RAMP_MS * hz / 1000u;
    const uint64_t rise = COCO3_JOY_V1 - COCO3_JOY_V0;
    if (fields > 240u) fields = 240u;
    uint64_t t = (uint64_t)fields * COCO3_FIELD_TICKS, d;
    if (t <= ramp) d = COCO3_JOY_V0 * t + rise * t * t / (2u * ramp);
    else           d = COCO3_JOY_V0 * ramp + rise * ramp / 2u + COCO3_JOY_V1 * (t - ramp);
    return 1u + (unsigned)(d / hz);
}

/* One axis of the analog joystick a field on: a run starts, from where
 * the stick is, when its direction changes, and stops where it is. */
static void analog_axis(keymatrix_t *k, coco3_t *m, unsigned s, unsigned axis, int dir) {
    keymatrix_run_t *r = &k->run[s][axis];
    if (dir != r->dir) {
        r->dir = (int8_t)dir;
        r->from = (uint8_t)coco3_joystick_place(m, s, axis);
        r->fields = 0;
    }
    if (dir == 0) return;
    int p = (int)r->from + dir * (int)keymatrix_run_places(r->fields);
    if (p < 0) p = 0;
    if (p > (int)COCO3_JOY_PLACES - 1) p = COCO3_JOY_PLACES - 1;
    coco3_joystick_put(m, s, axis, (unsigned)p);
    if (r->fields < UINT16_MAX) r->fields++;
}

static void enqueue(keymatrix_t *k, keymatrix_event_t event) {
    unsigned tail = (k->q_head + k->q_len) % COCO3_KEY_EVENT_QUEUE;
    k->queue[tail] = event;
    k->q_len++;
}

/* Held-state identity is the physical key, not the code (EL §7.1). */
static int find_open(const keymatrix_t *k, uint8_t canon) {
    for (int i = 0; i < k->n_open; i++) {
        if (k->open[i] == canon) return i;
    }
    return -1;
}

static void queue_event(keymatrix_t *k, keymatrix_event_t event) {
    uint8_t state = event.state, canon = event.canon;
    int o = find_open(k, canon);

    if (state == KEY_EV_RELEASED) {
        /* A release for a press that was refused, or that came before
         * keymatrix_init, has nothing to undo. */
        if (o < 0) return;
        k->open[o] = k->open[--k->n_open];
        enqueue(k, event);   /* its slot was kept (below) */
        return;
    }
    if (state != KEY_EV_PRESSED && state != KEY_EV_HELD) return;
    if (o >= 0) return;            /* already down: auto-repeat, or held */

    /* Room for this press, its release, and every release still owed:
     * q_len + n_open never exceeds the queue. */
    if (k->q_len + k->n_open + 2u > COCO3_KEY_EVENT_QUEUE) {
        k->dropped++;
        return;
    }
    k->open[k->n_open++] = canon;
    enqueue(k, event);
}

void keymatrix_event(keymatrix_t *k, uint8_t state, uint8_t code) {
    if (code == PICOCALC_KEY_ALT) k->ev_alt = state != KEY_EV_RELEASED;
    uint8_t canon = (code == PICOCALC_KEY_INSERT && k->ev_alt)
                        ? (uint8_t)'i' : keymap_picocalc_canonical(code);
    queue_event(k, (keymatrix_event_t){state, code, canon, false});
}

enum {
    NATIVE_MENU = 0xE0, NATIVE_HELP, NATIVE_PAUSE, NATIVE_VIEW
};

/* The key at each bit of PKB2's bitmap, by its raw code
 * (hardware-notes.md §6.4): a column's seven rows and then its side
 * button, and the arrows. 0 is no key. */
static const uint8_t native_codes[KM_NATIVE_BYTES][8] = {
    { PICOCALC_KEY_F1 + 4u, PICOCALC_KEY_BACKSPACE, 'P', PICOCALC_KEY_ENTER,
      '.', 'L', 'O', PICOCALC_KEY_ALT },
    { PICOCALC_KEY_F1 + 3u, PICOCALC_KEY_DEL, '=', '8', 'I', 'K', ',', PICOCALC_KEY_CTRL },
    { PICOCALC_KEY_F1 + 2u, PICOCALC_KEY_CAPS, '-', '7', 'U', 'J', 'M', PICOCALC_KEY_SHIFT_L },
    { PICOCALC_KEY_F1 + 1u, PICOCALC_KEY_TAB, '\\', '6', 'Y', 'H', 'N', PICOCALC_KEY_SHIFT_R },
    { PICOCALC_KEY_F1, PICOCALC_KEY_ESC, '/', '5', 'T', 'G', 'B', '0' },
    { '`', '4', 'R', 'F', 'V', 'C', 'D', '9' },
    { '3', 'E', 'S', 'X', ';', '\'', ' ', ']' },
    { '2', 'W', '1', 'Q', 'A', 'Z', 0, '[' },
    { PICOCALC_KEY_RIGHT, PICOCALC_KEY_UP, PICOCALC_KEY_DOWN, PICOCALC_KEY_LEFT, 0, 0, 0, 0 },
};

static uint8_t native_translation(uint8_t code, uint8_t mods) {
    bool shift = (mods & 0x03u) != 0;
    bool ctrl = (mods & 0x04u) != 0;
    if (code >= PICOCALC_KEY_F1 + 2u && code <= PICOCALC_KEY_F1 + 4u) {
        if (ctrl) {
            if (code == PICOCALC_KEY_F1 + 2u) return shift ? NATIVE_HELP : NATIVE_MENU;
            return code == PICOCALC_KEY_F1 + 3u ? NATIVE_PAUSE : NATIVE_VIEW;
        }
        if (shift) return code == PICOCALC_KEY_F1 + 4u ? PICOCALC_KEY_F10 : code + 5u;
    }
    if (shift && !(mods & 0x0Cu)) {
        /* Keep the PicoCalc's shifted symbols for typing. Ctrl and Alt
         * chords use the base key with the guest's real modifiers. */
        static const char base[] = "`1234567890-=\\/;'.[],";
        static const char shifted[] = "~!@#$%^&*()_+|?:\">{}<";
        _Static_assert(sizeof base == sizeof shifted, "shifted symbol map");
        for (unsigned i = 0; i + 1 < sizeof base; i++) {
            if ((uint8_t)base[i] == code) return (uint8_t)shifted[i];
        }
    }
    return code;
}

static bool is_modifier(uint8_t code) {
    return code == PICOCALC_KEY_ALT || code == PICOCALC_KEY_CTRL ||
           code == PICOCALC_KEY_SHIFT_L || code == PICOCALC_KEY_SHIFT_R;
}

void keymatrix_native_event(keymatrix_t *k, uint8_t state, uint8_t code) {
    static const uint8_t mods[] = {
        PICOCALC_KEY_SHIFT_L, PICOCALC_KEY_SHIFT_R, PICOCALC_KEY_CTRL, PICOCALC_KEY_ALT,
    };
    for (unsigned i = 0; i < sizeof mods; i++) {
        if (code != mods[i]) continue;
        uint8_t bit = (uint8_t)(1u << i);
        if (state == KEY_EV_RELEASED) k->native_mods &= (uint8_t)~bit;
        else k->native_mods |= bit;
        break;
    }
    /* The key has been heard from: the last sample says nothing of it. */
    for (unsigned b = 0; b < KM_NATIVE_BYTES; b++) {
        for (unsigned r = 0; r < 8u; r++) {
            if (native_codes[b][r] != code) continue;
            uint8_t bit = (uint8_t)(1u << r);
            k->native_suspect[b] &= (uint8_t)~bit;
            /* Held since the handoff, it is not the guest's until it goes
             * up, and its auto-repeat arrives as more presses
             * (hardware-notes.md §6.2). */
            if (state == KEY_EV_RELEASED) k->native_blocked[b] &= (uint8_t)~bit;
            else if (k->native_blocked[b] & bit) return;
        }
    }
    queue_event(k, (keymatrix_event_t){
        state, native_translation(code, k->native_mods),
        keymap_picocalc_canonical(code), true
    });
}

void keymatrix_sync_native(keymatrix_t *k, const uint8_t image[KM_NATIVE_BYTES]) {
    /* Don't synthesize presses for keys already held at the handoff: the
     * Enter that chose something in the menu is not the guest's. Shift,
     * Ctrl and Alt are, at once: the ROM looks for Ctrl+Alt in the first
     * two fields after a reset and no later (design.md §7). */
    for (unsigned b = 0; b < KM_NATIVE_BYTES; b++) {
        uint8_t down = (uint8_t)~image[b];
        if (k->native_sampled) {
            k->native_blocked[b] &= down;
            continue;
        }
        bool mod = (down & 0x80u) && is_modifier(native_codes[b][7]);
        k->native_blocked[b] = mod ? down & 0x7Fu : down;
        if (mod) keymatrix_native_event(k, KEY_EV_PRESSED, native_codes[b][7]);
    }
    k->native_sampled = true;

    /* The side buttons first, so a Shift put right applies to the keys
     * put right with it. */
    for (unsigned r = 8u; r-- > 0;) {
        uint8_t bit = (uint8_t)(1u << r);
        for (unsigned b = 0; b < KM_NATIVE_BYTES; b++) {
            uint8_t code = native_codes[b][r];
            if (!code) continue;
            bool down = !(image[b] & bit);
            bool open = find_open(k, keymap_picocalc_canonical(code)) >= 0;
            bool wrong = down ? !open && !(k->native_blocked[b] & bit) : open;
            if (wrong && (k->native_suspect[b] & bit))
                keymatrix_native_event(k, down ? KEY_EV_PRESSED : KEY_EV_RELEASED, code);
            else if (wrong) k->native_suspect[b] |= bit;
            else k->native_suspect[b] &= (uint8_t)~bit;
        }
    }
}

static int find_held(const keymatrix_t *k, uint8_t canon) {
    for (int i = 0; i < k->n; i++) {
        if (k->held[i].canon == canon) return i;
    }
    return -1;
}

/* The entry for a code, chosen once at press time. With Alt down it is
 * the Alt layer and nothing else; an Alt chord with no binding maps to
 * nothing, so the layer never leaks a character (§11.3). */
static const keymap_t *find(uint8_t code, uint8_t layer) {
    for (size_t i = 0; i < keymap_picocalc_len; i++) {
        const keymap_t *e = &keymap_picocalc[i];
        if (e->code == code && (e->flags & KM_ALT) == layer) return e;
    }
    return NULL;
}

/* The keys that take stock firmware's Alt to the guest as its ALT: F1,
 * F2 and Esc, with Shift or without. PKB2's Alt always is. */
static bool alt_is_guests(uint8_t canon) {
    return canon == PICOCALC_KEY_F1 || canon == PICOCALC_KEY_F1 + 1u ||
           canon == PICOCALC_KEY_ESC;
}

/* With Alt down the Alt layer only, but for the function keys and Esc, so no layout can take the menu,
 * pause or reset away. Otherwise the game layout first, by physical key,
 * then the standard map (§11.3); Ctrl, which is CTRL, changes nothing
 * here. */
static const keymap_t *lookup(const keymatrix_t *k, keymatrix_event_t ev) {
    uint8_t code = ev.code;
    if (ev.native) {
        static const keymap_t commands[] = {
            { NATIVE_MENU, KM_PAGE_MAIN, 0, KM_MENU },
            { NATIVE_HELP, KM_PAGE_HELP, 0, KM_MENU },
            { NATIVE_PAUSE, 0, 0, KM_PAUSE },
            { NATIVE_VIEW, KM_PAGE_VIEW, 0, KM_MENU },
        };
        if (code >= NATIVE_MENU && code <= NATIVE_VIEW) return &commands[code - NATIVE_MENU];
    }
    if (keymap_picocalc_dead(code, ev.native ? k->guest_alt : k->alt)) return NULL;
    /* A function key pressed with Alt still held arrives as itself
     * (hardware-notes.md §6.2), so it is matched whatever the modifiers. */
    bool fkey = code >= PICOCALC_KEY_F1 && code <= PICOCALC_KEY_F10;
    if (k->alt && !ev.native) {
        const keymap_t *e = find(code, KM_ALT);
        return e || !(fkey || alt_is_guests(ev.canon)) ? e : find(code, 0);
    }
    if (k->layout) {
        uint8_t canon = ev.canon;
        for (unsigned i = 0; i < k->layout->n; i++)
            if (k->layout->bind[i].code == canon) return &k->layout->bind[i];
    }
    return find(code, 0);
}

/* The guest's SHIFT the held set asks for: the latest key down whose
 * binding adds or removes it decides, and otherwise the host's Shift. */
static bool shift_wanted(const keymatrix_t *k) {
    for (int i = k->n - 1; i >= 0; i--) {
        uint8_t f = k->held[i].map.flags;
        if (f & KM_SHIFT) return true;
        if (f & KM_NOSHIFT) return false;
    }
    return k->shift != 0;
}

/* Apply the event at the head of the queue, or say why it must wait. */
static bool apply_head(keymatrix_t *k) {
    keymatrix_event_t ev = k->queue[k->q_head];
    bool down = (ev.state == KEY_EV_PRESSED || ev.state == KEY_EV_HELD);

    if (is_modifier(ev.code)) {
        /* Modifiers report held events while down (hardware-notes.md
         * §6.2). Either Shift is the CoCo's SHIFT, which games read on
         * its own; it is held as long as a key, and a key pressed with it
         * waits a field behind it (EL §7.1). Ctrl is the CoCo 3's CTRL,
         * held so too (§11.3). Native Alt drives its own switch. */
        if (ev.code == PICOCALC_KEY_SHIFT_L || ev.code == PICOCALC_KEY_SHIFT_R) {
            uint8_t bit = ev.code == PICOCALC_KEY_SHIFT_L ? 1u : 2u;
            bool was = k->shift != 0;
            uint8_t now = down ? (uint8_t)(k->shift | bit) : (uint8_t)(k->shift & ~bit);
            if (down && !was) {
                k->shift_fields = 0;
                if (k->gap < 1) k->gap = 1;
            }
            if (!now && was && k->shift_fields < COCO3_KEY_MIN_FIELDS) return false;
            k->shift = now;
        }
        if (ev.code == PICOCALC_KEY_ALT) {
            if (ev.native) {
                if (down && !k->guest_alt) {
                    k->alt_fields = 0;
                    if (k->gap < 1) k->gap = 1;
                }
                if (!down && k->guest_alt && k->alt_fields < COCO3_KEY_MIN_FIELDS) return false;
                k->guest_alt = down;
            } else {
                k->alt = down;
            }
        }
        if (ev.code == PICOCALC_KEY_CTRL) {
            if (down && !k->ctrl) {
                k->ctrl_fields = 0;
                if (k->gap < 1) k->gap = 1;
            }
            if (!down && k->ctrl && k->ctrl_fields < COCO3_KEY_MIN_FIELDS) return false;
            k->ctrl = down;
        }
        return true;
    }

    uint8_t canon = ev.canon;
    int h = find_held(k, canon);

    if (ev.state == KEY_EV_RELEASED) {
        if (h < 0) return true;                  /* never mapped */
        if (k->held[h].fields < COCO3_KEY_MIN_FIELDS + k->held[h].lead) return false;
        /* Kept in order: the latest down decides SHIFT. */
        memmove(&k->held[h], &k->held[h + 1], (size_t)(k->n - h - 1) * sizeof k->held[0]);
        k->n--;
        k->gap = COCO3_KEY_GAP_FIELDS;
        return true;
    }
    if (!down) return true;                      /* unknown state */

    /* Auto-repeat arrives as more presses (hardware-notes.md §6.2). The
     * key is already down, and the ROM does not repeat it. */
    if (h >= 0) return true;
    if (k->gap > 0) return false;

    const keymap_t *e = lookup(k, ev);
    if (!e) return true;
    if (e->flags & KM_MENU) { k->menu_request = true; k->menu_page = e->row; }
    if (e->flags & KM_PAUSE) k->pause_request = true;
    if (e->flags & KM_SHOT) k->shot_request = true;
    if (e->flags & KM_RESET) {
        if (e->row == 1u) k->power_request = true;
        else k->reset_request = true;
    }
    if (k->n >= COCO3_KEY_HELD_MAX) return true;  /* more keys than fingers */

    bool alt = k->alt && !ev.native && alt_is_guests(canon);
    k->held[k->n++] = (keymatrix_held_t){ .canon = canon, .map = *e, .alt = alt };
    /* A key that changes the guest's SHIFT or ALT waits a field behind it. */
    k->held[k->n - 1].lead = alt || shift_wanted(k) != k->shift_shown ? 1u : 0u;
    return true;
}

void keymatrix_field(keymatrix_t *k, coco3_t *m) {
    while (k->q_len > 0 && apply_head(k)) {
        k->q_head = (uint8_t)((k->q_head + 1u) % COCO3_KEY_EVENT_QUEUE);
        k->q_len--;
    }

    uint8_t keys[COCO3_KEY_COLS] = { 0 };
    /* Each stick's lines that are held, a bit a KJ_ line (§11.4). */
    uint8_t joy[COCO3_JOYSTICKS] = { 0 };
    for (uint8_t i = 0; i < k->n; i++) {
        keymatrix_held_t *h = &k->held[i];
        const keymap_t *e = &h->map;
        bool shown = h->fields >= h->lead;
        if (h->fields < UINT8_MAX) h->fields++;
        if (h->alt) keys[CK_COL_ALT] |= 1u << CK_ROW_ALT;
        if ((e->flags & KM_JOY) && e->row < COCO3_JOYSTICKS) joy[e->row] |= (uint8_t)(1u << e->col);
        if ((e->flags & KM_NOCELL) || !shown) continue;
        keys[e->col] |= (uint8_t)(1u << e->row);
    }
    /* Opposite directions held together leave the axis at its centre,
     * or, analog, where it is. */
    for (unsigned s = 0; s < COCO3_JOYSTICKS; s++) {
        int x = ((joy[s] >> KJ_RIGHT) & 1) - ((joy[s] >> KJ_LEFT) & 1);
        int y = ((joy[s] >> KJ_DOWN) & 1) - ((joy[s] >> KJ_UP) & 1);
        bool fire = (joy[s] >> KJ_FIRE) & 1u;
        if (!k->analog) {
            coco3_joystick_set(m, s, x, y, fire);
            continue;
        }
        analog_axis(k, m, s, 0, x);
        analog_axis(k, m, s, 1, y);
        if (fire) m->joy_buttons |= (uint8_t)(1u << s);
        else      m->joy_buttons &= (uint8_t)~(1u << s);
    }
    if (k->shift && k->shift_fields < UINT8_MAX) k->shift_fields++;
    k->shift_shown = shift_wanted(k);
    if (k->shift_shown) keys[CK_COL_SHIFT] |= 1u << CK_ROW_SHIFT;
    if (k->ctrl) {
        if (k->ctrl_fields < UINT8_MAX) k->ctrl_fields++;
        keys[CK_COL_CTRL] |= 1u << CK_ROW_CTRL;
    }
    if (k->guest_alt) {
        if (k->alt_fields < UINT8_MAX) k->alt_fields++;
        keys[CK_COL_ALT] |= 1u << CK_ROW_ALT;
    }
    /* Through the machine, which brings the keyboard's interrupt up to
     * date (the buttons' too). */
    coco3_keys_set(m, keys);
    if (k->gap > 0) k->gap--;
}
