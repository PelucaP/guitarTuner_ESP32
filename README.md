# Afinador Automático de Guitarra — ESP32 (Grupo 6)

**Asignatura:** Programación de Sistemas Embebidos (2-2026) — USACH  
**Integrantes:** Tomás Cárcamo · Felipe Cubillos · Diego Gómez  
**Profesor:** Carlos González · **Ayudante:** Nicole Torres

Prototipo de afinador estándar automático de guitarra (`E2 A2 D3 G3 B3 E4`, `A4 = 440 Hz`) implementado en **C con ESP-IDF / FreeRTOS SMP** sobre **ESP32-WROOM-32**.

---

## Estado actual — EV2 (16/12/2026)

| Módulo | Estado | Ubicación |
|---|---|---|
| **App integrada FreeRTOS (EV2)** | Integrada y lista para prueba en banco | [`tuner-ev2/`](tuner-ev2/) |
| Lectura de audio MAX4466 + MPM (`esp-dsp`) + OLED | Validado en hardware | [`pitch-test/`](pitch-test/) |
| Menú OLED SSD1306 (LVGL 9.2) + Pulsador (`iot_button`) | Validado en hardware | [`menu-test/`](menu-test/) |
| Actuador NEMA-17 + DRV8825 por periférico RMT | Validado en hardware | [`nema-17/`](nema-17/) |
| Pruebas unitarias iniciales (micrófono, botón, LED, FFT EV1) | Histórico de desarrollo | [`mic-test/`](mic-test/), [`button/`](button/), [`leds/`](leds/), [`Guitar/`](Guitar/) |
| Documentación, anteproyecto y esquemáticos | Referencia y evolución | [`Guitar/docs/`](Guitar/docs/), [`wiring/`](wiring/), [`datasheets/`](datasheets/) |

**Pendiente para EV Final (11/01/2027 — TRL 3):**
- Segundo sensor de contacto (disco piezoeléctrico con red de protección o INMP441) para inmunidad al ruido ambiente.
- Acople mecánico impreso en 3D con limitador de torque (O-ring) para enganche directo a la clavija.
- Bloque definitivo de protección en la entrada de 12 V (fusible 2 A, diodo Schottky SS34 y borneras).
- Calibración del estado `PROBE` en guitarra real y suite de pruebas SIL / HIL.

---

## Arquitectura de `tuner-ev2/`

### Hardware y mapa de pines (ESP32-WROOM-32)

| Periférico / Módulo | Señal | GPIO | Notas |
|---|---|---|---|
| **MAX4466** (micrófono electret) | `OUT` | **GPIO34** (`ADC1_CH6`) | Muestreo continuo DMA a `20 kHz`, calibración eFuse, notch `50/100 Hz` |
| **OLED SSD1306** (128×64) | `SDA` / `SCL` | **GPIO21** / **GPIO22** | Bus I²C0 a `400 kHz`, interfaz LVGL 9.2 |
| **DRV8825 + NEMA-17** (1/16) | `STEP` | **GPIO18** | Pulsos deterministas por periférico hardware **RMT** (rampas S-curve) |
| **DRV8825 + NEMA-17** | `DIR` | **GPIO19** | Sentido de giro (`CW` tensa / `CCW` afloja) |
| **DRV8825 + NEMA-17** | `nENBL` | **GPIO23** | Activo bajo; se apaga entre movimientos para eliminar ruido de *chopping* |
| **Pulsador táctil** | `BTN` | **GPIO4** | Activo en ALTO (`3V3 → botón → GPIO4`, pull-down `10 kΩ → GND`) |
| **Potencia motor** | `VMOT` / `GND` | Externa `12 V / 2 A` | Capacitor `100 µF` junto a `VMOT`; **GND común** con el ESP32 |

### Arquitectura de software (FreeRTOS SMP)

- **Núcleo 1 (`audio_pitch_task`, prioridad 5):** adquiere ventanas de `2048` muestras (`102,4 ms`) por ADC1 DMA, descarta muestras si `SYNC_MOTOR_MOVING_BIT` está activo, aplica filtros biquad notch (`50 Hz` + `100 Hz`, `Q = 10`) y estima la frecuencia fundamental con **McLeod Pitch Method (NSDF + interpolación parabólica)** usando `esp-dsp` (`dsps_dotprod_f32`). Publica en `q_pitch` mediante `xQueueOverwrite` (patrón *mailbox*).
- **Núcleo 0 (`motor_task`, prioridad 6):** bloquea en `q_motor_cmd`, activa `SYNC_MOTOR_MOVING_BIT`, ejecuta el desplazamiento por **RMT** (`drv8825_move`), apaga bobinas (`nENBL`), limpia `SYNC_MOTOR_MOVING_BIT` y notifica `SYNC_MOTOR_DONE_BIT`.
- **Núcleo 0 (`tuner_fsm_task`, prioridad 5):** implementa la **Máquina de Estados Finitos** (`LISTEN`, `HOLD`, `ACT`, `SETTLE`, `IN_TUNE`, `ERROR`). Consume `q_pitch` y `q_input` (eventos desacoplados del pulsador), valida estabilidad (`3` ventanas consecutivas), aplica banda muerta de `±3 cents` y límites de seguridad (`|cents| > 200` en modo `MANUAL` y tope de pasos acumulados), comanda el motor y emite telemetría estructurada por UART.
- **Núcleo 0 (`lvgl_task`, prioridad 2):** actualiza el OLED bajo mutex (`_lock_t`) con temporizador `esp_timer` de `5 ms`.

### Controles del pulsador (`GPIO4`)

- **1 click:** selecciona la siguiente cuerda objetivo (`E2 → A2 → D3 → G3 → B3 → E4`).
- **Pulsación larga (1,5 s):** alterna entre modo `AUTO` (infiere cuerda más cercana) y `MANUAL` (fija cuerda seleccionada).
- **Doble click:** alterna entre `LISTEN` (motor armado) y `HOLD` (motor pausado); en estado `ERROR` reinicia el enclavamiento de seguridad.

---

## Compilación, flasheo y monitoreo (`tuner-ev2`)

Requiere **ESP-IDF v5.3+** (probado en **ESP-IDF v6.1**).

```bash
# 1. Activar entorno ESP-IDF (ajustar ruta según instalación local)
. ~/.espressif/v6.1/esp-idf/export.sh

# 2. Entrar al proyecto integrado EV2
cd tuner-ev2

# 3. Configurar dependencias (esp-dsp, lvgl 9.2, espressif/button) y compilar
idf.py reconfigure
idf.py build

# 4. Flashear y abrir monitor UART (ajustar puerto: /dev/ttyUSB0 o /dev/ttyACM0)
idf.py -p /dev/ttyUSB0 flash monitor
```

> **Advertencia eléctrica:** ajustar `Vref ≈ 0,50 V` (`I_fase ≈ 1,0 A`) en el DRV8825 antes de conectar el NEMA-17, mantener **GND común** entre la fuente de 12 V y el ESP32, y nunca desconectar el motor con `VMOT` energizado.
