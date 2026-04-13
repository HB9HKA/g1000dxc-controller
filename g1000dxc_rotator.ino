/*
 * G-1000DXC Rotator Controller — ESP32
 * ──────────────────────────────────────────────────────────────────────────
 * Emulazione GS-232A via TCP porta 23  →  PSTRotator / HRD / Hamlib
 * Web UI su porta 80                   →  browser / smartphone
 * Posizione ricevuta via UART dal Nano (SoftwareSerial lato Nano)
 *
 * Pinout ESP32:
 *   GPIO 13  → Relay CW  (N.O., attivo LOW)
 *   GPIO 12  → Relay CCW (N.O., attivo LOW)
 *   GPIO 14  → Relay alimentazione G-1000DXC (N.O., attivo LOW)
 *   GPIO 16  → RX UART2 (da D10 del Nano, tramite partitore tensione)
 *   GPIO 17  → TX UART2 (verso D11 del Nano, non usato ora)
 *   GND      → GND comune con Nano e controller Yaesu
 *
 * Protocollo UART Nano→ESP32:
 *   Formato: "R<valore_intero>\n"   es. "R380\n"
 *   Intervallo: ~100ms
 *   Timeout: se nessun dato valido per 3s → azimuth congelato, warning seriale
 *
 * Calibrazione Nano ADC (10 bit, valori definitivi):
 *   ADC_NANO_0   = 13    (RAW @ 0° Nord)
 *   ADC_NANO_360 = 923   (RAW @ 360° Nord)
 *   ADC_NANO_400 = 1019  (RAW @ 400° fine corsa software)
 *
 * Protocollo GS-232A:
 *   C2     → AZ=xxx.x\r\n
 *   Mxxx   → vai ad azimuth xxx
 *   A/Q/S  → stop
 *   PON    → accendi G-1000DXC
 *   POFF   → spegni G-1000DXC
 *   PS     → stato alimentazione (risponde: POWER=ON o POWER=OFF)
 */

#include <WiFi.h>
#include <WebServer.h>
#include <WiFiManager.h>    // tzapu/WiFiManager
#include <ESPmDNS.h>
#include <Ticker.h>

// ─── HOSTNAME mDNS ──────────────────────────────────────────────────────────
#define MDNS_HOSTNAME  "rotore"
// Raggiungibile come: http://rotore.local  |  telnet rotore.local 23

// ─── PIN RELAY ──────────────────────────────────────────────────────────────
#define PIN_RELAY_CW    13
#define PIN_RELAY_CCW   12
#define PIN_RELAY_POWER 14   // relay alimentazione G-1000DXC
#define RELAY_ON        LOW
#define RELAY_OFF       HIGH
// Il relay di alimentazione ha logica invertita rispetto a CW/CCW
#define POWER_RELAY_ON  HIGH
#define POWER_RELAY_OFF LOW

// ─── UART2 (ricezione da Nano) ───────────────────────────────────────────────
#define UART2_RX       16
#define UART2_TX       17
#define UART2_BAUD     9600

// ─── CALIBRAZIONE (valori RAW definitivi del Nano) ──────────────────────────
const int   ADC_NANO_0   = 13;    // RAW Nano @ 0° Nord
const int   ADC_NANO_360 = 923;   // RAW Nano @ 360° Nord
const int   ADC_NANO_400 = 1019;  // RAW Nano @ 400° (fine corsa software)

// ─── PARAMETRI ROTORE ───────────────────────────────────────────────────────
const float AZ_TOLERANCE           = 1.0;   // gradi: tolleranza arrivo (~2-3 RAW Nano)
const float AZ_OVERSHOOT_COMP      = 1.0;
const float AZ_SOUTH_ZONE          = 5.0;
const float AZ_MAX                 = 400.0;  // fine corsa software (RAW=1019)
const unsigned long RELAY_PULSE_MAX = 60000;
const unsigned long UART_TIMEOUT    = 3000;

// ─── DEBUG SERIALE ──────────────────────────────────────────────────────────
// true  → stampa su Serial (USB) ogni 2s
// false → silenzioso (per deployment)
const bool DEBUG_MODE = true;
unsigned long lastDebugTime = 0;

// ─── SERVER ─────────────────────────────────────────────────────────────────
WiFiServer  telnetServer(23);
WebServer   webServer(80);
WiFiClient  telnetClient;

