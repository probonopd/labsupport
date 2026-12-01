/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/* Arturia MiniLab 3 in its DAW mode (Shift + Pad 3 on the device; a host cannot
 * switch it). The display and lights are Prot42 messages on the "MIDI" port
 * (cable 0), measured on the device. */

#include "cs_internal.h"

static const cs_control controls[] = {
    {0x90, 9, 36, 16, CS_EV_PAD, 0, 0},      /* pads 1-8 bank A, 9-16 bank B */
    {0xB0, 0, 28, 1, CS_EV_ENCODER, 0, 0},
    {0xB0, 0, 118, 1, CS_EV_CLICK, 0, 0},
    {0xB0, 0, 86, 2, CS_EV_KNOB, 0, 0},
    {0xB0, 0, 89, 2, CS_EV_KNOB, 2, 0},
    {0xB0, 0, 110, 2, CS_EV_KNOB, 4, 0},
    {0xB0, 0, 116, 2, CS_EV_KNOB, 6, 0},
    {0xB0, 0, 14, 2, CS_EV_FADER, 0, 0},
    {0xB0, 0, 30, 2, CS_EV_FADER, 2, 0},
    /* Shift is only a modifier on the device; swallowed so it is never played. */
    {0xB0, 0, 27, 1, CS_EV_SWALLOWED, 0, 0},
    /* Shift + Pads 4-8, measured on a unit in the DAW program: CCs on the
     * controls port, not Mackie Control or HUI on the MCU/HUI cable as the
     * firmware suggested (nothing at all arrives there). */
    {0xB0, 0, 105, 1, CS_EV_BUTTON, CS_BTN_LOOP, 0},
    {0xB0, 0, 106, 1, CS_EV_BUTTON, CS_BTN_STOP, 0},
    {0xB0, 0, 107, 1, CS_EV_BUTTON, CS_BTN_PLAY, 0},
    {0xB0, 0, 108, 1, CS_EV_BUTTON, CS_BTN_RECORD, 0},
    {0xB0, 0, 109, 1, CS_EV_BUTTON, CS_BTN_TAP, 0},
};

/* The device takes about 30 characters a line. */
#define LINE_MAX 30

static void command(cs_out *o, int cmd, int sub, int param)
{
    cs_out_arturia(o);
    cs_out_byte(o, cmd);
    cs_out_byte(o, sub);
    cs_out_byte(o, param);
}

static void lines(cs_out *o, const char *l1, const char *l2)
{
    cs_out_byte(o, 0x01);
    cs_out_ascii(o, l1, LINE_MAX, 0);
    cs_out_byte(o, 0x00);
    cs_out_byte(o, 0x02);
    cs_out_ascii(o, l2, LINE_MAX, 0);
    cs_out_byte(o, 0x00);
    cs_out_byte(o, 0xF7);
}

static size_t host(int on, uint8_t *buf, size_t cap)
{
    cs_out o;
    cs_out_init(&o, buf, cap);
    command(&o, 0x02, 0x02, 0x40);
    cs_out_byte(&o, 0x6A);
    cs_out_byte(&o, on ? 0x21 : 0x20);
    cs_out_byte(&o, 0xF7);
    return cs_out_end(&o);
}

static size_t connect(const cs_model *m, uint8_t *buf, size_t cap)
{
    (void)m;
    return host(1, buf, cap);
}

static size_t disconnect(const cs_model *m, uint8_t *buf, size_t cap)
{
    (void)m;
    return host(0, buf, cap);
}

static size_t text(const cs_model *m, const char *l1, const char *l2, uint8_t *buf, size_t cap)
{
    cs_out o;
    (void)m;
    cs_out_init(&o, buf, cap);
    command(&o, 0x04, 0x02, 0x60);
    lines(&o, l1, l2);
    return cs_out_end(&o);
}

/* The bar pages (modes 3 to 5) are drawn by the unit only when a control
 * on the device moved within the last 500 ms; otherwise the display stays on
 * the program name. So a bar must be sent
 * right after the control event it reflects; a bar for a value that no
 * control just changed (a menu value, say) may not show at all. */
