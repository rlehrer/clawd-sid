#pragma once
// Trip Buddy status JSON -> TripStatus. Header-only and free of Arduino /
// LVGL so the host test (test/test_trip_parse) runs the exact device code
// against full-size documents and reports the JSON heap peak. On the device
// only trip_data.cpp includes this (with a LittleFS File as the input).

#include <ArduinoJson.h>
#include <stdlib.h>
#include <string.h>
#include "trip_types.h"
#include "trip_logic.h"

// ---- Bounded JSON heap ----
// ArduinoJson 7 grows its pool on demand; on a PSRAM-less C6 sharing RAM with
// Wi-Fi, TLS and BLE that must not be open-ended. This allocator refuses to
// go past `limit` bytes in total, so a malformed or oversized document fails
// to parse (NoMemory) instead of starving the radio stacks.
class TripBoundedAllocator : public ArduinoJson::Allocator {
public:
    explicit TripBoundedAllocator(size_t limit) : limit_(limit) {}
    void* allocate(size_t n) override {
        if (used_ + n > limit_) return nullptr;
        size_t* p = (size_t*)malloc(n + sizeof(size_t) * 2);   // 8-byte header keeps alignment
        if (!p) return nullptr;
        p[0] = n;
        used_ += n;
        if (used_ > peak_) peak_ = used_;
        return p + 2;
    }
    void deallocate(void* ptr) override {
        if (!ptr) return;
        size_t* p = (size_t*)ptr - 2;
        used_ -= p[0];
        free(p);
    }
    void* reallocate(void* ptr, size_t n) override {
        if (!ptr) return allocate(n);
        size_t* p = (size_t*)ptr - 2;
        const size_t old = p[0];
        if (n > old && used_ + (n - old) > limit_) return nullptr;
        size_t* q = (size_t*)realloc(p, n + sizeof(size_t) * 2);
        if (!q) return nullptr;
        used_ = used_ - old + n;
        if (used_ > peak_) peak_ = used_;
        q[0] = n;
        return q + 2;
    }
    size_t peak() const { return peak_; }
private:
    size_t limit_;
    size_t used_ = 0;
    size_t peak_ = 0;
};

static inline void trip_copy_s(char* dst, size_t n, JsonVariantConst v) {
    trip_sanitize(v.is<const char*>() ? v.as<const char*>() : "", dst, n);
}

// POSIX TZ strings are ASCII by definition — copy verbatim.
static inline void trip_copy_posix(char* dst, size_t n, JsonVariantConst v) {
    const char* s = v.is<const char*>() ? v.as<const char*>() : "";
    strncpy(dst, s, n - 1);
    dst[n - 1] = '\0';
}

// Ids (topic thread ids, uuids, states) are echoed back to the relay: copy
// verbatim, numbers included ("topic": 10592 or "10592").
static inline void trip_copy_id(char* dst, size_t n, JsonVariantConst v) {
    if (v.is<const char*>())     { strncpy(dst, v.as<const char*>(), n - 1); dst[n - 1] = '\0'; }
    else if (v.is<long long>())  snprintf(dst, n, "%lld", v.as<long long>());
    else                         dst[0] = '\0';
}

static inline int64_t trip_as_epoch(JsonVariantConst v) {
    if (v.is<long long>()) return (int64_t)v.as<long long>();
    if (v.is<double>())    return (int64_t)v.as<double>();
    return 0;
}

