/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Audio output for DISC apps: the player's I2S3 PCM (hw:0,3) through raw ALSA ioctls, or a
 * WAV file for checks on a host. 48 kHz, stereo, interleaved S32_LE frames.
 */
#ifndef DISC_AUDIO_H
#define DISC_AUDIO_H

#include <stdint.h>

#define DISC_AUDIO_RATE 48000
#define DISC_AUDIO_PERIOD 1920 /* frames, 40 ms: stock's own period, two to a buffer */

struct disc_audio;

/* The output: a WAV file at wav_path when given (written at the real-time pace), else the
   player's PCM. In `self` mode the app prepares the route and the DACs first, with
   `attenuation` 0..255 in 0.5 dB steps (-1: stock's 72, -36 dB); in `managed` mode the
   supervisor has (at 72). NULL on failure, logged. */
struct disc_audio *disc_audio_open(const char *wav_path, int attenuation);

/* Writes `count` frames, blocking as the device does. 0, or -1 once the output has failed
   for good. */
int disc_audio_write(struct disc_audio *audio, const int32_t *frames, unsigned count);

/* The PCM first, then the DAC. */
void disc_audio_close(struct disc_audio *audio);

#endif
