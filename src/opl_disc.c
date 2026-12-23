/* SPDX-License-Identifier: GPL-2.0-or-later
 * The OPL driver for Chocolate Doom's opl library (third_party/chocolate-doom/opl): Nuked OPL3,
 * rendered by our mixer thread at the output's rate. It follows that library's opl_sdl.c and
 * takes its place: opl.c's driver list names `opl_sdl_driver`, so this file defines that
 * symbol, under the name "disc".
 *
 * Locks, always taken in this order: `chip_lock` (OPL_Lock; recursive) guards the chip, its
 * timers and the run of callbacks; `queue_lock` guards the callback queue and the clock. The
 * mixer holds `chip_lock` for a whole render, so the music's register writes from the game
 * thread never land halfway through one. The callbacks run inside it and write registers,
 * which take `chip_lock` again: hence recursive. */

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#include "disc_audio.h"
#include "opl.h"
#include "opl3.h"
#include "opl_disc.h"
#include "opl_internal.h"
#include "opl_queue.h"

struct timer {
    unsigned rate; /* ticks per second */
    unsigned enabled, value;
    uint64_t expire_time;
};

static pthread_mutex_t chip_lock; /* recursive: set up before main() */
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static opl_callback_queue_t *queue;
static opl3_chip chip;
static int open_; /* under chip_lock */
static uint64_t rendered; /* frames since the open */
static uint64_t current_time; /* microseconds since the open */
static int paused;
static uint64_t pause_offset;
static unsigned register_num;
static struct timer timer1 = {12500, 0, 0, 0}, timer2 = {3125, 0, 0, 0};

__attribute__((constructor)) static void make_chip_lock(void)
{
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&chip_lock, &attr);
    pthread_mutexattr_destroy(&attr);
}

/* Advance the clock by `frames` and run the callbacks now due. Holds chip_lock. */
static void advance(unsigned frames)
{
    pthread_mutex_lock(&queue_lock);
    uint64_t before = current_time;
    rendered += frames;
    current_time = rendered * OPL_SECOND / DISC_AUDIO_RATE;
    if (paused)
        pause_offset += current_time - before;
    while (!OPL_Queue_IsEmpty(queue) && current_time >= OPL_Queue_Peek(queue) + pause_offset) {
        opl_callback_t callback;
        void *data;
        if (!OPL_Queue_Pop(queue, &callback, &data))
            break;
        pthread_mutex_unlock(&queue_lock);
        callback(data); /* may queue the next one */
        pthread_mutex_lock(&queue_lock);
    }
    pthread_mutex_unlock(&queue_lock);
}

int disc_opl_render(int16_t *out, unsigned frames)
{
    pthread_mutex_lock(&chip_lock);
    if (!open_) {
        pthread_mutex_unlock(&chip_lock);
        return 0;
    }
    for (unsigned filled = 0; filled < frames;) {
        unsigned n = frames - filled;
        pthread_mutex_lock(&queue_lock);
        if (!paused && !OPL_Queue_IsEmpty(queue)) { /* stop at the next callback's sample */
            uint64_t next = OPL_Queue_Peek(queue) + pause_offset;
            uint64_t due = next > current_time ? ((next - current_time) * DISC_AUDIO_RATE + OPL_SECOND - 1) / OPL_SECOND : 0;
            if (due < n)
                n = (unsigned)due;
        }
        pthread_mutex_unlock(&queue_lock);
        if (n)
            OPL3_GenerateStream(&chip, out + 2 * filled, n);
        filled += n;
        advance(n);
    }
    pthread_mutex_unlock(&chip_lock);
    return 1;
}

void disc_opl_tick(unsigned frames)
{
    pthread_mutex_lock(&chip_lock);
    if (open_)
        advance(frames);
    pthread_mutex_unlock(&chip_lock);
}

static int disc_init(unsigned int port_base)
{
    (void)port_base;
    if (!disc_sound_mixing()) {
        printf("music: no mixer running, so no OPL\n");
        return 0;
    }
    opl_callback_queue_t *q = OPL_Queue_Create();
    pthread_mutex_lock(&chip_lock);
    pthread_mutex_lock(&queue_lock);
    queue = q;
    rendered = current_time = pause_offset = 0;
    paused = 0;
    pthread_mutex_unlock(&queue_lock);
    OPL3_Reset(&chip, DISC_AUDIO_RATE);
    register_num = 0;
    timer1.enabled = timer2.enabled = 0;
    open_ = 1;
    pthread_mutex_unlock(&chip_lock);
    return 1;
}

