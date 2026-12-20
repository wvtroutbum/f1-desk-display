#include "radio_audio.h"

#if BOARD_P4
// 9" CrowPanel Advance: an I2S speaker amplifier, powered on by pulling GPIO 30 low
// (pins from Elecrow's own examples). Clips are F1's MP3s, ~15 s and ~250 KB: the whole file is
// downloaded into PSRAM, then decoded with the Helix MP3 decoder built into the core.
#include <Arduino.h>
#include <ESP_I2S.h>
#include "net.h"
#include "esp_heap_caps.h"
extern "C" {
#include <mp3dec.h>
}

static const int PIN_BCLK = 22, PIN_WS = 21, PIN_DOUT = 23, PIN_AMP_POWER = 30;
static const size_t MAX_CLIP = 2 * 1024 * 1024;

static I2SClass i2s;
static QueueHandle_t queue;
static volatile bool busy = false;
static volatile bool stopRequested = false;
static volatile int liveGain = 0;   // 0..4096, read for every frame so the slider works mid-clip

static int gainFor(int volume) { volume = constrain(volume, 0, 100); return volume * volume * 4096 / 10000; }
void radioSetVolume(int volume) { liveGain = gainFor(volume); }
struct Request { char url[208]; int volume; };

bool radioHasSpeaker() { return true; }
bool radioPlaying() { return busy; }

static size_t download(const char *url, uint8_t *buf) {
    SecureClient client;
    client.setTimeout(15);
    HTTPClient http;
    http.setTimeout(15000);
    if (!http.begin(client, url)) return 0;
    int code = http.GET();
    size_t got = 0;
    if (code == 200) {
        NetworkClient *s = http.getStreamPtr();
        int total = http.getSize();   // -1 if chunked
        uint32_t lastData = millis();
        while (http.connected() && (total < 0 || (int)got < total) && got < MAX_CLIP && !stopRequested) {
            int avail = s->available();
            if (avail <= 0) {
                if (millis() - lastData > 10000) break;
                delay(5);
                continue;
            }
            got += s->readBytes(buf + got, min((size_t)avail, MAX_CLIP - got));
            lastData = millis();
        }
        if (total > 0 && (int)got < total) got = 0;   // incomplete: don't play half a clip
    } else {
        Serial.printf("[radio] download failed: HTTP %d\n", code);
    }
    http.end();
    return got;
}

// The amplifier's power-up surge plus a loud first note can dip a weak USB supply enough to
// restart the board (seen on a hub port and a laptop port). So: start I2S first, switch the
// amplifier on, feed it silence while it settles, and only then fade the sound in.
static const int AMP_SETTLE_MS = 200;
static const int FADE_IN_MS = 250;

static void ampOn(int rate) {
    digitalWrite(PIN_AMP_POWER, LOW);
    int16_t zero[256 * 2] = {0};
    for (int done = 0; done < rate * AMP_SETTLE_MS / 1000; done += 256) i2s.write((const uint8_t *)zero, sizeof(zero));
}