// ─── STATO ──────────────────────────────────────────────────────────────────
float  currentAz        = 0.0;
float  targetAz         = -1.0;   // target interno compensato (usato per stop)
float  requestedAz      = -1.0;   // target reale richiesto (mostrato in UI)
int    direction        = 0;
unsigned long rotateStartTime = 0;

// ─── STATO UART ─────────────────────────────────────────────────────────────
int   lastRawNano    = 0;
bool  nanoOk         = false;
unsigned long lastNanoTime = 0;
String uartBuf       = "";

// ─── STATO ALIMENTAZIONE ─────────────────────────────────────────────────────
bool  powerOn        = false;   // stato relay alimentazione G-1000DXC

void setPower(bool on) {
  powerOn = on;
  digitalWrite(PIN_RELAY_POWER, on ? POWER_RELAY_ON : POWER_RELAY_OFF);
  Serial.println(on ? "POWER: ON" : "POWER: OFF");
  // Spegnendo: stop rotazione per sicurezza
  if (!on) stopRotation();
}

// ─── WATCHDOG WIFI ──────────────────────────────────────────────────────────
Ticker wifiWatchdog;
void checkWifi() {
  if (WiFi.status() != WL_CONNECTED) WiFi.reconnect();
}

// ─── CONVERSIONE RAW NANO → AZIMUTH ─────────────────────────────────────────
// Interpolazione lineare su tutto il range 0-450°
float rawToAzimuth(int raw) {
  float az = (float)(raw - ADC_NANO_0) / (float)(ADC_NANO_400 - ADC_NANO_0) * AZ_MAX;
  if (az < 0)      az = 0;
  if (az > AZ_MAX) az = AZ_MAX;
  return az;
}

// ─── LETTURA UART DAL NANO ───────────────────────────────────────────────────
void leggiUART() {
  while (Serial2.available()) {
    char c = (char)Serial2.read();
    if (c == '\n') {
      uartBuf.trim();
      if (uartBuf.length() > 1 && uartBuf.charAt(0) == 'R') {
        int raw = uartBuf.substring(1).toInt();
        if (raw >= 0 && raw <= 1023) {
          lastRawNano  = raw;
          currentAz    = rawToAzimuth(raw);
          nanoOk       = true;
          lastNanoTime = millis();
        }
      }
      uartBuf = "";
    } else {
      if (uartBuf.length() < 16) uartBuf += c;
      else uartBuf = "";   // riga corrotta, scarica
    }
  }

  // Timeout Nano
  if (nanoOk && (millis() - lastNanoTime > UART_TIMEOUT)) {
    nanoOk = false;
    Serial.println("WARN: timeout UART Nano — azimuth congelato");
  }
}

// ─── CONTROLLO RELAY ────────────────────────────────────────────────────────
void stopRotation() {
  digitalWrite(PIN_RELAY_CW,  RELAY_OFF);
  digitalWrite(PIN_RELAY_CCW, RELAY_OFF);
  direction   = 0;
  targetAz    = -1.0;
  requestedAz = -1.0;
}

void rotateCW() {
  digitalWrite(PIN_RELAY_CCW, RELAY_OFF);
  delay(50);
  digitalWrite(PIN_RELAY_CW, RELAY_ON);
  direction = +1;
  rotateStartTime = millis();
}

void rotateCCW() {
  digitalWrite(PIN_RELAY_CW, RELAY_OFF);
  delay(50);
  digitalWrite(PIN_RELAY_CCW, RELAY_ON);
  direction = -1;
  rotateStartTime = millis();
}

// ─── AVVIO ROTAZIONE VERSO TARGET ───────────────────────────────────────────
void avviaRotazione(float az) {
  if (az < 0 || az > AZ_MAX) return;

  requestedAz = az;   // target reale, mostrato in UI

  float diff = az - currentAz;

  if (abs(diff) <= AZ_TOLERANCE) {
    stopRotation();
    return;
  }

  // Zona Sud: forza CCW se siamo vicino a 180° e puntiamo a Nord (0°)
  bool inSouthZone   = (currentAz >= (180.0 - AZ_SOUTH_ZONE) &&
                        currentAz <= (180.0 + AZ_SOUTH_ZONE));
  bool targetIsNorth = (az < AZ_SOUTH_ZONE);
  int newDir;
  if (inSouthZone && targetIsNorth) {
    newDir = -1;
  } else {
    newDir = (diff > 0) ? +1 : -1;
  }

  // Target interno compensato: il rotore si ferma sul punto richiesto.
  // L'offset viene applicato solo se non esce dai limiti fisici —
  // in quel caso il clamp annullerebbe la compensazione e il rotore
  // si fermerebbe corto (es. target=0° con CCW → targetAz=-1 → clampato a 0).
  float compensated = az + (newDir * AZ_OVERSHOOT_COMP);
  if (compensated >= 0 && compensated <= AZ_MAX) {
    targetAz = compensated;
  } else {
    targetAz = az;   // vicino al fine corsa: nessuna compensazione
  }

  if (newDir != direction) {
    if (newDir == +1) rotateCW();
    else              rotateCCW();
  }
}

