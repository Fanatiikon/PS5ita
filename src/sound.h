// Short interface sounds. 16-bit stereo 44.1 kHz WAV files, mixed on their own thread.
#include <vitasdk.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const int16_t *samples;   // interleaved left/right
    int frames;
    int gain;                 // how much to turn it up, in 256ths
} Sound;

#define VOICES 4
#define BOOST  (3 * 256)      // sound files tend to be quiet: play them up to three times louder
#define GRAIN  256

static struct {
    const Sound *volatile sound;
    volatile int pos;
} voices[VOICES];
static int next_voice;

// Takes ownership of the file contents.
static Sound sound_from_wav(const uint8_t *file, int size) {
    Sound s = { NULL, 0, BOOST };
    if (!file || size < 44 || memcmp(file, "RIFF", 4) || memcmp(file + 8, "WAVE", 4))
        return s;
    int at = 12;
    while (at + 8 <= size) {
        uint32_t len;
        memcpy(&len, file + at + 4, 4);
        if (!memcmp(file + at, "data", 4)) {
            if (len > (uint32_t)(size - at - 8))
                len = size - at - 8;
            s.samples = (const int16_t *)(file + at + 8);
            s.frames = len / 4;
            break;
        }
        if (len > (uint32_t)size)
            break;
        at += 8 + len + (len & 1);
    }
    int peak = 0;
    for (int i = 0; i < s.frames * 2; i++) {
        int v = abs(s.samples[i]);
        if (v > peak)
            peak = v;
    }
    if (peak && 30000 * 256 / peak < BOOST)       // but never so much that it distorts
        s.gain = 30000 * 256 / peak > 256 ? 30000 * 256 / peak : 256;
    return s;
}

static void sound_play(const Sound *s) {
    if (!s->frames)
        return;
    int v = next_voice++ % VOICES;
    voices[v].sound = NULL;
    voices[v].pos = 0;
    voices[v].sound = s;
}

static int sound_thread(SceSize args, void *argp) {
    int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, 44100, SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0)
        return 0;
    static int16_t out[2][GRAIN * 2];
    int which = 0;
    while (1) {
        int32_t mix[GRAIN * 2] = { 0 };
        for (int v = 0; v < VOICES; v++) {
            const Sound *s = voices[v].sound;
            if (!s)
                continue;
            int pos = voices[v].pos;
            int n = s->frames - pos;
            if (n > GRAIN)
                n = GRAIN;
            for (int i = 0; i < n * 2; i++)
                mix[i] += s->samples[pos * 2 + i] * s->gain >> 8;
            voices[v].pos = pos + n;
            if (pos + n >= s->frames)
                voices[v].sound = NULL;
        }
        for (int i = 0; i < GRAIN * 2; i++)
            out[which][i] = mix[i] > 32767 ? 32767 : mix[i] < -32768 ? -32768 : mix[i];
        sceAudioOutOutput(port, out[which]);
        which ^= 1;
    }
    return 0;
}

static void sound_start(void) {
    SceUID t = sceKernelCreateThread("sounds", sound_thread, 0x10000100 - 10, 0x10000, 0, 0, NULL);
    if (t >= 0)
        sceKernelStartThread(t, 0, NULL);
}
