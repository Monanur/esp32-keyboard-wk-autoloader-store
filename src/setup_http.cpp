#include "log.h"
#include "setup_http.h"
#include "config.h"

#include <WebServer.h>
#include <LittleFS.h>
#include <WiFi.h>

static WebServer sServer(80);
static bool sUp = false;

static String htmlEscape(const String &in) {
  String out;
  out.reserve(in.length());
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else out += c;
  }
  return out;
}

static String jsonEscape(const String &in) {
  String out;
  out.reserve(in.length());
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '\\' || c == '"') {
      out += '\\';
      out += c;
    } else if (c == '\n' || c == '\r') {
      continue;
    } else {
      out += c;
    }
  }
  return out;
}

static String readWifiField(const char *key) {
  if (!LittleFS.exists(kWifiConfigPath)) return String();
  File f = LittleFS.open(kWifiConfigPath, "r");
  if (!f) return String();
  String body = f.readString();
  f.close();
  String needle = String("\"") + key + "\"";
  int k = body.indexOf(needle);
  if (k < 0) return String();
  int colon = body.indexOf(':', k + needle.length());
  if (colon < 0) return String();
  int q1 = body.indexOf('"', colon + 1);
  if (q1 < 0) return String();
  int q2 = body.indexOf('"', q1 + 1);
  if (q2 < 0) return String();
  return body.substring(q1 + 1, q2);
}

static String readSequenceFile() {
  if (!LittleFS.exists(kSequencePath)) return String("0.3 LEFT\n0.3 ENTER\n");
  File f = LittleFS.open(kSequencePath, "r");
  if (!f) return String("0.3 LEFT\n0.3 ENTER\n");
  String out;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() > 0 && !line.startsWith("#")) {
      out += line + "\n";
    }
  }
  f.close();
  if (out.isEmpty()) out = "0.3 LEFT\n0.3 ENTER\n";
  return out;
}

static const char *kPageHead =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>AutoStore - PSXTOOLS Edition</title>"
    "<style>"
    "body{font-family:system-ui,sans-serif;color:#f1f5f9;margin:0;padding:1.5rem 1rem;"
    "min-height:100vh;background:#070913 url('/bg.jpg') center/cover fixed no-repeat}"
    ".card{max-width:28rem;margin:0 auto;padding:1.4rem;border-radius:1rem;"
    "background:rgba(10,14,28,0.82);backdrop-filter:blur(8px);-webkit-backdrop-filter:blur(8px);"
    "border:1px solid rgba(56,189,248,0.35);box-shadow:0 0 25px rgba(56,189,248,0.2)}"
    "h1{margin:0 0 .2rem;font-size:1.5rem;background:linear-gradient(90deg,#38bdf8,#c084fc);"
    "-webkit-background-clip:text;-webkit-text-fill-color:transparent}"
    ".sub{font-size:.8rem;color:#94a3b8;margin-bottom:1rem;font-weight:600}"
    "label{display:block;margin:.8rem 0 .25rem;font-weight:600;font-size:.9rem;color:#e2e8f0}"
    "input,textarea{width:100%;box-sizing:border-box;padding:.55rem;border-radius:.5rem;"
    "border:1px solid rgba(148,163,184,0.3);background:rgba(15,23,42,0.85);color:#fff;font-family:monospace}"
    "input:focus,textarea:focus{outline:none;border-color:#38bdf8;box-shadow:0 0 8px rgba(56,189,248,0.4)}"
    "button{margin-top:1.2rem;width:100%;padding:.75rem;border:0;border-radius:.5rem;"
    "background:linear-gradient(90deg,#2563eb,#7c3aed);color:#fff;font-weight:700;cursor:pointer;"
    "box-shadow:0 4px 15px rgba(124,58,237,0.4)}"
    ".presets{display:flex;gap:.4rem;margin:.4rem 0;flex-wrap:wrap}"
    ".presets button{margin:0;width:auto;padding:.4rem .65rem;font-size:.8rem;font-weight:600;"
    "background:rgba(30,41,59,0.9);border:1px solid rgba(56,189,248,0.4);box-shadow:none}"
    ".presets button:hover{background:#1d4ed8;border-color:#38bdf8}"
    "p,.hint{color:#cbd5e1;font-size:.85rem;line-height:1.4}"
    ".ok{color:#4ade80}"
    "code{color:#38bdf8}"
    "</style></head><body><div class=card>";

static void handleBg() {
  if (LittleFS.exists("/bg.jpg")) {
    File f = LittleFS.open("/bg.jpg", "r");
    sServer.streamFile(f, "image/jpeg");
    f.close();
  } else {
    sServer.send(404, "text/plain", "not found");
  }
}