static void disc_shutdown(void)
{
    pthread_mutex_lock(&chip_lock);
    open_ = 0;
    pthread_mutex_lock(&queue_lock);
    if (queue)
        OPL_Queue_Destroy(queue);
    queue = NULL;
    pthread_mutex_unlock(&queue_lock);
    pthread_mutex_unlock(&chip_lock);
}

/* The status register: only the timers, which OPL_Detect checks. */
static unsigned int disc_read_port(opl_port_t port)
{
    unsigned int result = 0;
    if (port == OPL_REGISTER_PORT_OPL3)
        return 0xff;
    pthread_mutex_lock(&chip_lock);
    if (timer1.enabled && current_time > timer1.expire_time)
        result |= 0x80 | 0x40;
    if (timer2.enabled && current_time > timer2.expire_time)
        result |= 0x80 | 0x20;
    pthread_mutex_unlock(&chip_lock);
    return result;
}

static void timer_start(struct timer *timer)
{
    if (timer->enabled)
        timer->expire_time = current_time + (uint64_t)(0x100 - timer->value) * OPL_SECOND / timer->rate;
}

static void write_register(unsigned reg, unsigned value)
{
    switch (reg) {
    case OPL_REG_TIMER1:
        timer1.value = value;
        timer_start(&timer1);
        break;
    case OPL_REG_TIMER2:
        timer2.value = value;
        timer_start(&timer2);
        break;
    case OPL_REG_TIMER_CTRL:
        if (value & 0x80) {
            timer1.enabled = timer2.enabled = 0;
            break;
        }
        if (!(value & 0x40)) {
            timer1.enabled = (value & 0x01) != 0;
            timer_start(&timer1);
        }
        if (!(value & 0x20)) {
            timer2.enabled = (value & 0x02) != 0;
            timer_start(&timer2);
        }
        break;
    default:
        OPL3_WriteRegBuffered(&chip, (Bit16u)reg, (Bit8u)value);
        break;
    }
}

static void disc_write_port(opl_port_t port, unsigned int value)
{
    pthread_mutex_lock(&chip_lock); /* OPL_Detect writes without OPL_Lock */
    if (port == OPL_REGISTER_PORT)
        register_num = value;
    else if (port == OPL_REGISTER_PORT_OPL3)
        register_num = value | 0x100;
    else if (port == OPL_DATA_PORT)
        write_register(register_num, value);
    pthread_mutex_unlock(&chip_lock);
}

static void disc_set_callback(uint64_t us, opl_callback_t callback, void *data)
{
    pthread_mutex_lock(&queue_lock);
    if (queue)
        OPL_Queue_Push(queue, callback, data, current_time - pause_offset + us);
    pthread_mutex_unlock(&queue_lock);
}

static void disc_clear_callbacks(void)
{
    pthread_mutex_lock(&queue_lock);
    if (queue)
        OPL_Queue_Clear(queue);
    pthread_mutex_unlock(&queue_lock);
}

static void disc_lock(void)
{
    pthread_mutex_lock(&chip_lock);
}

static void disc_unlock(void)
{
    pthread_mutex_unlock(&chip_lock);
}

static void disc_set_paused(int value)
{
    pthread_mutex_lock(&queue_lock);
    paused = value;
    pthread_mutex_unlock(&queue_lock);
}

/* A tempo change: the queued callbacks' times scale by `factor`. */
static void disc_adjust_callbacks(float factor)
{
    pthread_mutex_lock(&queue_lock);
    if (queue) /* the queue's times are the music's own: the clock less the pauses */
        OPL_Queue_AdjustCallbacks(queue, current_time - pause_offset, factor);
    pthread_mutex_unlock(&queue_lock);
}

opl_driver_t opl_sdl_driver = {
    "disc",
    disc_init,
    disc_shutdown,
    disc_read_port,
    disc_write_port,
    disc_set_callback,
    disc_clear_callbacks,
    disc_lock,
    disc_unlock,
    disc_set_paused,
    disc_adjust_callbacks,
};
