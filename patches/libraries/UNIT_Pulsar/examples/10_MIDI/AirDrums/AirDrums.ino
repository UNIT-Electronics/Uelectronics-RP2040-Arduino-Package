/*
  UNIT Electronics - Pulsar RP2350A
  Batería en el aire (USB MIDI)

  Toma la tarjeta como una baqueta y toca: suena en el momento en que
  frenas el golpe, como si pegaras en un tambor de verdad. El tambor
  depende de dónde termina el golpe:

    al centro, a la altura normal      -> caja      (LEDs blancos)
    a la izquierda                     -> hi-hat    (LEDs cian)
    a la derecha                       -> platillo  (LEDs amarillos)
    al centro, terminando más arriba   -> tom       (LEDs morados)
    con la punta muy hacia abajo       -> bombo     (LEDs rojos)

  Entre más rápido bajas la baqueta, más fuerte suena. Los NeoPixels
  muestran con un color tenue el tambor al que apuntas y destellan
  con cada golpe.

  Al encenderla, déjala quieta un segundo (LEDs ámbar) mientras mide
  el giroscopio. Luego apunta al frente y pulsa BOOT: ese es el centro
  (la caja). Si con el tiempo los tambores se recorren hacia un lado,
  vuelve a apuntar al frente y pulsa BOOT.

  La tarjeta aparece como el instrumento MIDI "Pulsar MIDI", sin
  instalar drivers. Para oírla abre la página Pulsar MIDI en Chrome
  o Edge:
    https://unit-electronics-mx.github.io/pulsar-rp2350-midi/
  o usa cualquier programa de música (Ableton, FL Studio, Reaper,
  GarageBand...) con un kit de batería en el canal 10.

  Cómo funciona:
  - El giroscopio mide qué tan rápido gira la muñeca, y el
    acelerómetro dónde está "abajo". Juntos (filtro de Mahony) dan
    hacia dónde apunta la punta de la baqueta en todo momento, también
    mientras se mueve.
  - Un golpe es la punta bajando rápido. Suena en cuanto la bajada empieza a frenar
    (la baqueta "pega"), y la velocidad MIDI sale de qué tan rápido
    bajaba.
  - El tambor sale de hacia dónde apunta la punta en ese instante.

  Ajustes en vivo (los manda la página; también cualquier programa MIDI):
  Control Change en el canal 16
    CC 21 = canal (1..16)
    CC 22 = sensibilidad: rapidez mínima de un golpe, en pasos de 25 °/s
            (5..40, p. ej. 8 = 200 °/s; menos = más sensible)
    CC 23 = velocidad mínima (1..127)   CC 24 = velocidad máxima (1..127)
    CC 30 = la tarjeta contesta con sus ajustes actuales

  Requiere: "SparkFun BMI270 Arduino Library" y "Adafruit NeoPixel"
  (Library Manager). La librería MIDIUSB ya viene con el core.

  Author: Adrián Rabadán Ortiz
  Copyright (c) 2026 UNIT Electronics
  Released under the MIT License: you may copy, modify and use
  this example in your own projects, commercial or not.
*/

#ifndef ARDUINO_UNIT_PULSAR_RP2350A
#error "This example is intended for the UNIT Pulsar RP2350A."
#endif

#include <Wire.h>
#include <MIDIUSB.h>
#include <SparkFun_BMI270_Arduino_Library.h>
#include <Adafruit_NeoPixel.h>

// ---- Ajustes (valores de inicio; la página los puede cambiar en vivo) ----
uint8_t canal = 10;          // 1..16 (10 = batería General MIDI)
float golpeGps = 200;        // rapidez mínima de la punta bajando para contar como golpe (°/s)
uint8_t velocidadMin = 25;   // velocidad de un golpe suave
uint8_t velocidadMax = 127;  // velocidad de un golpe fuerte

// ---- Dónde está cada tambor ----
constexpr float LADO_GRADOS = 28;      // a partir de aquí (izq. o der. del centro) es hi-hat o platillo
constexpr float BOMBO_GRADOS = -40;    // punta más abajo que esto al pegar = bombo
constexpr float TOM_GRADOS = 12;       // punta más arriba que esto al pegar (al centro) = tom
constexpr bool INVERTIR_PUNTA = false; // true si arriba/abajo y los lados salen al revés

