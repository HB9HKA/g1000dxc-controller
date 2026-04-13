/*
 * G-1000DXC — Arduino Nano: sensore posizione
 * ─────────────────────────────────────────────
 * Legge il potenziometro del rotore su A7 e invia
 * il valore RAW all'ESP32 via SoftwareSerial.
 *
 * Connessioni SoftwareSerial:
 *   D10 (TX Nano) → RX ESP32 (es. GPIO16)
 *   D11 (RX Nano) → TX ESP32 (es. GPIO17)  [non usato, ma riservato]
 *   GND Nano      → GND ESP32
 *
 * Nota: i livelli logici del Nano sono 5V, l'ESP32 accetta max 3.3V.
 * Inserire un partitore 2.2K/3.3K (o resistore 1K in serie) su D10→GPIO16
 * per proteggere l'ESP32.
 *
 * Formato messaggio: "R<valore>\n"  es. "R380\n"
 * Intervallo: ogni 100ms
 */

#include <SoftwareSerial.h>

// ─── PIN ────────────────────────────────────────────────────────────────────
#define PIN_ADC       A7   // ingresso potenziometro rotore
#define PIN_SW_TX     10   // TX verso ESP32
#define PIN_SW_RX     11   // RX da ESP32 (riservato, non usato ora)

// ─── PARAMETRI ──────────────────────────────────────────────────────────────
#define BAUD_SOFT     9600
#define INTERVALLO_MS 100   // ms tra un invio e l'altro
#define NUM_CAMPIONI  8     // media mobile per stabilizzare la lettura

SoftwareSerial espSerial(PIN_SW_RX, PIN_SW_TX);

unsigned long ultimoInvio = 0;

// ─── LETTURA ADC CON MEDIA MOBILE ───────────────────────────────────────────
int leggiADC() {
  long somma = 0;
  for (int i = 0; i < NUM_CAMPIONI; i++) {
    somma += analogRead(PIN_ADC);
    delayMicroseconds(200);
  }
  return (int)(somma / NUM_CAMPIONI);
}

// ─── SETUP ──────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);          // debug USB (hardware serial)
  espSerial.begin(BAUD_SOFT);    // comunicazione verso ESP32

  Serial.println("Nano sensore avviato");
  Serial.println("TX→ESP32 su D10 | ADC su A7");
}

// ─── LOOP ───────────────────────────────────────────────────────────────────
void loop() {
  unsigned long ora = millis();

  if (ora - ultimoInvio >= INTERVALLO_MS) {
    ultimoInvio = ora;

    int raw = leggiADC();

    // Invia all'ESP32: "R<valore>\n"
    espSerial.print('R');
    espSerial.println(raw);

    // Debug su seriale USB (visibile nell'IDE)
    Serial.print("RAW=");
    Serial.println(raw);
  }
}