static size_t value(const cs_model *m, cs_bar bar, int v, const char *l1, const char *l2, uint8_t *buf, size_t cap)
{
    cs_out o;
    (void)m;
    cs_out_init(&o, buf, cap);
    command(&o, 0x04, 0x02, 0x60);
    cs_out_byte(&o, 0x1F);
    cs_out_byte(&o, bar == CS_BAR_FADER ? 0x04 : 0x03);
    cs_out_byte(&o, 0x01);
    cs_out_byte(&o, v);
    cs_out_byte(&o, 0x00);
    cs_out_byte(&o, 0x00);
    lines(&o, l1, l2);
    return cs_out_end(&o);
}

/* Pads 1-8 are LEDs 0x34-0x3B, 9-16 are 0x44-0x4B; a color stays until the
 * device is switched off. */
static size_t pad_light(const cs_model *m, int pad, int r, int g, int b, uint8_t *buf, size_t cap)
{
    cs_out o;
    (void)m;
    cs_out_init(&o, buf, cap);
    command(&o, 0x02, 0x02, 0x16);
    cs_out_byte(&o, pad < 8 ? 0x34 + pad : 0x44 + pad - 8);
    cs_out_byte(&o, r);
    cs_out_byte(&o, g);
    cs_out_byte(&o, b);
    cs_out_byte(&o, 0xF7);
    return cs_out_end(&o);
}

/* The lamps of Shift + Pads 4-8: loop 0x57, stop 0x58, play 0x59, record 0x5A,
 * tap 0x5B, set with the same message as a pad. */
static size_t button_light(const cs_model *m, int button, int r, int g, int b, uint8_t *buf, size_t cap)
{
    cs_out o;
    int id;
    (void)m;
    switch (button) {
    case CS_BTN_LOOP: id = 0x57; break;
    case CS_BTN_STOP: id = 0x58; break;
    case CS_BTN_PLAY: id = 0x59; break;
    case CS_BTN_RECORD: id = 0x5A; break;
    case CS_BTN_TAP: id = 0x5B; break;
    default: return 0;
    }
    cs_out_init(&o, buf, cap);
    command(&o, 0x02, 0x02, 0x16);
    cs_out_byte(&o, id);
    cs_out_byte(&o, r);
    cs_out_byte(&o, g);
    cs_out_byte(&o, b);
    cs_out_byte(&o, 0xF7);
    return cs_out_end(&o);
}

/* The controls of the Arturia mode, which the User programs inherit by default
 * (knobs, faders, main encoder and its click). None of them is a DAW mode
 * control, so one of these messages shows that the device is not in DAW mode. */
static int other_mode(int status, int d1, int d2)
{
    static const uint8_t arturia_ccs[] = {74, 71, 76, 77, 93, 18, 19, 16, 82, 83, 85, 17, 112, 113, 114, 115};
    (void)d2;
    if ((status & 0xF0) != 0xB0 || (status & 0x0F) != 0) {
        return 0;
    }
    for (size_t i = 0; i < sizeof arturia_ccs; i++) {
        if (arturia_ccs[i] == d1) {
            return 1;
        }
    }
    return 0;
}

const cs_protocol cs_proto_minilab3 = {
    controls, sizeof controls / sizeof controls[0], CS_ENC_OFFSET_BURST,
    /* MIDI, DIN THRU, MCU/HUI, ALV: the controls and the display on the first.
     * ALSA, with no jack names from the unit, calls them "Minilab3 MIDI 1" to 4. */
    {"midi|midi1", "dinthru|midi2", "mcu/hui|midi3", "alv|midi4"},
    {CS_ROLE_KEYS | CS_ROLE_CONTROLS | CS_ROLE_DISPLAY, 0, 0, 0},
    connect, disconnect, text, value, pad_light,
    0, 0,
    "Press Shift + Pad 3 until the display says DAW (the device cycles Arturia, DAW and User; "
    "the computer cannot switch it).",
    other_mode, button_light,
};