// ---- Respuesta del golpe ----
constexpr float FUERTE_GPS = 1400;     // a esta rapidez el golpe da la velocidad máxima (°/s)
constexpr float FRENADO = 0.80f;       // suena en cuanto la rapidez cae a esta fracción de su pico
                                       // (más alto = antes; 0.35 espera a que casi se detenga)
constexpr uint32_t ENTRE_GOLPES_MS = 45;
constexpr uint32_t DURACION_MS = 80;   // cuánto dura la nota antes del Note Off

constexpr uint8_t BRILLO = 60;         // brillo máximo de los NeoPixels (0..255)
constexpr uint8_t BRILLO_LISTO = 6;    // brillo del tambor al que apuntas
constexpr uint8_t CANAL_AJUSTES = 16;  // canal por el que llegan los ajustes
constexpr bool DEPURAR = false;        // true = manda las lecturas del sensor por el Monitor Serie
constexpr uint8_t EJEMPLO_ID = 2;      // así la página sabe qué ejemplo es (1 = Shaker)

// ---- Tambores: nota General MIDI y color ----
struct Tambor {
    const char *nombre;
    uint8_t nota;
    uint8_t r, g, b;
};

enum { CAJA, HIHAT, PLATILLO, BOMBO, TOM };
const Tambor TAMBORES[] = {
    {"caja",     38, 255, 255, 255},
    {"hi-hat",   42,   0, 200, 255},
    {"platillo", 49, 255, 200,   0},
    {"bombo",    36, 255,   0,   0},
    {"tom",      48, 170,   0, 255},
};