// Everything but the addr_img payloads (decoded lazily for the driver card).
static inline void trip_status_filter(JsonDocument& filter) {
    filter["v"] = true;
    filter["gen"] = true;
    filter["here"] = true;
    filter["home"] = true;
    filter["wx"] = true;
    filter["units"] = true;
    JsonObject nf = filter["next"].add<JsonObject>();
    for (const char* k : {"kind", "title", "at", "posix", "sub", "addr_en"}) nf[k] = true;
    nf["addr_img"]["w"] = true;
    nf["addr_img"]["h"] = true;
    filter["alarms"] = true;
    filter["msgs"] = true;
    filter["needs"] = true;
    filter["usage"] = true;
    filter["voice"] = true;
    filter["speak"] = true;
    // v3
    filter["wx_now"] = true;
    filter["dest"] = true;
    filter["thread"]["topic"] = true;
    filter["thread"]["label"] = true;
    JsonObject tf = filter["thread"]["items"].add<JsonObject>();
    for (const char* k : {"id", "from", "text", "at", "voice"}) tf[k] = true;
    for (const char* k : {"label", "addr_en", "at"}) filter["here_addr"][k] = true;
    filter["here_addr"]["addr_img"]["w"] = true;
    filter["here_addr"]["addr_img"]["h"] = true;
    // v4
    filter["texts"]["unread"] = true;
    JsonObject xf = filter["texts"]["items"].add<JsonObject>();
    for (const char* k : {"id", "from", "text", "at", "chat", "group"}) xf[k] = true;
    for (const char* k : {"id", "chat", "to", "text", "state"}) filter["text_draft"][k] = true;
    // v5
    filter["printer"] = true;
}

static inline uint8_t trip_printer_state(const char* s) {
    if (!s) return TPS_UNKNOWN;
    if (!strcmp(s, "printing")) return TPS_PRINTING;
    if (!strcmp(s, "paused"))   return TPS_PAUSED;
    if (!strcmp(s, "idle"))     return TPS_IDLE;
    if (!strcmp(s, "finished")) return TPS_FINISHED;
    if (!strcmp(s, "failed"))   return TPS_FAILED;
    if (!strcmp(s, "offline"))  return TPS_OFFLINE;
    return TPS_UNKNOWN;
}

// "#RRGGBB" (or "RRGGBB", or 8 digits with alpha last) -> 0xRRGGBB; false if not hex.
static inline bool trip_parse_hex_color(const char* s, uint32_t* out) {
    if (!s) return false;
    if (*s == '#') s++;
    const size_t n = strlen(s);
    if (n != 6 && n != 8) return false;
    uint32_t v = 0;
    for (size_t i = 0; i < 6; i++) {
        const char c = s[i];
        int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10
              : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        v = (v << 4) | (uint32_t)d;
    }
    *out = v;
    return true;
}

static inline int16_t trip_round_i16(JsonVariantConst v) {
    const float f = v.as<float>();
    return (int16_t)(f < 0 ? f - 0.5f : f + 0.5f);
}