// ─── LOGICA ROTAZIONE VERSO TARGET ──────────────────────────────────────────
void updateRotation() {
  if (targetAz < 0) return;

  if (!nanoOk) {
    stopRotation();
    return;
  }

  float diff = targetAz - currentAz;

  if (abs(diff) <= AZ_TOLERANCE) {
    stopRotation();
    return;
  }

  if (millis() - rotateStartTime > RELAY_PULSE_MAX) {
    stopRotation();
    Serial.println("WARN: stop forzato per timeout relay");
    return;
  }

  int newDir = (diff > 0) ? +1 : -1;
  if (newDir != direction) {
    if (newDir == +1) rotateCW();
    else              rotateCCW();
  }
}

// ─── GS-232A ────────────────────────────────────────────────────────────────
String gs232Response(String cmd) {
  cmd.trim();
  cmd.toUpperCase();

  if (cmd == "C2") {
    char buf[16];
    snprintf(buf, sizeof(buf), "AZ=%05.1f\r\n", currentAz);
    return String(buf);
  }

  if (cmd.startsWith("M") && cmd.length() >= 2) {
    float az = cmd.substring(1).toFloat();
    if (az >= 0 && az <= AZ_MAX) {
      avviaRotazione(az);
    }
    return "";
  }

  if (cmd == "A" || cmd == "Q" || cmd == "S") {
    stopRotation();
    return "";
  }

  if (cmd == "PON")  { setPower(true);  return "POWER=ON\r\n"; }
  if (cmd == "POFF") { setPower(false); return "POWER=OFF\r\n"; }
  if (cmd == "PS")   { return powerOn ? "POWER=ON\r\n" : "POWER=OFF\r\n"; }

  return "?\r\n";
}