BMI270 imu;
Adafruit_NeoPixel pixels(NUM_NEOPIXEL, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

// ============================================================
// MIDI
// ============================================================

void notaOn(uint8_t ch, uint8_t n, uint8_t velocidad) {
    midiEventPacket_t msg = {0x09, (uint8_t)(0x90 | (ch - 1)), n, velocidad};
    MidiUSB.sendMIDI(msg);
    MidiUSB.flush();   // que salga ya: cada milisegundo cuenta
}

void notaOff(uint8_t ch, uint8_t n) {
    midiEventPacket_t msg = {0x08, (uint8_t)(0x80 | (ch - 1)), n, 0};
    MidiUSB.sendMIDI(msg);
}

void controlChange(uint8_t ch, uint8_t control, uint8_t valor) {
    midiEventPacket_t msg = {0x0B, (uint8_t)(0xB0 | (ch - 1)), control, valor};
    MidiUSB.sendMIDI(msg);
}

void enviarAjustes() {
    controlChange(CANAL_AJUSTES, 31, EJEMPLO_ID);
    controlChange(CANAL_AJUSTES, 21, canal);
    controlChange(CANAL_AJUSTES, 22, (uint8_t)(golpeGps / 25 + 0.5f));
    controlChange(CANAL_AJUSTES, 23, velocidadMin);
    controlChange(CANAL_AJUSTES, 24, velocidadMax);
}

void leerAjustes() {
    while (true) {
        midiEventPacket_t msg = MidiUSB.read();
        if (msg.header == 0) {
            break;
        }
        const bool esCC = (msg.byte1 & 0xF0) == 0xB0;
        const bool canalAjustes = (msg.byte1 & 0x0F) == CANAL_AJUSTES - 1;
        if (!esCC || !canalAjustes) {
            continue;
        }
        const uint8_t valor = msg.byte3;
        switch (msg.byte2) {
            case 21: canal = constrain(valor, 1, 16); break;
            case 22: golpeGps = constrain(valor, 5, 40) * 25.0f; break;
            case 23: velocidadMin = constrain(valor, 1, 127); break;
            case 24: velocidadMax = constrain(valor, 1, 127); break;
            case 30: break;
            default: continue;
        }
        enviarAjustes();
        Serial.printf("Ajustes: canal %u, golpe desde %.0f °/s, velocidad %u..%u\n",
                      canal, golpeGps, velocidadMin, velocidadMax);
    }
}

// ============================================================
// IMU y orientación
// ============================================================

bool iniciarImu() {
    if (imu.beginI2C(BMI2_I2C_PRIM_ADDR, Wire) != BMI2_OK &&
        imu.beginI2C(BMI2_I2C_SEC_ADDR, Wire) != BMI2_OK) {
        return false;
    }
    bmi2_sens_config config;
    config.type = BMI2_ACCEL;
    imu.getConfig(&config);
    config.cfg.acc.range = BMI2_ACC_RANGE_16G;
    config.cfg.acc.odr = BMI2_ACC_ODR_1600HZ;   // 1600 lecturas/s: menos retraso
    if (imu.setConfig(config) != BMI2_OK) {
        return false;
    }
    config.type = BMI2_GYRO;
    imu.getConfig(&config);
    config.cfg.gyr.range = BMI2_GYR_RANGE_2000;   // un golpe rápido pasa de 1000 °/s
    config.cfg.gyr.odr = BMI2_GYR_ODR_1600HZ;
    return imu.setConfig(config) == BMI2_OK;
}

// Lo que marca el giroscopio quieto (se resta a cada lectura)
float sesgoX = 0, sesgoY = 0, sesgoZ = 0;

// Orientación como cuaternión (w, x, y, z): de la tarjeta al mundo
float qw = 1, qx = 0, qy = 0, qz = 0;

// Filtro de Mahony: el giroscopio gira la orientación y el acelerómetro
// la corrige poco a poco hacia la gravedad, solo cuando la tarjeta no
// está acelerando (durante un golpe la aceleración no es la gravedad).
void actualizarOrientacion(float gx, float gy, float gz,
                           float ax, float ay, float az, float dt, float kp) {
    const float n = sqrtf(ax * ax + ay * ay + az * az);
    if (fabsf(n - 1.0f) < 0.15f) {
        ax /= n; ay /= n; az /= n;
        // Gravedad que esperamos ver según la orientación actual
        const float vx = 2 * (qx * qz - qw * qy);
        const float vy = 2 * (qw * qx + qy * qz);
        const float vz = qw * qw - qx * qx - qy * qy + qz * qz;
        // El error es el giro entre la gravedad medida y la esperada
        gx += kp * (ay * vz - az * vy);
        gy += kp * (az * vx - ax * vz);
        gz += kp * (ax * vy - ay * vx);
    }
    const float h = 0.5f * dt;
    const float w = qw, x = qx, y = qy, z = qz;
    qw += (-x * gx - y * gy - z * gz) * h;
    qx += ( w * gx + y * gz - z * gy) * h;
    qy += ( w * gy - x * gz + z * gx) * h;
    qz += ( w * gz + x * gy - y * gx) * h;
    const float m = 1.0f / sqrtf(qw * qw + qx * qx + qy * qy + qz * qz);
    qw *= m; qx *= m; qy *= m; qz *= m;
}

// Hacia dónde apunta la punta: altura (+ arriba) y rumbo, en grados
float altura = 0, rumbo = 0, centro = 0;

void calcularPunta() {
    // La punta es el eje X de la tarjeta (al revés si INVERTIR_PUNTA)
    const float s = INVERTIR_PUNTA ? 1.0f : -1.0f;
    const float px = s * (1 - 2 * (qy * qy + qz * qz));
    const float py = s * (2 * (qx * qy + qw * qz));
    const float pz = s * (2 * (qx * qz - qw * qy));
    altura = asinf(constrain(pz, -1.0f, 1.0f)) * RAD_TO_DEG;
    rumbo = atan2f(py, px) * RAD_TO_DEG;
}

// Rumbo respecto al centro, de -180 a 180 (positivo = izquierda)
float rumboRelativo() {
    float r = rumbo - centro;
    while (r > 180) r -= 360;
    while (r < -180) r += 360;
    return r;
}

int tamborAlQueApunta() {
    if (altura < BOMBO_GRADOS) return BOMBO;
    const float r = rumboRelativo();
    if (r > LADO_GRADOS) return HIHAT;
    if (r < -LADO_GRADOS) return PLATILLO;
    if (altura > TOM_GRADOS) return TOM;
    return CAJA;
}

// Mide el sesgo del giroscopio con la tarjeta quieta (~1 s)
void medirGiroscopio() {
    while (true) {
        for (int i = 0; i < NUM_NEOPIXEL; i++) {
            pixels.setPixelColor(i, pixels.Color(BRILLO / 2, BRILLO / 4, 0));   // ámbar
        }
        pixels.show();

        float sx = 0, sy = 0, sz = 0, maximo = 0;
        int n = 0;
        while (n < 300) {
            if (imu.getSensorData() == BMI2_OK) {
                sx += imu.data.gyroX;
                sy += imu.data.gyroY;
                sz += imu.data.gyroZ;
                maximo = max(maximo, fabsf(imu.data.gyroX) + fabsf(imu.data.gyroY) + fabsf(imu.data.gyroZ));
                n++;
            }
            delay(3);
        }
        if (maximo < 15) {   // estuvo quieta: medición buena
            sesgoX = sx / n;
            sesgoY = sy / n;
            sesgoZ = sz / n;
            return;
        }
        Serial.println("Se movió: deja la tarjeta quieta...");
    }
}

// ============================================================
// NeoPixels
// ============================================================

int tamborListo = CAJA;
int tamborGolpe = CAJA;
float destello = 0;   // 0..1

void mostrarLeds() {
    const Tambor &listo = TAMBORES[tamborListo];
    const Tambor &golpe = TAMBORES[tamborGolpe];
    const float d = destello * BRILLO / 255.0f;
    const float l = (1 - destello) * BRILLO_LISTO / 255.0f;
    const uint32_t color = pixels.Color(golpe.r * d + listo.r * l,
                                        golpe.g * d + listo.g * l,
                                        golpe.b * d + listo.b * l);
    for (int i = 0; i < NUM_NEOPIXEL; i++) {
        pixels.setPixelColor(i, color);
    }
    pixels.show();
    destello *= 0.85f;
}

// ============================================================
// Setup / loop
// ============================================================

void setup() {
    Serial.begin(115200);

    pixels.begin();
    pixels.clear();
    pixels.show();

    MidiUSB.setName("Pulsar MIDI");
    MidiUSB.begin();

    Wire.setSDA(PIN_IMU_SDA);
    Wire.setSCL(PIN_IMU_SCL);
    Wire.setClock(1000000);   // el BMI270 acepta I2C a 1 MHz: lecturas más rápidas
    Wire.begin();

    while (!iniciarImu()) {
        Serial.println("BMI270 no encontrado, reintentando...");
        pixels.setPixelColor(1, (millis() / 250) % 2 ? pixels.Color(BRILLO, 0, 0) : 0);
        pixels.show();
        delay(1000);
    }

    medirGiroscopio();

    // Orientación de arranque: el acelerómetro converge rápido estando quieta
    uint32_t antes = micros();
    for (int i = 0; i < 400; i++) {
        if (imu.getSensorData() == BMI2_OK) {
            const uint32_t t = micros();
            actualizarOrientacion(0, 0, 0, imu.data.accelX, imu.data.accelY, imu.data.accelZ,
                                  (t - antes) * 1e-6f, 20.0f);
            antes = t;
        }
        delay(2);
    }
    calcularPunta();
    centro = rumbo;
    Serial.println("Listo: apunta al frente, pulsa BOOT para centrar y toca.");
}

void loop() {
    static uint32_t antes = micros();
    static float alturaAntes = 0;
    static float rapidez = 0;           // °/s de la punta, negativo = bajando
    static bool bajando = false;        // dentro de un golpe
    static bool listo = true;           // la bajada anterior ya terminó: se acepta otro golpe
    static float pico = 0;              // la bajada más rápida del golpe
    static uint32_t inicioBajada = 0;
    static uint32_t ultimoGolpe = 0;
    static uint32_t notaSonando = 0;    // cuándo empezó la nota (0 = ninguna)
    static uint8_t canalSonando = 0;
    static uint8_t notaQueSuena = 0;
    static uint32_t ultimoLed = 0;
    static uint32_t ultimoBoton = 0;
    static bool bootAntes = false;

    const uint32_t ahora = millis();

    leerAjustes();

    // BOOT: lo que apuntas ahora es el centro (la caja)
    if (ahora - ultimoBoton >= 25) {
        ultimoBoton = ahora;
        const bool boot = BOOTSEL;
        if (boot && !bootAntes) {
            centro = rumbo;
            destello = 0.6f;
            tamborGolpe = CAJA;
            Serial.println("Centro guardado");
        }
        bootAntes = boot;
    }

    if (imu.getSensorData() == BMI2_OK) {
        const uint32_t t = micros();
        const float dt = (t - antes) * 1e-6f;
        antes = t;

        const float gx = (imu.data.gyroX - sesgoX) * DEG_TO_RAD;
        const float gy = (imu.data.gyroY - sesgoY) * DEG_TO_RAD;
        const float gz = (imu.data.gyroZ - sesgoZ) * DEG_TO_RAD;
        actualizarOrientacion(gx, gy, gz, imu.data.accelX, imu.data.accelY, imu.data.accelZ, dt, 1.0f);
        calcularPunta();

        // Rapidez con que sube o baja la punta (suavizada un poco)
        if (dt > 0 && dt < 0.05f) {
            const float r = (altura - alturaAntes) / dt;
            rapidez += (r - rapidez) * 0.5f;
        }
        alturaAntes = altura;

        tamborListo = tamborAlQueApunta();

        if (!bajando) {
            // Rearme: la punta dejó de bajar (o ya sube) después del último golpe
            if (!listo && rapidez > -golpeGps * 0.4f) {
                listo = true;
            }
            if (listo && rapidez < -golpeGps && ahora - ultimoGolpe >= ENTRE_GOLPES_MS) {
                bajando = true;
                pico = rapidez;
                inicioBajada = ahora;
            }
        } else {
            pico = min(pico, rapidez);
            if (rapidez > pico * FRENADO) {
                // La bajada frenó: la baqueta "pegó"
                bajando = false;
                listo = false;
                ultimoGolpe = ahora;

                const float fuerza = constrain((-pico - golpeGps) / (FUERTE_GPS - golpeGps), 0.0f, 1.0f);
                const uint8_t velocidad = velocidadMin + sqrtf(fuerza) * (velocidadMax - velocidadMin);
                tamborGolpe = tamborListo;
                const Tambor &tb = TAMBORES[tamborGolpe];

                if (notaSonando) {
                    notaOff(canalSonando, notaQueSuena);
                }
                notaOn(canal, tb.nota, velocidad);
                notaSonando = ahora;
                canalSonando = canal;
                notaQueSuena = tb.nota;
                destello = 0.35f + 0.65f * fuerza;

                Serial.printf("%-8s %5.0f °/s -> vel %3u   (altura %4.0f°, lado %4.0f°)\n",
                              tb.nombre, -pico, velocidad, altura, rumboRelativo());
            } else if (ahora - inicioBajada > 400) {
                bajando = false;   // bajada larga y lenta: no era golpe
            }
        }
    }

    // Lecturas para ajustar: pon DEPURAR en true y abre el Monitor Serie
    if (DEPURAR) {
        static uint32_t ultimoDebug = 0;
        static float picoGx = 0, picoGy = 0, picoGz = 0;
        picoGx = max(picoGx, fabsf(imu.data.gyroX - sesgoX));
        picoGy = max(picoGy, fabsf(imu.data.gyroY - sesgoY));
        picoGz = max(picoGz, fabsf(imu.data.gyroZ - sesgoZ));
        if (ahora - ultimoDebug >= 50) {
            ultimoDebug = ahora;
            Serial.printf("D a %5.2f %5.2f %5.2f | g %5.0f %5.0f %5.0f | alt %4.0f lado %4.0f vel %6.0f\n",
                          imu.data.accelX, imu.data.accelY, imu.data.accelZ, picoGx, picoGy, picoGz,
                          altura, rumboRelativo(), rapidez);
            picoGx = picoGy = picoGz = 0;
        }
    }

    if (notaSonando && ahora - notaSonando >= DURACION_MS) {
        notaOff(canalSonando, notaQueSuena);
        notaSonando = 0;
    }

    if (ahora - ultimoLed >= 16) {
        ultimoLed = ahora;
        mostrarLeds();
    }
}
