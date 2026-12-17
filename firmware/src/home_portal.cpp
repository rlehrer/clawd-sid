// Home edition Wi-Fi setup: an open SoftAP "Clawd-Setup" with a captive portal.
//
// Hold PWR ~3 s and release (or boot with no network saved): the net task lets
// go of the radio, the board scans for networks, then starts the AP, a DNS
// server that answers every name with 192.168.4.1, and a small web server. A
// phone that joins gets the setup page by itself (iOS probes
// captive.apple.com/hotspot-detect.html, Android /generate_204; both get a
// redirect to the page). The page lists the networks the board can hear,
// takes a password, saves up to 3 networks (Home, iPhone hotspot, Other) and
// the city / fishing spot. Everything is stored only in the board's NVS.
//
// Runs in the main loop (home_portal_tick); nothing here touches LVGL.

#include "home.h"
#if TRIP_BUDDY && HOME_EDITION

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <esp_heap_caps.h>

enum { PS_OFF = 0, PS_WAIT_NET, PS_SCAN, PS_RUN, PS_CLOSING };
static int        state = PS_OFF;
static WebServer* web = nullptr;
static DNSServer* dns = nullptr;
static uint32_t   state_ms = 0, last_client_ms = 0, close_at = 0;
static char       saved_ssid[33] = "";
static bool       saved_flag = false;

#define SCAN_MAX 14
static char scan_ssid[SCAN_MAX][33];
static int  scan_rssi[SCAN_MAX];
static int  scan_n = 0;
static bool rescan = false;

#define IDLE_CLOSE_MS (15UL * 60 * 1000)   // no phone for this long (and a network saved): close

bool home_portal_active(void) { return state != PS_OFF; }
int  home_portal_clients(void) { return state == PS_RUN ? WiFi.softAPgetStationNum() : 0; }
bool home_portal_saved(char* ssid, size_t n) {
    if (!saved_flag) return false;
    saved_flag = false;
    strlcpy(ssid, saved_ssid, n);
    return true;
}

// ---------------------------------------------------------------------------
// Page
// ---------------------------------------------------------------------------

static void esc(String& o, const char* s) {
    for (; *s; s++) {
        switch (*s) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        case '\'': o += "&#39;"; break;
        default: o += *s;
        }
    }
}