// ─── WEB UI ─────────────────────────────────────────────────────────────────
const char WEB_PAGE[] PROGMEM = R"rawhtml(
<!DOCTYPE html>
<html lang="it">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>G-1000DXC</title>
<style>
  @import url('https://fonts.googleapis.com/css2?family=Share+Tech+Mono&family=Barlow:wght@300;600&display=swap');
  :root {
    --bg:#0a0e14;--panel:#111820;--border:#1e3a4a;
    --green:#00e5a0;--amber:#ffaa00;--red:#ff4455;
    --text:#c8dde8;--dim:#4a6070;
  }
  *{box-sizing:border-box;margin:0;padding:0;}
  body{background:var(--bg);color:var(--text);font-family:'Barlow',sans-serif;
       font-weight:300;min-height:100vh;display:flex;flex-direction:column;
       align-items:center;padding:24px 16px;gap:20px;}
  h1{font-family:'Share Tech Mono',monospace;font-size:1.1rem;
     letter-spacing:0.25em;color:var(--green);text-transform:uppercase;}
  .compass-wrap{position:relative;width:260px;height:260px;}
  canvas#compass{width:260px;height:260px;}
  .az-overlay{position:absolute;top:50%;left:50%;transform:translate(-50%,-50%);
              text-align:center;pointer-events:none;}
  .az-value{font-family:'Share Tech Mono',monospace;font-size:2.4rem;
            color:var(--green);line-height:1;}
  .az-label{font-size:0.7rem;letter-spacing:0.15em;color:var(--dim);margin-top:4px;}
  .status-row{display:flex;gap:12px;align-items:center;
              font-family:'Share Tech Mono',monospace;font-size:0.82rem;}
  .dot{width:8px;height:8px;border-radius:50%;background:var(--dim);transition:background 0.3s;}
  .dot.cw{background:var(--green);}
  .dot.ccw{background:var(--amber);}
  .panel{background:var(--panel);border:1px solid var(--border);border-radius:8px;
         padding:20px;width:100%;max-width:320px;display:flex;flex-direction:column;gap:14px;}
  .input-row{display:flex;gap:10px;align-items:center;}
  input[type=number]{flex:1;background:var(--bg);border:1px solid var(--border);
    border-radius:4px;color:var(--green);font-family:'Share Tech Mono',monospace;
    font-size:1.2rem;padding:10px 12px;outline:none;width:100%;}
  input[type=number]:focus{border-color:var(--green);}
  button{padding:10px 18px;border:none;border-radius:4px;
         font-family:'Share Tech Mono',monospace;font-size:0.85rem;
         letter-spacing:0.1em;cursor:pointer;transition:opacity 0.15s;}
  button:active{opacity:0.7;}
  .btn-go{background:var(--green);color:#000;}
  .btn-stop{background:var(--red);color:#fff;width:100%;}
  .presets{display:grid;grid-template-columns:repeat(5,1fr);gap:8px;}
  .preset{background:var(--bg);border:1px solid var(--border);border-radius:4px;
          color:var(--text);font-family:'Share Tech Mono',monospace;font-size:0.78rem;
          padding:8px 4px;text-align:center;cursor:pointer;}
  .preset:hover{border-color:var(--green);color:var(--green);}
  .sect-label{font-size:0.68rem;letter-spacing:0.2em;color:var(--dim);text-transform:uppercase;}
  .nano-bar{font-family:'Share Tech Mono',monospace;font-size:0.72rem;
            text-align:center;padding:6px 12px;border-radius:4px;
            border:1px solid var(--border);transition:all 0.3s;}
  .nano-ok{color:var(--green);border-color:var(--green);}
  .nano-warn{color:var(--red);border-color:var(--red);}
  .power-row{display:flex;align-items:center;gap:12px;
             padding:10px 14px;border:1px solid var(--border);border-radius:6px;
             background:var(--panel);width:100%;max-width:320px;}
  .power-label{font-family:'Share Tech Mono',monospace;font-size:0.78rem;
               letter-spacing:0.1em;color:var(--dim);flex:1;}
  .btn-pwr{font-family:'Share Tech Mono',monospace;font-size:0.8rem;
           letter-spacing:0.08em;padding:7px 16px;border-radius:4px;
           cursor:pointer;transition:all 0.2s;border:1px solid var(--border);
           background:var(--bg);color:var(--text);}
  .btn-pwr.active-on {border-color:var(--green);color:var(--green);}
  .btn-pwr.active-off{border-color:var(--red);  color:var(--red);  }
</style>
</head>
<body>
<h1>&#9679; G-1000DXC Controller</h1>

<div class="compass-wrap">
  <canvas id="compass" width="520" height="520"></canvas>
  <div class="az-overlay">
    <div class="az-value" id="azVal">---</div>
    <div class="az-label">AZIMUTH °</div>
  </div>
</div>

<div class="status-row">
  <div class="dot" id="dotDir"></div>
  <span id="lblDir">FERMO</span>
  <span style="color:var(--dim)">|</span>
  <span>TARGET: <span id="tgtVal" style="color:var(--amber)">---</span>°</span>
</div>

<div id="nanoBar" class="nano-bar nano-warn">Nano: in attesa...</div>

<div class="panel">
  <span class="sect-label">Azimuth target</span>
  <div class="input-row">
    <input type="number" id="azInput" min="0" max="400" placeholder="0-400">
    <button class="btn-go" onclick="goTo()">GO</button>
  </div>
  <span class="sect-label">Preset direzioni</span>
  <div class="presets">
    <button class="preset" onclick="sendAz(0)">N<br>0°</button>
    <button class="preset" onclick="sendAz(45)">NE<br>45°</button>
    <button class="preset" onclick="sendAz(90)">E<br>90°</button>
    <button class="preset" onclick="sendAz(135)">SE<br>135°</button>
    <button class="preset" onclick="sendAz(180)">S<br>180°</button>
    <button class="preset" onclick="sendAz(225)">SO<br>225°</button>
    <button class="preset" onclick="sendAz(270)">O<br>270°</button>
    <button class="preset" onclick="sendAz(315)">NO<br>315°</button>
    <button class="preset" onclick="sendAz(360)">N+<br>360°</button>
    <button class="preset" onclick="sendAz(400)" style="color:var(--amber)">MAX<br>400°</button>
  </div>
  <button class="btn-stop" onclick="stop()">&#9632; STOP</button>
</div>

<div class="power-row">
  <span class="power-label">G-1000DXC</span>
  <button class="btn-pwr" id="btnPwrOn"  onclick="setPwr('on')">ON</button>
  <button class="btn-pwr" id="btnPwrOff" onclick="setPwr('off')">OFF</button>
</div>

<script>
const canvas=document.getElementById('compass');
const ctx=canvas.getContext('2d');
const W=520,CX=W/2,CY=W/2,R=230;

function drawCompass(az,target){
  ctx.clearRect(0,0,W,W);
  ctx.beginPath();ctx.arc(CX,CY,R,0,Math.PI*2);
  ctx.fillStyle='#111820';ctx.fill();
  ctx.strokeStyle='#1e3a4a';ctx.lineWidth=2;ctx.stroke();
  const dirs=[{l:'N',a:0},{l:'E',a:90},{l:'S',a:180},{l:'O',a:270}];
  for(let i=0;i<36;i++){
    const angle=(i*10-90)*Math.PI/180,isMain=i%9===0,r1=isMain?R-28:R-16;
    ctx.beginPath();
    ctx.moveTo(CX+R*Math.cos(angle),CY+R*Math.sin(angle));
    ctx.lineTo(CX+r1*Math.cos(angle),CY+r1*Math.sin(angle));
    ctx.strokeStyle=isMain?'#00e5a0':'#1e3a4a';ctx.lineWidth=isMain?2:1;ctx.stroke();
  }
  ctx.font='bold 28px "Share Tech Mono"';ctx.textAlign='center';ctx.textBaseline='middle';
  dirs.forEach(d=>{
    const a=(d.a-90)*Math.PI/180,rf=R-52;
    ctx.fillStyle='#00e5a0';ctx.fillText(d.l,CX+rf*Math.cos(a),CY+rf*Math.sin(a));
  });
  if(target>=0){
    const ta=(target-90)*Math.PI/180;
    ctx.beginPath();ctx.arc(CX,CY,R-10,-Math.PI/2,ta);
    ctx.strokeStyle='rgba(255,170,0,0.25)';ctx.lineWidth=8;ctx.stroke();
    ctx.beginPath();ctx.arc(CX+(R-10)*Math.cos(ta),CY+(R-10)*Math.sin(ta),7,0,Math.PI*2);
    ctx.fillStyle='#ffaa00';ctx.fill();
  }
  const a=(az-90)*Math.PI/180;
  ctx.beginPath();ctx.moveTo(CX,CY);
  ctx.lineTo(CX+(R-20)*Math.cos(a),CY+(R-20)*Math.sin(a));
  ctx.strokeStyle='#00e5a0';ctx.lineWidth=3;ctx.stroke();
  ctx.beginPath();ctx.arc(CX,CY,8,0,Math.PI*2);ctx.fillStyle='#00e5a0';ctx.fill();
}

async function poll(){
  try{
    const r=await fetch('/status');
    const d=await r.json();
    document.getElementById('azVal').textContent=d.az.toFixed(1);
    document.getElementById('tgtVal').textContent=d.target>=0?d.target.toFixed(0):'---';
    const dot=document.getElementById('dotDir'),lbl=document.getElementById('lblDir');
    dot.className='dot';
    if(d.dir>0){dot.classList.add('cw');lbl.textContent='ROTAZ CW';}
    else if(d.dir<0){dot.classList.add('ccw');lbl.textContent='ROTAZ CCW';}
    else{lbl.textContent='FERMO';}
    const nb=document.getElementById('nanoBar');
    if(d.nano){nb.className='nano-bar nano-ok';nb.textContent='Nano OK \u2022 RAW: '+d.raw;}
    else{nb.className='nano-bar nano-warn';nb.textContent='\u26A0 Nano: nessun dato UART';}
    const on=document.getElementById('btnPwrOn');
    const off=document.getElementById('btnPwrOff');
    if(d.power){
      on.className='btn-pwr active-on';
      off.className='btn-pwr';
    } else {
      on.className='btn-pwr';
      off.className='btn-pwr active-off';
    }
    drawCompass(d.az,d.target);
  }catch(e){}
  setTimeout(poll,800);
}
function goTo(){const v=parseFloat(document.getElementById('azInput').value);if(!isNaN(v))sendAz(v);}
async function sendAz(az){await fetch('/goto?az='+az);}
async function stop(){await fetch('/stop');}
async function setPwr(s){await fetch('/power?state='+s);}
drawCompass(0,-1);poll();
</script>
</body>
</html>
)rawhtml";

// ─── SETUP WEB ROUTES ────────────────────────────────────────────────────────
void setupWebRoutes() {
  webServer.on("/", []() {
    webServer.send_P(200, "text/html", WEB_PAGE);
  });

  webServer.on("/status", []() {
    char buf[120];
    snprintf(buf, sizeof(buf),
      "{\"az\":%.1f,\"target\":%.1f,\"dir\":%d,\"nano\":%s,\"raw\":%d,\"power\":%s}",
      currentAz, requestedAz, direction,
      nanoOk ? "true" : "false",
      lastRawNano,
      powerOn ? "true" : "false");
    webServer.send(200, "application/json", buf);
  });

  webServer.on("/goto", []() {
    if (webServer.hasArg("az")) {
      float az = webServer.arg("az").toFloat();
      if (az >= 0 && az <= AZ_MAX) {
        avviaRotazione(az);
      }
    }
    webServer.send(200, "text/plain", "OK");
  });

  webServer.on("/stop", []() {
    stopRotation();
    webServer.send(200, "text/plain", "OK");
  });

  webServer.on("/power", []() {
    if (webServer.hasArg("state")) {
      String s = webServer.arg("state");
      if (s == "on")  setPower(true);
      if (s == "off") setPower(false);
    }
    webServer.send(200, "text/plain", powerOn ? "ON" : "OFF");
  });
}

// ─── SETUP ──────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);

  pinMode(PIN_RELAY_CW,    OUTPUT);
  pinMode(PIN_RELAY_CCW,   OUTPUT);
  pinMode(PIN_RELAY_POWER, OUTPUT);
  digitalWrite(PIN_RELAY_CW,    RELAY_OFF);
  digitalWrite(PIN_RELAY_CCW,   RELAY_OFF);
  digitalWrite(PIN_RELAY_POWER, POWER_RELAY_OFF);  // G-1000DXC spento all'avvio

  Serial2.begin(UART2_BAUD, SERIAL_8N1, UART2_RX, UART2_TX);
  Serial.println("UART2: RX=GPIO16, TX=GPIO17, baud=9600");

  WiFiManager wm;
  wm.setConfigPortalTimeout(120);
  if (!wm.autoConnect("RotorG1000-Setup")) {
    Serial.println("WiFi fallito, riavvio...");
    delay(3000);
    ESP.restart();
  }
  Serial.println("WiFi: " + WiFi.localIP().toString());

  if (MDNS.begin(MDNS_HOSTNAME)) {
    MDNS.addService("http",   "tcp", 80);
    MDNS.addService("telnet", "tcp", 23);
    Serial.println("mDNS: http://rotore.local | telnet rotore.local 23");
  }

  wifiWatchdog.attach(30, checkWifi);

  setupWebRoutes();
  webServer.begin();
  telnetServer.begin();
  telnetServer.setNoDelay(true);

  Serial.println("Pronto. GS-232A :23 | Web :80");
}