static void play(uint8_t *data, size_t len, int volume) {
    HMP3Decoder dec = MP3InitDecoder();
    int16_t *pcm = (int16_t *)heap_caps_malloc(MAX_NCHAN * MAX_NGRAN * MAX_NSAMP * 2, MALLOC_CAP_INTERNAL);
    int16_t *out = (int16_t *)heap_caps_malloc(MAX_NGRAN * MAX_NSAMP * 2 * 2, MALLOC_CAP_INTERNAL);
    if (!dec || !pcm || !out) {
        Serial.println("[radio] out of memory for the decoder");
        if (dec) MP3FreeDecoder(dec);
        free(pcm); free(out);
        return;
    }
    // Loudness on a curve so the low end of the slider is usable: gain 0..1 in 1/4096 steps.
    liveGain = gainFor(volume);
    unsigned char *p = data;
    int left = (int)len;
    int rate = 0, frames = 0;
    bool ampIsOn = false;
    long played = 0, fade = 0;   // samples since the start, and the fade-in length in samples
    while (left > 0 && !stopRequested) {
        int off = MP3FindSyncWord(p, left);
        if (off < 0) break;
        p += off; left -= off;
        int err = MP3Decode(dec, &p, &left, pcm, 0);
        if (err == ERR_MP3_INDATA_UNDERFLOW) break;
        if (err) { if (left > 0) { p++; left--; } continue; }   // skip a bad frame
        MP3FrameInfo fi;
        MP3GetLastFrameInfo(dec, &fi);
        if (fi.samprate != rate) {   // (re)start I2S at this clip's sample rate
            if (rate) i2s.end();
            rate = fi.samprate;
            i2s.setPins(PIN_BCLK, PIN_WS, PIN_DOUT);
            if (!i2s.begin(I2S_MODE_STD, rate, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
                Serial.printf("[radio] speaker start failed at %d Hz\n", rate);
                rate = 0;
                break;
            }
            if (!ampIsOn) { ampOn(rate); ampIsOn = true; fade = (long)rate * FADE_IN_MS / 1000; }
        }
        int n = fi.outputSamps / fi.nChans;   // samples per channel
        const int gain = liveGain;
        for (int i = 0; i < n; i++, played++) {
            int g = played < fade ? (int)((long long)gain * played / fade) : gain;
            int l = fi.nChans == 2 ? pcm[2 * i] : pcm[i];
            int r = fi.nChans == 2 ? pcm[2 * i + 1] : pcm[i];
            out[2 * i] = (int16_t)(l * g / 4096);
            out[2 * i + 1] = (int16_t)(r * g / 4096);
        }
        i2s.write((const uint8_t *)out, n * 4);
        frames++;
    }
    if (rate) {
        memset(out, 0, MAX_NSAMP * 4);   // a little silence so the amp doesn't click off mid-sample
        for (int i = 0; i < 8; i++) i2s.write((const uint8_t *)out, MAX_NSAMP * 4);
        i2s.end();
    }
    digitalWrite(PIN_AMP_POWER, HIGH);
    Serial.printf("[radio] played %d frames at %d Hz\n", frames, rate);
    MP3FreeDecoder(dec);
    free(pcm);
    free(out);
}

// Two quick rising notes, ~0.6 s, so the volume can be tried without downloading anything.
static void chime(int volume) {
    const int RATE = 48000;
    liveGain = gainFor(volume);
    i2s.setPins(PIN_BCLK, PIN_WS, PIN_DOUT);
    if (!i2s.begin(I2S_MODE_STD, RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) return;
    ampOn(RATE);
    int16_t buf[256 * 2];
    const struct { float hz; int ms; } notes[] = {{880, 220}, {1318.5f, 380}};
    for (auto &nt : notes) {
        int total = RATE * nt.ms / 1000;
        float phase = 0, step = 2 * PI * nt.hz / RATE;
        for (int done = 0; done < total && !stopRequested;) {
            int n = min(256, total - done);
            for (int i = 0; i < n; i++, done++) {
                float env = expf(-4.0f * done / total) * min(1.0f, done / 960.0f);   // 20 ms attack, decay
                int v = (int)(sinf(phase) * 20000 * env) * liveGain / 4096;
                phase += step;
                buf[2 * i] = buf[2 * i + 1] = (int16_t)v;
            }
            i2s.write((const uint8_t *)buf, n * 4);
        }
    }
    memset(buf, 0, sizeof(buf));
    for (int i = 0; i < 20; i++) i2s.write((const uint8_t *)buf, sizeof(buf));
    i2s.end();
    digitalWrite(PIN_AMP_POWER, HIGH);
}

static void audioTask(void *) {
    uint8_t *buf = (uint8_t *)heap_caps_malloc(MAX_CLIP, MALLOC_CAP_SPIRAM);
    Request req;
    for (;;) {
        xQueueReceive(queue, &req, portMAX_DELAY);
        busy = true;
        stopRequested = false;
        if (!req.url[0]) { chime(req.volume); busy = false; continue; }
        size_t len = buf ? download(req.url, buf) : 0;
        Request newer;   // a newer request arrived while downloading: play that one instead
        if (xQueuePeek(queue, &newer, 0) == pdTRUE) { busy = false; continue; }
        if (len) play(buf, len, req.volume);
        busy = false;
    }
}

static void startTask() {
    if (!queue) {
        pinMode(PIN_AMP_POWER, OUTPUT);
        digitalWrite(PIN_AMP_POWER, HIGH);   // amplifier off until a clip plays
        queue = xQueueCreate(1, sizeof(Request));
        xTaskCreatePinnedToCore(audioTask, "radio", 12288, nullptr, 2, nullptr, 0);
    }
}

void radioTestTone(int volume) { radioPlay("", volume); }

void radioPlay(const char *url, int volume) {
    startTask();
    Request r = {};
    strlcpy(r.url, url, sizeof(r.url));
    r.volume = constrain(volume, 0, 100);
    if (busy) stopRequested = true;   // cut the current clip short
    xQueueOverwrite(queue, &r);
}

#else
bool radioHasSpeaker() { return false; }
void radioPlay(const char *, int) {}
bool radioPlaying() { return false; }
void radioSetVolume(int) {}
void radioTestTone(int) {}
#endif
