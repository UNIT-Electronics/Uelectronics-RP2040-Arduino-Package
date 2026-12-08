/*
  UNIT Electronics - Pulsar RP2350A
  Shaker digital (USB MIDI)

  Agita la tarjeta como si fuera unas maracas: cada sacudida manda una
  nota MIDI por USB. Entre más fuerte agitas, más fuerte suena
  (velocidad MIDI). Los NeoPixels destellan con cada golpe.

  La tarjeta aparece en la computadora como un instrumento MIDI llamado
  "Pulsar MIDI", sin instalar drivers. Funciona con cualquier programa
  de música (Ableton, FL Studio, Reaper, GarageBand...) o con la página
  Pulsar MIDI (ábrela en Chrome o Edge):
    https://unit-electronics-mx.github.io/pulsar-rp2350-midi/
  Desde esa página también puedes cambiar la nota, el canal, la
  sensibilidad y la velocidad sin reprogramar.

  Cómo funciona:
  - El BMI270 mide la aceleración. En reposo solo mide la gravedad (1 g).
  - Al agitar, la aceleración sube. Cuando pasa del umbral, empieza un
    golpe; medimos su pico durante PICO_MS y mandamos la nota con una
    velocidad que depende de ese pico.
  - Para no repetir la nota en la misma sacudida, esperamos a que la
    aceleración baje de REARME_G antes de aceptar otro golpe.

  ¿Qué sonido hace? La tarjeta no manda sonido: manda "toca la nota 82
  en el canal 10 con esta fuerza". El programa que la recibe decide el
  sonido. En el canal 10 (batería General MIDI) la nota 82 es "Shaker";
  prueba 70 Maracas, 69 Cabasa, 54 Pandero o 39 Aplauso. En otro canal
  la nota es musical (60 = Do central).

  Ajustes en vivo (los manda la página; también cualquier programa MIDI):
  Control Change en el canal 16
    CC 20 = nota (0..127)          CC 23 = velocidad mínima (1..127)
    CC 21 = canal (1..16)          CC 24 = velocidad máxima (1..127)
    CC 22 = umbral en décimas de g (5..40, p. ej. 12 = 1.2 g)
    CC 30 = la tarjeta contesta con sus ajustes actuales
  Los ajustes se pierden al desconectar: los valores de inicio son los
  de la sección "Ajustes" de abajo.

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
uint8_t nota = 82;           // 82 = Shaker, 70 = Maracas, 69 = Cabasa
float umbralG = 1.2f;        // aceleración extra (sobre la gravedad) que cuenta como golpe
uint8_t velocidadMin = 40;   // velocidad de un golpe suave
uint8_t velocidadMax = 127;  // velocidad de un golpe fuerte

// ---- Ajustes fijos ----
constexpr float REARME_G = 0.5f;          // hay que bajar de aquí para aceptar el siguiente golpe
constexpr float FUERTE_G = 6.0f;          // un golpe así de fuerte da la velocidad máxima
constexpr uint32_t PICO_MS = 12;          // tiempo para medir el pico de cada golpe
constexpr uint32_t ENTRE_GOLPES_MS = 70;  // tiempo mínimo entre dos golpes
constexpr uint32_t DURACION_MS = 60;      // cuánto dura la nota antes del Note Off
constexpr uint8_t BRILLO = 60;            // brillo máximo de los NeoPixels (0..255)
constexpr uint8_t CANAL_AJUSTES = 16;     // canal por el que llegan los ajustes
constexpr uint8_t EJEMPLO_ID = 1;         // 1 = Shaker, 2 = AirDrums, 3 = TiltEffects

BMI270 imu;
Adafruit_NeoPixel pixels(NUM_NEOPIXEL, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

// ---- MIDI: funciones pequeñas para mandar mensajes ----
// Un mensaje USB MIDI son 4 bytes: tipo, estado + canal, dato 1, dato 2.
void notaOn(uint8_t ch, uint8_t n, uint8_t velocidad) {
    midiEventPacket_t msg = {0x09, (uint8_t)(0x90 | (ch - 1)), n, velocidad};
    MidiUSB.sendMIDI(msg);
}

void notaOff(uint8_t ch, uint8_t n) {
    midiEventPacket_t msg = {0x08, (uint8_t)(0x80 | (ch - 1)), n, 0};
    MidiUSB.sendMIDI(msg);
}

void controlChange(uint8_t ch, uint8_t control, uint8_t valor) {
    midiEventPacket_t msg = {0x0B, (uint8_t)(0xB0 | (ch - 1)), control, valor};
    MidiUSB.sendMIDI(msg);
}

// Contesta con los ajustes actuales (así la página sabe qué tiene la tarjeta)
void enviarAjustes() {
    controlChange(CANAL_AJUSTES, 31, EJEMPLO_ID);   // así la página sabe qué ejemplo es
    controlChange(CANAL_AJUSTES, 20, nota);
    controlChange(CANAL_AJUSTES, 21, canal);
    controlChange(CANAL_AJUSTES, 22, (uint8_t)(umbralG * 10 + 0.5f));
    controlChange(CANAL_AJUSTES, 23, velocidadMin);
    controlChange(CANAL_AJUSTES, 24, velocidadMax);
}

// Lee los mensajes que llegan de la computadora y aplica los ajustes
void leerAjustes() {
    while (true) {
        midiEventPacket_t msg = MidiUSB.read();
        if (msg.header == 0) {
            break;   // no hay más mensajes
        }
        const bool esCC = (msg.byte1 & 0xF0) == 0xB0;
        const bool canalAjustes = (msg.byte1 & 0x0F) == CANAL_AJUSTES - 1;
        if (!esCC || !canalAjustes) {
            continue;
        }
        const uint8_t valor = msg.byte3;
        switch (msg.byte2) {
            case 20: nota = valor; break;
            case 21: canal = constrain(valor, 1, 16); break;
            case 22: umbralG = constrain(valor, 5, 40) / 10.0f; break;
            case 23: velocidadMin = constrain(valor, 1, 127); break;
            case 24: velocidadMax = constrain(valor, 1, 127); break;
            case 30: break;   // solo pide los ajustes
            default: continue;
        }
        enviarAjustes();
        Serial.printf("Ajustes: nota %u, canal %u, umbral %.1f g, velocidad %u..%u\n",
                      nota, canal, umbralG, velocidadMin, velocidadMax);
    }
}

// ---- IMU ----
bool iniciarImu() {
    if (imu.beginI2C(BMI2_I2C_PRIM_ADDR, Wire) != BMI2_OK &&
        imu.beginI2C(BMI2_I2C_SEC_ADDR, Wire) != BMI2_OK) {
        return false;
    }
    // Rango de ±16 g (una sacudida fuerte pasa de 4 g) y 400 lecturas por segundo
    bmi2_sens_config config;
    config.type = BMI2_ACCEL;
    imu.getConfig(&config);
    config.cfg.acc.range = BMI2_ACC_RANGE_16G;
    config.cfg.acc.odr = BMI2_ACC_ODR_400HZ;
    return imu.setConfig(config) == BMI2_OK;
}

// Aceleración extra sobre la gravedad, en g (0 si la tarjeta está quieta)
float aceleracionExtra() {
    const float ax = imu.data.accelX;
    const float ay = imu.data.accelY;
    const float az = imu.data.accelZ;
    return fabsf(sqrtf(ax * ax + ay * ay + az * az) - 1.0f);
}

// ---- NeoPixels: destello que se apaga solo ----
float destello = 0;   // 0..1

void mostrarDestello() {
    const uint8_t v = destello * BRILLO;
    for (int i = 0; i < NUM_NEOPIXEL; i++) {
        pixels.setPixelColor(i, pixels.Color(v, v * 6 / 10, v / 5));   // ámbar
    }
    pixels.show();
    destello *= 0.85f;
}

void setup() {
    Serial.begin(115200);

    pixels.begin();
    pixels.clear();
    pixels.show();

    // Nombre con el que aparece la tarjeta en la computadora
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
    Serial.println("Listo: agita la tarjeta.");
}

void loop() {
    static bool armado = true;          // listo para el siguiente golpe
    static bool midiendo = false;       // midiendo el pico de un golpe
    static float pico = 0;
    static uint32_t inicioGolpe = 0;
    static uint32_t ultimoGolpe = 0;
    static uint32_t notaSonando = 0;    // cuándo empezó la nota (0 = ninguna)
    static uint8_t canalSonando = 0;    // la nota que suena, para apagar la correcta
    static uint8_t notaQueSuena = 0;    // aunque cambien los ajustes mientras suena
    static uint32_t ultimoLed = 0;

    const uint32_t ahora = millis();

    leerAjustes();

    if (imu.getSensorData() == BMI2_OK) {
        const float extra = aceleracionExtra();

        if (midiendo) {
            // Durante PICO_MS nos quedamos con el valor más alto
            pico = max(pico, extra);
            if (ahora - inicioGolpe >= PICO_MS) {
                midiendo = false;

                // Pico -> velocidad: el umbral da velocidadMin, FUERTE_G da velocidadMax
                const float fuerza = constrain((pico - umbralG) / (FUERTE_G - umbralG), 0.0f, 1.0f);
                const uint8_t velocidad = velocidadMin + fuerza * (velocidadMax - velocidadMin);

                if (notaSonando) {
                    notaOff(canalSonando, notaQueSuena);   // cortar la anterior si seguía sonando
                }
                notaOn(canal, nota, velocidad);
                notaSonando = ahora;
                canalSonando = canal;
                notaQueSuena = nota;
                destello = 0.3f + 0.7f * fuerza;

                Serial.printf("Golpe: %.1f g -> velocidad %u\n", pico, velocidad);
            }
        } else if (armado && extra > umbralG && ahora - ultimoGolpe >= ENTRE_GOLPES_MS) {
            // Empieza un golpe
            armado = false;
            midiendo = true;
            pico = extra;
            inicioGolpe = ahora;
            ultimoGolpe = ahora;
        } else if (!armado && extra < REARME_G) {
            armado = true;
        }
    }

    // Note Off cuando la nota ya duró lo suficiente
    if (notaSonando && ahora - notaSonando >= DURACION_MS) {
        notaOff(canalSonando, notaQueSuena);
        notaSonando = 0;
    }

    // LEDs a ~60 cuadros por segundo
    if (ahora - ultimoLed >= 16) {
        ultimoLed = ahora;
        mostrarDestello();
    }
}