// ─── LOOP ───────────────────────────────────────────────────────────────────
void loop() {
  leggiUART();
  updateRotation();

  // Telnet GS-232A
  if (telnetServer.hasClient()) {
    if (!telnetClient || !telnetClient.connected()) {
      telnetClient = telnetServer.available();
      Serial.println("Telnet: client connesso");
    } else {
      telnetServer.available().stop();
    }
  }
  if (telnetClient && telnetClient.connected() && telnetClient.available()) {
    String line = "";
    while (telnetClient.available()) {
      char c = telnetClient.read();
      if (c == '\n' || c == '\r') { if (line.length() > 0) break; }
      else line += c;
    }
    if (line.length() > 0) {
      String resp = gs232Response(line);
      if (resp.length() > 0) telnetClient.print(resp);
      if (DEBUG_MODE) Serial.println("GS232 < " + line + " > " + resp);
    }
  }

  webServer.handleClient();

  if (DEBUG_MODE) {
    unsigned long now = millis();
    if (now - lastDebugTime >= 2000) {
      lastDebugTime = now;
      char buf[90];
      snprintf(buf, sizeof(buf),
        "Nano:%s RAW=%d AZ=%.1f° target=%.1f° dir=%+d",
        nanoOk ? "OK" : "TIMEOUT",
        lastRawNano, currentAz,
        targetAz >= 0 ? targetAz : -1.0f, direction);
      Serial.println(buf);
    }
  }

  delay(20);
}