// Contract v4 ids: chat = "c<digits>", draft id = [A-Za-z0-9-]{1,40}. Anything
// else can't be echoed back safely, so the item / draft is treated as unusable.
static inline bool trip_valid_chat(const char* c) {
    if (!c || c[0] != 'c' || !c[1]) return false;
    for (const char* p = c + 1; *p; p++) if (*p < '0' || *p > '9') return false;
    return strlen(c) < 16;
}
static inline bool trip_valid_draft_id(const char* s) {
    const size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > 40) return false;
    for (size_t i = 0; i < n; i++) {
        const char c = s[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}
static inline uint8_t trip_draft_state(const char* s) {
    if (!s) return TDS_NONE;
    if (!strcmp(s, "pending"))   return TDS_PENDING;
    if (!strcmp(s, "sending"))   return TDS_SENDING;
    if (!strcmp(s, "sent"))      return TDS_SENT;
    if (!strcmp(s, "failed"))    return TDS_FAILED;
    if (!strcmp(s, "cancelled")) return TDS_CANCELLED;
    if (!strcmp(s, "expired"))   return TDS_EXPIRED;
    return TDS_NONE;
}

static inline bool trip_img_dims_ok(int w, int h) {
    return w > 0 && h > 0 && w <= 480 && h <= 480 && ((w + 7) / 8) * h <= TRIP_IMG_MAX_BYTES;
}

static inline void trip_fill_wx_now(TripWxNow* x, JsonVariantConst v) {
    x->code = -1;
    if (!v.is<JsonObjectConst>() || !v["t"].is<float>()) return;
    x->has = true;
    x->t_c = v["t"].as<float>();
    x->has_hi = v["hi"].is<float>();
    x->hi_c = v["hi"] | 0.0f;
    x->has_lo = v["lo"].is<float>();
    x->lo_c = v["lo"] | 0.0f;
    x->code = v["code"].is<int>() ? v["code"].as<int>() : -1;
}

// Parse `in` (anything deserializeJson accepts: Stream, const char*, istream)
// into *out. *out is untouched on failure; on success it is rewritten in place
// (the UI reads it on the same task, after this returns). `peak` gets the JSON
// heap high-water mark either way.
template <typename TInput>
bool trip_parse_json(TInput&& in, TripStatus* out, char* err, size_t err_sz, size_t* peak) {
    JsonDocument filter;
    trip_status_filter(filter);

    TripBoundedAllocator alloc(TRIP_JSON_HEAP_LIMIT);
    JsonDocument doc(&alloc);
    DeserializationError e = deserializeJson(doc, in, DeserializationOption::Filter(filter),
                                             DeserializationOption::NestingLimit(8));
    if (peak) *peak = alloc.peak();
    if (e) { snprintf(err, err_sz, "json %s", e.c_str()); return false; }
    if (!doc["v"].is<int>() || doc["v"].as<int>() < 1) { snprintf(err, err_sz, "no v"); return false; }

    // Nothing below can fail, so the struct is filled in place (no scratch
    // copy: on the C6 that would be another ~9 KB of heap during the parse).
    TripStatus* t = out;
    memset(t, 0, sizeof(*t));

    t->gen = trip_as_epoch(doc["gen"]);
    if (doc["here"].is<JsonObjectConst>()) {
        t->has_here = true;
        trip_copy_s(t->here.city, sizeof(t->here.city), doc["here"]["city"]);
        trip_copy_posix(t->here.posix, sizeof(t->here.posix), doc["here"]["posix"]);
    }
    if (doc["home"].is<JsonObjectConst>()) {
        t->has_home = true;
        trip_copy_s(t->home.city, sizeof(t->home.city), doc["home"]["city"]);
        trip_copy_posix(t->home.posix, sizeof(t->home.posix), doc["home"]["posix"]);
    }

    for (JsonObjectConst w : doc["wx"].as<JsonArrayConst>()) {
        if (t->wx_n >= 2) break;
        TripWx& x = t->wx[t->wx_n++];
        trip_copy_s(x.d, sizeof(x.d), w["d"]);
        x.has_now = w["now"].is<float>();
        x.now_c = w["now"] | 0.0f;
        x.has_hi = w["hi"].is<float>();
        x.hi_c = w["hi"] | 0.0f;
        x.has_lo = w["lo"].is<float>();
        x.lo_c = w["lo"] | 0.0f;
        trip_copy_posix(x.ic, sizeof(x.ic), w["ic"]);
        x.rain = w["rain"].is<int>() ? w["rain"].as<int>() : -1;
    }
    const char* units = doc["units"] | "C";
    t->units_f = (units[0] == 'F' || units[0] == 'f');

    for (JsonObjectConst it : doc["next"].as<JsonArrayConst>()) {
        if (t->next_n >= TRIP_MAX_NEXT) break;
        TripItem& n = t->next[t->next_n++];
        trip_copy_posix(n.kind, sizeof(n.kind), it["kind"]);
        if (!n.kind[0]) strcpy(n.kind, "event");
        trip_copy_s(n.title, sizeof(n.title), it["title"]);
        n.at = trip_as_epoch(it["at"]);
        trip_copy_posix(n.posix, sizeof(n.posix), it["posix"]);
        trip_copy_s(n.sub, sizeof(n.sub), it["sub"]);
        trip_copy_s(n.addr_en, sizeof(n.addr_en), it["addr_en"]);
        if (it["addr_img"].is<JsonObjectConst>()) {
            const int w = it["addr_img"]["w"] | 0, h = it["addr_img"]["h"] | 0;
            if (trip_img_dims_ok(w, h)) {
                n.has_img = true;
                n.img_w = (uint16_t)w;
                n.img_h = (uint16_t)h;
            }
        }
    }

    for (JsonObjectConst a : doc["alarms"].as<JsonArrayConst>()) {
        if (t->alarm_n >= TRIP_MAX_ALARMS) break;
        const char* id = a["id"] | "";
        const int64_t at = trip_as_epoch(a["at"]);
        if (!*id || at <= 0) continue;            // unusable without both
        TripAlarm& x = t->alarms[t->alarm_n++];
        trip_copy_posix(x.id, sizeof(x.id), a["id"]);   // ids are echoed back verbatim in acks
        x.at = at;
        trip_copy_s(x.label, sizeof(x.label), a["label"]);
        const char* style = a["style"] | "";
        x.style = !strcmp(style, "chirp") ? TRIP_ALARM_CHIRP : TRIP_ALARM_RING;   // unknown -> ring
    }

    JsonObjectConst m = doc["msgs"];
    if (!m.isNull()) {
        t->unread = m["unread"] | 0;
        if (m["last"].is<JsonObjectConst>()) {
            t->has_last = true;
            trip_copy_s(t->last_topic, sizeof(t->last_topic), m["last"]["topic"]);
            trip_copy_s(t->last_text, sizeof(t->last_text), m["last"]["text"]);
            t->last_at = trip_as_epoch(m["last"]["at"]);
        }
    }

    for (JsonObjectConst nd : doc["needs"].as<JsonArrayConst>()) {
        if (t->needs_n >= TRIP_MAX_NEEDS) break;
        TripNeed& x = t->needs[t->needs_n++];
        trip_copy_s(x.topic, sizeof(x.topic), nd["topic"]);
        trip_copy_s(x.text, sizeof(x.text), nd["text"]);
    }

    if (doc["usage"].is<JsonObjectConst>()) {
        t->has_usage = true;
        t->usage_s = doc["usage"]["s"] | -1;
        t->usage_w = doc["usage"]["w"] | -1;
    }

    JsonObjectConst vo = doc["voice"];
    if (!vo.isNull()) {
        t->has_voice = true;
        trip_copy_id(t->voice_def.id, sizeof(t->voice_def.id), vo["topic"]);
        trip_copy_s(t->voice_def.label, sizeof(t->voice_def.label), vo["label"]);
        for (JsonObjectConst tp : vo["topics"].as<JsonArrayConst>()) {
            if (t->topic_n >= TRIP_MAX_TOPICS) break;
            TripTopic& x = t->topics[t->topic_n];
            trip_copy_id(x.id, sizeof(x.id), tp["id"]);
            if (!x.id[0]) continue;
            trip_copy_s(x.label, sizeof(x.label), tp["label"]);
            t->topic_n++;
        }
        if (vo["last"].is<JsonObjectConst>()) {
            t->has_vlast = true;
            trip_copy_id(t->vlast_id, sizeof(t->vlast_id), vo["last"]["id"]);
            trip_copy_id(t->vlast_state, sizeof(t->vlast_state), vo["last"]["state"]);
            trip_copy_s(t->vlast_text, sizeof(t->vlast_text), vo["last"]["text"]);
        }
    }
    JsonObjectConst sp = doc["speak"];
    if (!sp.isNull() && sp["url"].is<const char*>()) {
        t->has_speak = true;
        trip_copy_id(t->speak_id, sizeof(t->speak_id), sp["id"]);
        trip_copy_id(t->speak_topic, sizeof(t->speak_topic), sp["topic"]);
        trip_copy_posix(t->speak_url, sizeof(t->speak_url), sp["url"]);
        t->speak_bytes = sp["bytes"] | 0;
        trip_copy_s(t->speak_text, sizeof(t->speak_text), sp["text"]);
        // A truncated URL would be a wrong URL; drop it instead.
        if (strlen(sp["url"].as<const char*>()) >= sizeof(t->speak_url)) t->has_speak = false;
    }

    // ---- v3 ----
    JsonObjectConst wn = doc["wx_now"];
    trip_fill_wx_now(&t->now_here, wn["here"]);
    trip_fill_wx_now(&t->now_home, wn["home"]);

    JsonObjectConst ds = doc["dest"];
    t->dest_wx.code = -1;
    if (ds["city"].is<const char*>()) {
        t->has_dest = true;
        trip_copy_s(t->dest.city, sizeof(t->dest.city), ds["city"]);
        trip_copy_posix(t->dest.posix, sizeof(t->dest.posix), ds["posix"]);
        trip_fill_wx_now(&t->dest_wx, ds["wx"]);
        if (!t->dest.city[0]) t->has_dest = false;
    }

    JsonObjectConst th = doc["thread"];
    if (!th.isNull()) {
        t->thread.has = true;
        trip_copy_id(t->thread.topic, sizeof(t->thread.topic), th["topic"]);
        trip_copy_s(t->thread.label, sizeof(t->thread.label), th["label"]);
        JsonArrayConst items = th["items"].as<JsonArrayConst>();
        // Newest last: if the relay ever sends more than we keep, keep the tail.
        const size_t total = items.size();
        size_t skip = total > TRIP_THREAD_MAX ? total - TRIP_THREAD_MAX : 0;
        uint32_t sig = TRIP_FNV_SEED;
        char idb[48];
        for (JsonObjectConst ci : items) {
            if (skip) { skip--; continue; }
            if (t->thread.n >= TRIP_THREAD_MAX) break;
            TripChatItem& x = t->thread.items[t->thread.n];
            trip_copy_s(x.text, sizeof(x.text), ci["text"]);
            if (!x.text[0]) continue;                  // nothing to show
            const char* from = ci["from"] | "";
            x.me = !strcmp(from, "me");
            x.voice = ci["voice"] | false;
            x.at = trip_as_epoch(ci["at"]);
            trip_copy_id(idb, sizeof(idb), ci["id"]);
            sig = trip_fnv1a(sig, idb[0] ? idb : x.text);
            t->thread.n++;
        }
        t->thread.sig = trip_fnv1a(sig, t->thread.topic);
    }

    JsonObjectConst ha = doc["here_addr"];
    if (!ha.isNull()) {
        TripHereAddr& h = t->here_addr;
        trip_copy_s(h.label, sizeof(h.label), ha["label"]);
        trip_copy_s(h.addr_en, sizeof(h.addr_en), ha["addr_en"]);
        h.at = trip_as_epoch(ha["at"]);
        if (ha["addr_img"].is<JsonObjectConst>()) {
            const int w = ha["addr_img"]["w"] | 0, hh = ha["addr_img"]["h"] | 0;
            if (trip_img_dims_ok(w, hh)) {
                h.has_img = true;
                h.img_w = (uint16_t)w;
                h.img_h = (uint16_t)hh;
            }
        }
        h.has = h.label[0] || h.addr_en[0] || h.has_img;
    }

    // v4 texts: newest first as sent; items without a usable chat id are
    // still shown, they just can't be answered.
    JsonObjectConst tx = doc["texts"];
    if (!tx.isNull()) {
        t->has_texts = true;
        t->texts_unread = tx["unread"] | 0;
        if (t->texts_unread < 0) t->texts_unread = 0;
        for (JsonObjectConst it : tx["items"].as<JsonArrayConst>()) {
            if (t->text_n >= TRIP_TEXTS_MAX) break;
            TripText& x = t->texts[t->text_n];
            trip_copy_id(x.id, sizeof(x.id), it["id"]);
            trip_copy_s(x.from, sizeof(x.from), it["from"]);
            trip_copy_s(x.group, sizeof(x.group), it["group"]);
            trip_copy_s(x.text, sizeof(x.text), it["text"]);
            trip_copy_id(x.chat, sizeof(x.chat), it["chat"]);
            if (!trip_valid_chat(x.chat)) x.chat[0] = '\0';
            x.at = trip_as_epoch(it["at"]);
            if (!x.text[0] && !x.from[0]) continue;
            t->text_n++;
        }
    }
    JsonObjectConst dr = doc["text_draft"];
    if (!dr.isNull()) {
        TripDraft& d = t->draft;
        trip_copy_id(d.id, sizeof(d.id), dr["id"]);
        trip_copy_id(d.chat, sizeof(d.chat), dr["chat"]);
        trip_copy_s(d.to, sizeof(d.to), dr["to"]);
        trip_copy_s(d.text, sizeof(d.text), dr["text"]);
        d.state = trip_draft_state(dr["state"] | "");
        d.has = trip_valid_draft_id(d.id) && d.state != TDS_NONE;
        if (!d.has) memset(&d, 0, sizeof(d));
    }

    // v5 printer
    JsonObjectConst pr = doc["printer"];
    if (!pr.isNull()) {
        TripPrinter& p = t->printer;
        p.has = true;
        p.state = trip_printer_state(pr["state"] | "");
        trip_copy_s(p.name, sizeof(p.name), pr["name"]);
        trip_copy_s(p.job, sizeof(p.job), pr["job"]);
        p.pct = pr["pct"].is<float>() ? trip_round_i16(pr["pct"]) : -1;
        if (p.pct > 100) p.pct = 100;
        if (p.pct < -1) p.pct = -1;
        p.left_min = pr["left_min"].is<float>() ? (int32_t)pr["left_min"].as<float>() : -1;
        if (p.left_min < -1) p.left_min = -1;
        p.eta = trip_as_epoch(pr["eta"]);
        JsonArrayConst ly = pr["layer"];
        if (ly.size() == 2 && ly[0].is<int>() && ly[1].is<int>()) {
            p.layer = (int16_t)ly[0].as<int>();
            p.layers = (int16_t)ly[1].as<int>();
        }
        JsonObjectConst tp = pr["temps"];
        if (tp["nozzle"].is<float>()) { p.has_nozzle = true; p.nozzle = trip_round_i16(tp["nozzle"]); }
        if (tp["bed"].is<float>())    { p.has_bed = true;    p.bed = trip_round_i16(tp["bed"]); }
        for (JsonObjectConst a : pr["ams"].as<JsonArrayConst>()) {
            if (p.ams_n >= TRIP_AMS_MAX) break;
            TripAms& x = p.ams[p.ams_n];
            if (!trip_parse_hex_color(a["color"] | "", &x.rgb)) x.rgb = 0x808080;   // unknown: grey
            trip_copy_s(x.type, sizeof(x.type), a["type"]);
            x.active = a["active"] | false;
            p.ams_n++;
        }
        JsonObjectConst al = pr["alert"];
        if (!al.isNull()) {
            trip_copy_id(p.alert_id, sizeof(p.alert_id), al["id"]);
            const char* k = al["kind"] | "";
            p.alert_kind = !strcmp(k, "done") ? TPA_DONE : !strcmp(k, "failed") ? TPA_FAILED
                         : !strcmp(k, "attention") ? TPA_ATTENTION : TPA_NONE;
            trip_copy_s(p.alert_text, sizeof(p.alert_text), al["text"]);
            if (!p.alert_id[0] || p.alert_kind == TPA_NONE) { p.alert_kind = TPA_NONE; p.alert_id[0] = '\0'; }
        }
        p.cam_at = trip_as_epoch(pr["cam_at"]);
    }

    t->valid = true;
    return true;
}
