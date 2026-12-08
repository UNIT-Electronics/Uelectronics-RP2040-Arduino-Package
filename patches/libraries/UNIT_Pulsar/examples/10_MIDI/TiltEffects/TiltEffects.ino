/*
  UNIT Electronics - Pulsar RP2350A
  Efectos con inclinación (USB MIDI)

  La tarjeta se vuelve una perilla que mueves en el aire:

    BOOT                       -> empieza / para una melodía en bucle
    inclínala hacia adelante   -> el filtro se cierra (sonido opaco)
    inclínala a la derecha     -> efecto wah
    inclínala a la izquierda   -> baja el volumen
    plana                      -> sonido normal

  Cada movimiento manda un mensaje MIDI "Control Change": no es
  sonido, es la posición de una perilla (0..127). La página Pulsar
  MIDI toca la melodía con un sintetizador y le aplica esas perillas:
    https://unit-electronics-mx.github.io/pulsar-rp2350-midi/
  En un programa de música (Ableton, FL Studio, Reaper...) usa
  "MIDI Learn" para conectar cada perilla a lo que quieras.

  Perillas que manda (canal 1):
    CC 74 = filtro (brillo)   CC 1 = wah   CC 7 = volumen

  Los NeoPixels muestran cada perilla: azul = filtro, morado = wah,
  verde = volumen. Si el lado o la punta salen al revés en tu forma
  de tomarla, cambia INVERTIR_LADOS o INVERTIR_PUNTA.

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

// ---- Ajustes ----
constexpr uint8_t CANAL = 1;              // canal de la melodía y las perillas
constexpr float ZONA_MUERTA = 8;          // grados que se ignoran cerca de plana
constexpr float INCLINACION_MAX = 55;     // a estos grados la perilla llega al tope
constexpr bool INVERTIR_LADOS = false;    // true si izquierda y derecha salen al revés
constexpr bool INVERTIR_PUNTA = false;    // true si adelante y atrás salen al revés
constexpr uint16_t BPM = 120;             // tempo de la melodía
constexpr uint8_t VOLUMEN_MIN = 15;       // volumen con la tarjeta muy inclinada a la izquierda
constexpr uint8_t FILTRO_MIN = 10;        // filtro con la tarjeta muy inclinada hacia adelante
constexpr uint8_t BRILLO = 50;            // brillo máximo de los NeoPixels (0..255)
constexpr uint8_t CANAL_AJUSTES = 16;     // la página pregunta qué ejemplo es por aquí
constexpr uint8_t EJEMPLO_ID = 3;         // 1 = Shaker, 2 = AirDrums, 3 = este

// Melodía en bucle: arpegio de La menor, Fa, Do y Sol (notas MIDI, 60 = Do central)
const uint8_t MELODIA[] = {
    57, 60, 64, 69,  57, 60, 64, 69,
    53, 57, 60, 65,  53, 57, 60, 65,
    48, 52, 55, 60,  48, 52, 55, 60,
    55, 59, 62, 67,  55, 59, 62, 67,
};
constexpr uint8_t VELOCIDAD_NOTA = 100;

BMI270 imu;
Adafruit_NeoPixel pixels(NUM_NEOPIXEL, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

// ---- MIDI ----
void notaOn(uint8_t n, uint8_t velocidad) {
    midiEventPacket_t msg = {0x09, (uint8_t)(0x90 | (CANAL - 1)), n, velocidad};
    MidiUSB.sendMIDI(msg);
}

void notaOff(uint8_t n) {
    midiEventPacket_t msg = {0x08, (uint8_t)(0x80 | (CANAL - 1)), n, 0};
    MidiUSB.sendMIDI(msg);
}

void controlChange(uint8_t ch, uint8_t control, uint8_t valor) {
    midiEventPacket_t msg = {0x0B, (uint8_t)(0xB0 | (ch - 1)), control, valor};
    MidiUSB.sendMIDI(msg);
}

// Lee lo que manda la computadora: solo contestamos "qué ejemplo eres"
void leerMensajes() {
    while (true) {
        midiEventPacket_t msg = MidiUSB.read();
        if (msg.header == 0) {
            break;
        }
        const bool esCC = (msg.byte1 & 0xF0) == 0xB0;
        const bool canalAjustes = (msg.byte1 & 0x0F) == CANAL_AJUSTES - 1;
        if (esCC && canalAjustes && msg.byte2 == 30) {
            controlChange(CANAL_AJUSTES, 31, EJEMPLO_ID);
        }
    }
}

// ---- IMU ----
bool iniciarImu() {
    if (imu.beginI2C(BMI2_I2C_PRIM_ADDR, Wire) != BMI2_OK &&
        imu.beginI2C(BMI2_I2C_SEC_ADDR, Wire) != BMI2_OK) {
        return false;
    }
    bmi2_sens_config config;
    config.type = BMI2_ACCEL;
    imu.getConfig(&config);
    config.cfg.acc.range = BMI2_ACC_RANGE_2G;    // solo inclinación: el rango fino basta
    config.cfg.acc.odr = BMI2_ACC_ODR_100HZ;
    return imu.setConfig(config) == BMI2_OK;
}

// Grados -> 0..1, con zona muerta cerca de plana
float cuanto(float grados) {
    return constrain((grados - ZONA_MUERTA) / (INCLINACION_MAX - ZONA_MUERTA), 0.0f, 1.0f);
}

// ---- Perillas ----
struct Perilla {
    uint8_t cc;
    uint8_t valor;
    uint8_t enviado;   // último valor mandado (255 = nunca)

    void enviarSiCambio() {
        if (valor != enviado) {
            controlChange(CANAL, cc, valor);
            enviado = valor;
        }
    }
};

Perilla filtro = {74, 127, 255};
Perilla wah = {1, 0, 255};
Perilla volumen = {7, 127, 255};

// ---- Melodía ----
bool tocando = false;
uint8_t paso = 0;
int notaQueSuena = -1;
uint32_t siguientePaso = 0;

void pararMelodia() {
    if (notaQueSuena >= 0) {
        notaOff(notaQueSuena);
        notaQueSuena = -1;
    }
    tocando = false;
}

void avanzarMelodia(uint32_t ahora) {
    if (!tocando || (int32_t)(ahora - siguientePaso) < 0) {
        return;
    }
    if (notaQueSuena >= 0) {
        notaOff(notaQueSuena);
    }
    notaQueSuena = MELODIA[paso];
    notaOn(notaQueSuena, VELOCIDAD_NOTA);
    paso = (paso + 1) % sizeof(MELODIA);
    siguientePaso += 60000UL / BPM / 2;   // corcheas
}

// ---- NeoPixels: una perilla por LED ----
float pulso = 0;   // destello corto en cada nota

void mostrarLeds() {
    const float f = (127 - filtro.valor) / 127.0f;   // más luz = más cerrado
    const float w = wah.valor / 127.0f;
    const float v = volumen.valor / 127.0f;
    const uint8_t base = tocando ? 4 + pulso * 10 : 0;
    pixels.setPixelColor(0, pixels.Color(base, base, base + f * BRILLO));
    pixels.setPixelColor(1, pixels.Color(base + w * BRILLO * 0.7f, base, base + w * BRILLO));
    pixels.setPixelColor(2, pixels.Color(base, base + v * BRILLO * 0.6f, base));
    pixels.show();
    pulso *= 0.8f;
}

void setup() {
    Serial.begin(115200);

    pixels.begin();
    pixels.clear();
    pixels.show();

    MidiUSB.setName("Pulsar MIDI");
    MidiUSB.begin();

    Wire.setSDA(PIN_IMU_SDA);
    Wire.setSCL(PIN_IMU_SCL);
    Wire.setClock(400000);
    Wire.begin();

    while (!iniciarImu()) {
        Serial.println("BMI270 no encontrado, reintentando...");
        pixels.setPixelColor(1, (millis() / 250) % 2 ? pixels.Color(BRILLO, 0, 0) : 0);
        pixels.show();
        delay(1000);
    }
    Serial.println("Listo: pulsa BOOT para la melodía e inclina la tarjeta.");
}

void loop() {
    static float gx = 0, gy = 0, gz = 1;   // gravedad filtrada
    static bool bootAntes = false;
    static uint32_t ultimoBoton = 0;
    static uint32_t ultimoCC = 0;
    static uint32_t ultimoLed = 0;
    static uint8_t pasoAntes = 0;

    const uint32_t ahora = millis();

    leerMensajes();

    // Botón BOOT: cada pulsación empieza o para la melodía
    if (ahora - ultimoBoton >= 20) {
        ultimoBoton = ahora;
        const bool boot = BOOTSEL;
        if (boot && !bootAntes) {
            if (tocando) {
                pararMelodia();
                Serial.println("Melodía: alto");
            } else {
                tocando = true;
                paso = 0;
                siguientePaso = ahora;
                Serial.println("Melodía: tocando");
            }
        }
        bootAntes = boot;
    }

    avanzarMelodia(ahora);
    if (paso != pasoAntes) {
        pasoAntes = paso;
        pulso = 1;
    }

    if (imu.getSensorData() == BMI2_OK) {
        gx += (imu.data.accelX - gx) * 0.15f;
        gy += (imu.data.accelY - gy) * 0.15f;
        gz += (imu.data.accelZ - gz) * 0.15f;
    }

    // Inclinación -> perillas, unas 50 veces por segundo
    if (ahora - ultimoCC >= 20) {
        ultimoCC = ahora;
        const float lado = atan2f(gy, gz) * 180.0f / PI * (INVERTIR_LADOS ? -1 : 1);
        const float punta = atan2f(-gx, sqrtf(gy * gy + gz * gz)) * 180.0f / PI * (INVERTIR_PUNTA ? -1 : 1);

        filtro.valor = 127 - cuanto(-punta) * (127 - FILTRO_MIN);   // adelante cierra el filtro
        wah.valor = cuanto(lado) * 127;                            // derecha = wah
        volumen.valor = 127 - cuanto(-lado) * (127 - VOLUMEN_MIN); // izquierda baja el volumen

        filtro.enviarSiCambio();
        wah.enviarSiCambio();
        volumen.enviarSiCambio();
    }

    if (ahora - ultimoLed >= 16) {
        ultimoLed = ahora;
        mostrarLeds();
    }
}