static const char PAGE_HEAD[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Clawd setup</title><style>"
    "body{font-family:-apple-system,Helvetica,sans-serif;background:#141413;color:#f0efea;margin:0;padding:18px;font-size:20px}"
    "h1{color:#d97757;font-size:30px;margin:4px 0 14px}h2{font-size:22px;margin:22px 0 8px;color:#d97757}"
    "label{display:block;margin:14px 0 6px}"
    "input,select{width:100%;box-sizing:border-box;font-size:20px;padding:14px;border-radius:12px;border:1px solid #555;background:#262624;color:#f0efea}"
    ".r{display:flex;gap:8px;flex-wrap:wrap}.r label{flex:1;min-width:30%;margin:0;padding:14px 8px;border-radius:12px;background:#262624;text-align:center;border:2px solid #262624}"
    ".r input{display:none}.r input:checked+span{color:#d97757;font-weight:600}"
    "button{width:100%;font-size:24px;padding:18px;border:0;border-radius:14px;background:#d97757;color:#fff;margin-top:22px}"
    ".s{background:#3a3a37;font-size:18px;padding:12px;margin-top:8px}"
    ".hint{color:#b0aea5;font-size:17px;line-height:1.4}.box{background:#262624;border-radius:12px;padding:12px 14px;margin:8px 0}"
    "details{margin-top:18px}summary{font-size:20px;color:#d97757}"
    "</style></head><body>";

static void send_page(const char* note) {
    const HomeCfg& c = home_cfg();
    String o;
    o.reserve(6000);
    o += PAGE_HEAD;
    o += "<h1>Hi! I'm Clawd.</h1>";
    if (note && *note) { o += "<div class='box'>"; esc(o, note); o += "</div>"; }
    o += "<form method='post' action='/save'>";
    // Which slot
    int slot = 0;
    for (int i = 0; i < HOME_NETS; i++) if (!c.nets[i].ssid[0]) { slot = i; break; }
    static const char* const SLOT[HOME_NETS] = {"Home Wi-Fi", "iPhone hotspot", "Other"};
    o += "<h2>1. Which Wi-Fi is this?</h2><div class='r'>";
    for (int i = 0; i < HOME_NETS; i++) {
        o += "<label><input type='radio' name='slot' value='";
        o += i;
        o += "'";
        if (i == slot) o += " checked";
        o += "><span>";
        o += SLOT[i];
        o += "</span></label>";
    }
    o += "</div><p class='hint'>iPhone hotspot: on the iPhone open Settings &gt; Personal Hotspot, turn on "
         "<b>Allow Others to Join</b> and <b>Maximize Compatibility</b> (Clawd only speaks 2.4 GHz). "
         "Keep that screen open while Clawd joins.</p>";
    // Network
    o += "<h2>2. Pick the network</h2><select name='pick'>";
    o += "<option value=''>-- networks Clawd can hear --</option>";
    for (int i = 0; i < scan_n; i++) {
        o += "<option value='";
        esc(o, scan_ssid[i]);
        o += "'>";
        esc(o, scan_ssid[i]);
        o += scan_rssi[i] > -60 ? " (strong)" : scan_rssi[i] > -75 ? " (ok)" : " (weak)";
        o += "</option>";
    }
    o += "</select><label>...or type its name</label><input name='ssid' maxlength='32' autocapitalize='none' autocorrect='off'>";
    o += "<a href='/rescan' style='color:#d97757;display:block;margin-top:10px'>Scan again</a>";
    o += "<label>Password</label><input name='pass' type='password' id='pw' maxlength='63' autocapitalize='none' autocorrect='off'>"
         "<label style='display:flex;align-items:center;gap:10px'><input type='checkbox' style='width:auto' "
         "onclick=\"pw.type=this.checked?'text':'password'\">Show password</label>";
    // Place
    o += "<details><summary>Clock city and fishing spot</summary>";
    o += "<label>City (for the clock and weather)</label><input name='city' maxlength='31' value='"; esc(o, c.city); o += "'>";
    char b[40];
    o += "<div style='display:flex;gap:8px'><div style='flex:1'><label>Latitude</label><input name='lat' inputmode='decimal' value='";
    snprintf(b, sizeof(b), "%.4f", c.lat); o += b;
    o += "'></div><div style='flex:1'><label>Longitude</label><input name='lon' inputmode='decimal' value='";
    snprintf(b, sizeof(b), "%.4f", c.lon); o += b;
    o += "'></div></div><label>Time zone</label><select name='tz'>";
    for (int i = 0; i < HL_ZONES_N; i++) {
        o += "<option value='"; o += i; o += "'";
        if (!strcmp(c.tz, HL_ZONES[i].posix)) o += " selected";
        o += ">"; o += HL_ZONES[i].name; o += "</option>";
    }
    o += "</select><label>Fishing spot</label><input name='spot' maxlength='31' value='"; esc(o, c.spot); o += "'>";
    o += "<div style='display:flex;gap:8px'><div style='flex:1'><label>Latitude</label><input name='slat' inputmode='decimal' value='";
    snprintf(b, sizeof(b), "%.4f", c.slat); o += b;
    o += "'></div><div style='flex:1'><label>Longitude</label><input name='slon' inputmode='decimal' value='";
    snprintf(b, sizeof(b), "%.4f", c.slon); o += b;
    o += "'></div></div><label>NOAA tide station</label><input name='station' inputmode='numeric' maxlength='7' value='";
    esc(o, c.station);
    o += "'><label>NOAA water temperature station (blank = none)</label><input name='met' inputmode='numeric' maxlength='7' value='";
    esc(o, c.met);
    o += "'><p class='hint'>Station ids: tidesandcurrents.noaa.gov. 9414131 = Pillar Point (Half Moon Bay), "
         "9415020 = Point Reyes (water temp), 9414750 = Alameda.</p></details>";
    o += "<button type='submit'>Save</button></form>";
    // Saved networks
    bool any = false;
    for (int i = 0; i < HOME_NETS; i++) if (c.nets[i].ssid[0]) any = true;
    if (any) {
        o += "<h2>Saved</h2>";
        for (int i = 0; i < HOME_NETS; i++) {
            if (!c.nets[i].ssid[0]) continue;
            o += "<form method='post' action='/forget' class='box'><b>";
            o += SLOT[i];
            o += ":</b> ";
            esc(o, c.nets[i].ssid);
            o += "<input type='hidden' name='slot' value='"; o += i;
            o += "'><button class='s' type='submit'>Forget</button></form>";
        }
    }
    o += "<p class='hint'>Clawd keeps passwords only on the device. Hold its PWR button 3 seconds to open this page again.</p>";
    o += "</body></html>";
    web->sendHeader("Cache-Control", "no-store");
    web->send(200, "text/html", o);
}

static void send_done(const char* ssid) {
    String o;
    o.reserve(1500);
    o += PAGE_HEAD;
    o += "<h1>Saved!</h1><div class='box'>Clawd is joining <b>";
    esc(o, ssid);
    o += "</b> now. Watch his screen: the Wi-Fi line on the clock page says when he's online.</div>"
         "<p class='hint'>You can close this page. Your phone will go back to its usual Wi-Fi by itself. "
         "If Clawd can't connect, hold his PWR button 3 seconds and try again.</p></body></html>";
    web->send(200, "text/html", o);
}

static void redirect(void) {
    web->sendHeader("Location", "http://192.168.4.1/", true);
    web->send(302, "text/plain", "");
}

static bool num_arg(const char* name, double lo, double hi, double* out) {
    if (!web->hasArg(name)) return false;
    String s = web->arg(name);
    s.trim();
    if (!s.length()) return false;
    char* e;
    const double v = strtod(s.c_str(), &e);
    if (e == s.c_str() || v < lo || v > hi) return false;
    *out = v;
    return true;
}

static void str_arg(const char* name, char* dst, size_t n) {
    if (!web->hasArg(name)) return;
    String s = web->arg(name);
    s.trim();
    strlcpy(dst, s.c_str(), n);
}

static void on_save(void) {
    HomeCfg c = home_cfg();
    const int slot = web->hasArg("slot") ? web->arg("slot").toInt() : 0;
    String ssid = web->arg("ssid");
    ssid.trim();
    if (!ssid.length()) ssid = web->arg("pick");
    const String pass = web->arg("pass");
    if (ssid.length() > 32) { send_page("That network name is too long."); return; }
    if (pass.length() && (pass.length() < 8 || pass.length() > 63)) {
        send_page("Wi-Fi passwords are 8 to 63 characters. Nothing was saved.");
        return;
    }
    if (ssid.length() && slot >= 0 && slot < HOME_NETS) {
        HomeNet& n = c.nets[slot];
        const bool same = !strcmp(n.ssid, ssid.c_str());
        // The same network in another slot moves here.
        for (int i = 0; i < HOME_NETS; i++)
            if (i != slot && !strcmp(c.nets[i].ssid, ssid.c_str())) memset(&c.nets[i], 0, sizeof(c.nets[i]));
        strlcpy(n.ssid, ssid.c_str(), sizeof(n.ssid));
        if (pass.length() || !same) strlcpy(n.pass, pass.c_str(), sizeof(n.pass));
    }
    str_arg("city", c.city, sizeof(c.city));
    str_arg("spot", c.spot, sizeof(c.spot));
    double v;
    if (num_arg("lat", -90, 90, &v)) c.lat = v;
    if (num_arg("lon", -180, 180, &v)) c.lon = v;
    if (num_arg("slat", -90, 90, &v)) c.slat = v;
    if (num_arg("slon", -180, 180, &v)) c.slon = v;
    if (num_arg("tz", 0, HL_ZONES_N - 1, &v)) strlcpy(c.tz, HL_ZONES[(int)v].posix, sizeof(c.tz));
    char st[8] = "";
    str_arg("station", st, sizeof(st));
    if (hl_station_ok(st)) strlcpy(c.station, st, sizeof(c.station));
    if (web->hasArg("met")) {
        str_arg("met", st, sizeof(st));
        if (!st[0] || hl_station_ok(st)) strlcpy(c.met, st, sizeof(c.met));
    }
    home_cfg_save(c);
    Serial.printf("portal: saved (slot %d \"%s\", password %s)\n", slot, ssid.c_str(), pass.length() ? "set" : "none");
    if (ssid.length()) {
        strlcpy(saved_ssid, ssid.c_str(), sizeof(saved_ssid));
        saved_flag = true;
        send_done(ssid.c_str());
        state = PS_CLOSING;
        close_at = millis() + 6000;                    // let the page arrive, then join the network
    } else {
        send_page("Saved the city and spot.");
    }
}

static void on_forget(void) {
    HomeCfg c = home_cfg();
    const int slot = web->arg("slot").toInt();
    if (slot >= 0 && slot < HOME_NETS) memset(&c.nets[slot], 0, sizeof(c.nets[slot]));
    home_cfg_save(c);
    send_page("Forgotten.");
}

static void on_root(void) {
    // Another host name (captive.apple.com ...): send the phone to our address.
    if (web->hostHeader() != "192.168.4.1") { redirect(); return; }
    send_page(nullptr);
}

static void on_rescan(void) {
    rescan = true;
    String o = PAGE_HEAD;
    o += "<h1>Scanning...</h1><p class='hint'>Back in a few seconds.</p>"
         "<script>setTimeout(function(){location.href='/'},5000)</script></body></html>";
    web->send(200, "text/html", o);
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

static void collect_scan(int found) {
    scan_n = 0;
    for (int k = 0; k < found; k++) {
        const String s = WiFi.SSID(k);
        if (!s.length()) continue;
        bool dup = false;
        for (int j = 0; j < scan_n; j++) if (!strcmp(scan_ssid[j], s.c_str())) {
            dup = true;
            if (WiFi.RSSI(k) > scan_rssi[j]) scan_rssi[j] = WiFi.RSSI(k);
        }
        if (dup || scan_n >= SCAN_MAX) continue;
        strlcpy(scan_ssid[scan_n], s.c_str(), sizeof(scan_ssid[0]));
        scan_rssi[scan_n++] = WiFi.RSSI(k);
    }
    for (int a = 1; a < scan_n; a++)                   // strongest first
        for (int b = a; b > 0 && scan_rssi[b] > scan_rssi[b - 1]; b--) {
            char t[33]; strlcpy(t, scan_ssid[b], 33); strlcpy(scan_ssid[b], scan_ssid[b - 1], 33); strlcpy(scan_ssid[b - 1], t, 33);
            const int r = scan_rssi[b]; scan_rssi[b] = scan_rssi[b - 1]; scan_rssi[b - 1] = r;
        }
    WiFi.scanDelete();
    Serial.printf("portal: %d networks heard\n", scan_n);
}

static void start_ap(void) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    if (!WiFi.softAP(HOME_AP_SSID, nullptr, 6, 0, 2)) Serial.println("portal: softAP failed");
    dns = new DNSServer();
    dns->setErrorReplyCode(DNSReplyCode::NoError);
    dns->start(53, "*", IPAddress(192, 168, 4, 1));
    web = new WebServer(80);
    web->on("/", HTTP_GET, on_root);
    web->on("/save", HTTP_POST, on_save);
    web->on("/forget", HTTP_POST, on_forget);
    web->on("/rescan", HTTP_GET, on_rescan);
    web->onNotFound(redirect);                          // hotspot-detect.html, generate_204, ...
    const char* hdrs[] = {"Host"};
    web->collectHeaders(hdrs, 1);
    web->begin();
    last_client_ms = millis();
    Serial.printf("portal: AP \"%s\" up at 192.168.4.1 (free %u)\n", HOME_AP_SSID,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void home_portal_start(void) {
    if (state != PS_OFF) return;
    state = PS_WAIT_NET;
    state_ms = millis();
    home_net_pause(true);
    Serial.println("portal: starting");
    home_ui_setup_state();
}

void home_portal_stop(void) {
    if (state == PS_OFF) return;
    if (web) { web->stop(); delete web; web = nullptr; }
    if (dns) { dns->stop(); delete dns; dns = nullptr; }
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    state = PS_OFF;
    home_net_pause(false);
    home_net_cfg_changed();
    Serial.printf("portal: stopped (free %u)\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    home_ui_setup_state();
}

void home_portal_tick(void) {
    switch (state) {
    case PS_OFF:
        return;
    case PS_WAIT_NET:
        if (!home_net_paused() && millis() - state_ms < 15000) return;   // wait for the net task to let go
        WiFi.mode(WIFI_STA);
        WiFi.scanNetworks(true, false);
        state = PS_SCAN;
        state_ms = millis();
        return;
    case PS_SCAN: {
        const int r = WiFi.scanComplete();
        if (r == WIFI_SCAN_RUNNING && millis() - state_ms < 10000) return;
        collect_scan(r > 0 ? r : 0);
        start_ap();
        state = PS_RUN;
        home_ui_setup_state();
        return;
    }
    case PS_RUN:
    case PS_CLOSING:
        dns->processNextRequest();
        web->handleClient();
        if (WiFi.softAPgetStationNum() > 0) last_client_ms = millis();
        if (rescan) {
            rescan = false;
            const int r = WiFi.scanNetworks(false, false);   // ~2 s; the AP blinks meanwhile
            collect_scan(r > 0 ? r : 0);
        }
        if (state == PS_CLOSING && (int32_t)(millis() - close_at) >= 0) { home_portal_stop(); return; }
        if (home_has_networks() && millis() - last_client_ms > IDLE_CLOSE_MS) {
            Serial.println("portal: nobody joined for 15 min, closing");
            home_portal_stop();
        }
        return;
    }
}

#endif