static void handleRoot() {
  String ssid = readWifiField("sta_ssid");
  String consoleIp = readWifiField("console_ip");
  String staIp = readWifiField("sta_ip");
  String gw = readWifiField("sta_gateway");
  String seq = readSequenceFile();

  String html = kPageHead;
  html += "<h1>AutoStore Setup</h1>";
  html += "<div class=sub>PSXTOOLS Community Edition by Funny</div>";
  html += "<p>Choose your Jailbreak key sequence or enter your home Wi-Fi (2.4 GHz).</p>";
  if (WiFi.status() == WL_CONNECTED) {
    html += "<p class=ok>Board is on home Wi-Fi. IP: <code>";
    html += WiFi.localIP().toString();
    html += "</code></p>";
  }
  html += "<form method=POST action=/save>";

  html += "<label>Key Sequence (nav_sequence.txt)</label>";
  html += "<div class=presets>";
  html += "<button type=button onclick=\"setSeq('0.3 LEFT\\n0.3 ENTER')\">WK Store</button>";
  html += "<button type=button onclick=\"setSeq('0.3 LEFT\\n0.3 LEFT\\n0.3 ENTER')\">Blu-ray (BD-JB)</button>";
  html += "<button type=button onclick=\"setSeq('0.3 UP\\n0.3 RIGHT\\n0.3 ENTER\\n1.5 ENTER')\">WebKit</button>";
  html += "<button type=button onclick=\"setSeq('0.3 RIGHT\\n0.3 DOWN\\n0.3 ENTER')\">Medien App</button>";
  html += "</div>";
  html += "<textarea id=seq name=seq rows=5>" + htmlEscape(seq) + "</textarea>";
  html += "<p class=hint>Format: <code>&lt;seconds&gt; &lt;KEY&gt;</code> (UP, DOWN, LEFT, RIGHT, ENTER).</p>";

  html += "<label>Home Wi-Fi name (SSID - optional)</label>";
  html += "<input name=ssid placeholder=\"optional\" value=\"" + htmlEscape(ssid) + "\">";
  html += "<label>Home Wi-Fi password</label>";
  html += "<input name=pass type=password placeholder=\"leave blank to keep current\">";
  html += "<label>Console IP (optional)</label>";
  html += "<input name=console_ip placeholder=\"blank = auto-detect on LAN\" value=\"" +
          htmlEscape(consoleIp) + "\">";
  html += "<label>Board static IP (optional)</label>";
  html += "<input name=sta_ip placeholder=\"blank = DHCP\" value=\"" +
          htmlEscape(staIp) + "\">";
  html += "<label>Router / gateway IP (only if static board IP)</label>";
  html += "<input name=gateway placeholder=\"needed with static board IP\" value=\"" +
          htmlEscape(gw) + "\">";

  html += "<button type=submit>Save and reboot</button>";
  html += "</form>";
  html += "<script>function setSeq(v){document.getElementById('seq').value=v;}</script>";
  html += "</div></body></html>";
  sServer.send(200, "text/html", html);
}

static void handleSave() {
  String ssid = sServer.arg("ssid");
  String pass = sServer.arg("pass");
  String consoleIp = sServer.arg("console_ip");
  String staIp = sServer.arg("sta_ip");
  String gw = sServer.arg("gateway");

  if (pass.isEmpty()) {
    String old = readWifiField("sta_pass");
    if (!old.isEmpty()) pass = old;
  }

  if (!ssid.isEmpty()) {
    String json = "{\n";
    json += "  \"mode\": \"home\",\n";
    json += "  \"sta_ssid\": \"" + jsonEscape(ssid) + "\",\n";
    json += "  \"sta_pass\": \"" + jsonEscape(pass) + "\",\n";
    if (!staIp.isEmpty()) {
      json += "  \"sta_ip\": \"" + jsonEscape(staIp) + "\",\n";
      if (!gw.isEmpty())
        json += "  \"sta_gateway\": \"" + jsonEscape(gw) + "\",\n";
      json += "  \"sta_subnet\": \"255.255.255.0\",\n";
    }
    if (!consoleIp.isEmpty()) {
      json += "  \"console_ip\": \"" + jsonEscape(consoleIp) + "\",\n";
    }
    json += "  \"softap\": true\n";
    json += "}\n";

    File f = LittleFS.open(kWifiConfigPath, "w");
    if (f) {
      f.print(json);
      f.close();
      LOG.println("[setup] saved /wifi.json");
    }
  }

  if (sServer.hasArg("seq")) {
    String seq = sServer.arg("seq");
    seq.replace("\r\n", "\n");
    if (!seq.endsWith("\n")) seq += "\n";
    LittleFS.mkdir("/config");
    File sf = LittleFS.open(kSequencePath, "w");
    if (sf) {
      sf.print(seq);
      sf.close();
      LOG.println("[setup] saved /config/nav_sequence.txt");
    }
  }

  String html = kPageHead;
  html += "<h1 class=ok>Saved</h1>";
  html += "<p>Settings and key sequence saved. Board is rebooting now.</p></div></body></html>";
  sServer.send(200, "text/html", html);
  delay(500);
  ESP.restart();
}

static void handleCaptiveRedirect() {
  sServer.sendHeader("Location", "http://10.1.1.1/", true);
  sServer.send(302, "text/plain", "");
}

static void handleGenerate204() {
  handleCaptiveRedirect();
}

static void handleHotspotDetect() {
  sServer.send(200, "text/html",
               "<HTML><HEAD><TITLE>Success</TITLE></HEAD>"
               "<BODY>Success<script>location.href=\"http://10.1.1.1/\";</script>"
               "</BODY></HTML>");
}

static void handleConnectTest() {
  handleCaptiveRedirect();
}

bool setupHttpBegin() {
  sServer.on("/", HTTP_GET, handleRoot);
  sServer.on("/bg.jpg", HTTP_GET, handleBg);
  sServer.on("/save", HTTP_POST, handleSave);
  sServer.on("/generate_204", HTTP_GET, handleGenerate204);
  sServer.on("/gen_204", HTTP_GET, handleGenerate204);
  sServer.on("/hotspot-detect.html", HTTP_GET, handleHotspotDetect);
  sServer.on("/library/test/success.html", HTTP_GET, handleHotspotDetect);
  sServer.on("/connecttest.txt", HTTP_GET, handleConnectTest);
  sServer.on("/ncsi.txt", HTTP_GET, handleConnectTest);
  sServer.on("/canonical.html", HTTP_GET, handleCaptiveRedirect);
  sServer.on("/success.txt", HTTP_GET, handleCaptiveRedirect);
  sServer.onNotFound(handleRoot);
  sServer.begin();
  sUp = true;
  LOG.println("[setup] SoftAP setup page at http://10.1.1.1/");
  return true;
}

void setupHttpLoop() {
  if (sUp) sServer.handleClient();
}
