#pragma once
// Trip Buddy voice (CONTRACT.md v2): hold +/KEY to talk to a Claude Telegram
// topic, and play a spoken reply on demand.
//
// Recording runs in its own task. The mics are read at 16 kHz mono and IMA
// ADPCM encoded on the fly (trip_adpcm.h), in 2 s chunks (63 blocks, 16128 B)
// written to LittleFS as /vcNN.adp. The net task POSTs each finished chunk
// to /voice/chunk while recording continues, over one kept-alive TLS
// connection, and deletes it once the relay has it. So RAM holds a 256-byte
// block and a 640-byte I2S read buffer, never the recording, and a Wi-Fi
// blip just leaves chunks queued on flash until it comes back or the session
// gives up (TRIP_VOICE_GIVEUP_MS). Failed sessions keep their chunks for
// "tap to retry".
//
// Threads: the LVGL loop calls everything except the trip_voice_net_* group,
// which is only for the net task (trip_net.cpp).

#include "trip.h"
#if TRIP_BUDDY
#include <stdint.h>
#include <stddef.h>

enum TripVoiceState {
    TV_IDLE = 0,
    TV_NOTICE,      // short message ("No signal", "Too short", ...) then back
    TV_RECORDING,
    TV_SENDING,     // recording finished, chunks still going up
    TV_SENT,
    TV_FAILED,      // chunks kept; tap = retry, PWR/swipe = discard
};

enum TripPlayState {
    TP_IDLE = 0,
    TP_REQUESTED,
    TP_PLAYING,
    TP_FAILED,
};

struct TripVoiceView {
    TripVoiceState state;
    uint32_t rec_ms;        // recorded so far
    int      level;         // 0..100 meter
    int      sent, total;   // chunks acknowledged / chunks in the message (total 0 = still recording)
    char     label[28];     // target topic label ("" = default)
    char     msg[64];       // notice / failure text
    TripPlayState play;
    char     play_msg[48];
};

// ---- LVGL loop ----
void trip_voice_init(void);              // after LittleFS is mounted
void trip_voice_tick(void);
// +/KEY on trip screens (main.cpp). key_down: true = the press is ours for
// now (don't send HID yet). key_held: call every loop while held. key_up: true
// = it became a voice gesture; false = it was a short tap (send Shift+Tab).
bool trip_voice_key_down(void);
void trip_voice_key_held(void);
bool trip_voice_key_up(void);
void trip_voice_stop(void);              // end a recording now (alarm); it still sends
void trip_voice_retry(void);
void trip_voice_pwr(void);               // PWR on the voice screen
void trip_voice_discard(void);
void trip_voice_view(TripVoiceView* v);
bool trip_voice_active(void);            // recording or sending
bool trip_voice_awaiting_reply(void);    // sent; watching for Claude's answer (max 3 min)
// Topic picker (Chat title).
void        trip_voice_cycle_topic(void);
const char* trip_voice_topic_label(void);  // "" if none known
int         trip_voice_topic_count(void);
void        trip_voice_on_status(void);    // status changed: recheck topic / speak
// Spoken reply.
bool trip_voice_speak_available(void);     // status.speak present and playable
bool trip_voice_speak_is_new(void);        // not played yet
void trip_voice_play_toggle(void);         // tap on the Listen button
void trip_voice_print(void);               // `voice` serial command
void trip_voice_test(void);                // `voice test`: record 3 s, play back locally

// ---- Net task ----
struct TripVoiceChunk {
    char path[16];
    char id[40];
    char topic[24];
    int  seq;
    bool final;
};
bool trip_voice_net_busy(void);                       // a session or playback wants the net task
bool trip_voice_net_next_chunk(TripVoiceChunk* c);    // next chunk to POST, if any
void trip_voice_net_chunk_done(int seq, bool ok, int http_code);
bool trip_voice_net_take_play(char* url, size_t n);   // a play request (raw speak.url)
bool trip_voice_net_play_stop(void);                  // user tapped stop
void trip_voice_net_play_state(TripPlayState s, const char* msg);
#endif
