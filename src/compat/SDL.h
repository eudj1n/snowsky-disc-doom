/* SPDX-License-Identifier: GPL-2.0-or-later
 * The part of SDL that Chocolate Doom's opl/opl.c uses: a mutex and a condition for
 * OPL_Delay(), here on pthreads. Nothing else of SDL is in the program. */
#ifndef DISC_COMPAT_SDL_H
#define DISC_COMPAT_SDL_H

#include <pthread.h>
#include <stdlib.h>

typedef pthread_mutex_t SDL_mutex;
typedef pthread_cond_t SDL_cond;

static inline SDL_mutex *SDL_CreateMutex(void)
{
    SDL_mutex *m = malloc(sizeof *m);
    if (m)
        pthread_mutex_init(m, NULL);
    return m;
}

static inline void SDL_DestroyMutex(SDL_mutex *m)
{
    if (m) {
        pthread_mutex_destroy(m);
        free(m);
    }
}

static inline int SDL_LockMutex(SDL_mutex *m)
{
    return pthread_mutex_lock(m);
}

static inline int SDL_UnlockMutex(SDL_mutex *m)
{
    return pthread_mutex_unlock(m);
}

static inline SDL_cond *SDL_CreateCond(void)
{
    SDL_cond *c = malloc(sizeof *c);
    if (c)
        pthread_cond_init(c, NULL);
    return c;
}

static inline void SDL_DestroyCond(SDL_cond *c)
{
    if (c) {
        pthread_cond_destroy(c);
        free(c);
    }
}

static inline int SDL_CondSignal(SDL_cond *c)
{
    return pthread_cond_signal(c);
}

static inline int SDL_CondWait(SDL_cond *c, SDL_mutex *m)
{
    return pthread_cond_wait(c, m);
}

#endif
