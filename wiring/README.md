# Cableado y Esquemáticos Reproducibles — Afinador de Guitarra EV2 (Grupo 6)

Documentación *Hardware-as-Code* consolidada para **ESP32-WROOM-32 + MAX4466 + DRV8825 + NEMA-17 17HS4401S + OLED SSD1306 + Pulsador**, sincronizada 1:1 con [`tuner-ev2/main/board_pins.h`](../tuner-ev2/main/board_pins.h).

```bash
# Regenerar diagrama de arnés/cableado y BOM automática (WireViz + Graphviz)
wireviz afinador_wiring.yml

# Regenerar esquemáticos eléctricos de dos hojas (Schemdraw)
cd schemdraw && python3 afinador_schemdraw.py
```

Archivos fuente:
- [`afinador_wiring.yml`](afinador_wiring.yml) — definición YAML (WireViz, colores IEC 60757) → genera `.svg`, `.png`, `.html` y `.bom.tsv`.
- [`schemdraw/afinador_schemdraw.py`](schemdraw/afinador_schemdraw.py) — esquemático eléctrico programático (2 hojas) → genera `01_potencia_y_motor.*` y `02_sensores_y_ui.*`.

---

## 1. Mapa de pines definitivo (`ESP32-WROOM-32`)

| Función | Módulo | GPIO | Notas |
|---|---|---|---|
| Audio analógico | **MAX4466 `OUT`** | **GPIO34** (`ADC1_CH6`) | Pin solo entrada, sin conflicto con radio ni *strapping*; DMA continuo a `20 kHz` + calibración eFuse |
| Pulsador UI | **BTN1 (`6×6 mm`)** | **GPIO4** | `3V3 → botón → GPIO4` con pull-down `10 kΩ → GND` (activo en ALTO) |
| Bus I²C0 SDA | **OLED SSD1306** | **GPIO21** | `400 kHz`, pull-ups internos habilitados, dirección `0x3C` |
| Bus I²C0 SCL | **OLED SSD1306** | **GPIO22** | `400 kHz`, interfaz LVGL 9.2 |
| Pulsos de paso | **DRV8825 `STEP`** | **GPIO18** | Generado por hardware con periférico **RMT** (rampas *smoothstep*) |
| Sentido de giro | **DRV8825 `DIR`** | **GPIO19** | `CW` tensa (`+steps`) / `CCW` afloja (`-steps`) |
| Habilitación bobinas | **DRV8825 `nENBL`** | **GPIO23** | Activo bajo; firmware lo mantiene en ALTO entre movimientos para eliminar ruido de *chopping* |
| Alimentación lógica | **3V3 / GND** | `3V3` / `GND` | Alimenta MAX4466, OLED, pulsador y referencias lógicas (`M2`, `nRESET`, `nSLEEP`) |
| Tierra estrella | **GND común** | `GND` | Puente directo al pin `GND potencia` (pin 10) del DRV8825 |

**Pines evitados en ESP32-WROOM-32:** `GPIO0, 2, 5, 12, 15` (*strapping*), `GPIO6–11` (Flash SPI interna), `GPIO1/3` (UART0 consola/flasheo).

---

## 2. Alimentación, protecciones y punto estrella de GND

Dos fuentes separadas, **tierra común en un solo punto (estrella)**:

```text
12 V / 2 A ──[F1 2A T (EV Final)]──[D1 SS34 (EV Final)]──┬── VMOT (DRV8825 pin 9)
                                                         └── C2 100 µF / 35 V (activo EV2) ── GND pot.
GND 12 V ─────────────────────────────────────────────────── GND potencia (DRV8825 pin 10)
GND ESP32 ────────────────────────────────────────────────── mismo nodo de GND potencia
```

| Ref | Valor | Estado EV2 | Función |
|---|---|---|---|
| **C2** | `100 µF / 35 V` electrolítico (< 1 cm de `VMOT`) | **Activo en EV2** | Absorbe picos LC inductivos en la línea de 12 V (exigido por Pololu #2133: ≥ 47 µF) |
| **F1** | Fusible `2 A` temporizado | *Faltante (EV Final)* | Protección de sobrecorriente en bobina/cable |
| **D1** | Diodo Schottky `SS34` (`3 A / 40 V`) | *Faltante (EV Final)* | Protección de polaridad inversa (caída ≈ 0,35 V) |
| **Borneras** | Borneras de potencia 2 y 4 pines | *Faltante (EV Final)* | Sacar corriente de motor de los contactos de protoboard |

**Presupuesto energético:** con `I_fase = 1,0 A` y `1,5 Ω/bobina`, potencia motor = `2 × 1,0² × 1,5 = 3,0 W` → `~0,26 A` a 12 V (margen > 7× sobre fuente de 2 A). Lógica USB 5 V (ESP32 + MAX4466 + OLED): `~100 mA`.

---

## 3. Configuración del DRV8825 y NEMA-17 (`17HS4401S`)

- **Micropaso `1/16`** (`3200 micropasos/vuelta`, `0,1125°/micropaso`): **`M2 → 3V3`**, **`M0` y `M1 → GND`**.
- **Control:** `nRESET` y `nSLEEP` puenteados a `3V3`; `nENBL` controlado por `GPIO23` (apagado en reposo).
- **Límite de corriente (`Rsense = 0,100 Ω`):** `I_fase = Vref × 2` ⇒ ajustar **`Vref = 0,50 V`** (`1,0 A/fase`, `≈ 0,25 N·m`, sin sobrecalentar y suficiente para clavijas < 0,2 N·m) **antes de conectar el motor**.
- **Pares de bobinas:** Bobina A = Negro (`A1`, pin 13) / Verde (`A2`, pin 14); Bobina B = Rojo (`B1`, pin 12) / Azul (`B2`, pin 11).

---

## 4. Puesta en marcha segura (orden obligatorio)

1. **Sin 12 V ni motor:** energizar ESP32 por USB, verificar `3,3 V` en riel lógico y continuidad de GND.
2. **Driver sin motor:** aplicar `12 V` a `VMOT` (con `C2 100 µF` instalado) y medir **`Vref = 0,50 V`** en el potenciómetro.
3. **Apagar 12 V**, conectar las dos bobinas del NEMA-17 y verificar el puente de **GND común**.
4. Energizar, flashear `tuner-ev2/` y probar controles del botón (`1×` cuerda, `largo` AUTO/MANUAL, `2×` ARM/HOLD).

> **Nunca:** conectar 12 V a los pines del ESP32 · desconectar el motor con `VMOT` energizado · invertir polaridad · energizar el MAX4466 con 5 V (excede rango de ADC del ESP32).

---

## 5. Trazabilidad de cambios (evolución hacia EV2)

| Elemento | Diseño anterior (`wiring` v1 / Anteproyecto v2) | Diseño real consolidado (**EV2 — `tuner-ev2`**) | Motivo del cambio |
|---|---|---|---|
| **MCU** | ESP32-S3 (FeatherS3 / DevKitC-1) | **ESP32-WROOM-32** (`ESP32-D0WD-V3`) | Placa físicamente disponible; 240 MHz dual-core + `esp-dsp` LX6 asm cubren holgadamente MPM sin PSRAM |
| **Sensor principal** | Piezo 27 mm + INMP441 I²S | **MAX4466** (`GPIO34`, ADC1 DMA 20 kHz + notch 50/100 Hz) | Disponibilidad inmediata en banco; piezo queda planificado como 2º sensor en EV Final |
| **Periférico STEP** | MCPWM (`GPIO9`) | **RMT hardware (`GPIO18`)** | Control exacto de conteo de pasos y rampas *smoothstep* sin CPU en ESP32 clásico |
| **Interfaz usuario** | 6 pulsadores + LED | **OLED SSD1306 (I²C `GPIO21/22`) + 1 pulsador (`GPIO4`)** | Menor cableado, feedback rico en vivo (cuerda, Hz, cents, estado FSM) y seguro `2× click` ARM/HOLD |
| **Driver** | A4988 → DRV8825 | **DRV8825 (`1/16`, `nENBL` en `GPIO23`)** | Mantiene 1/16 micropaso y apaga bobinas entre movimientos para evitar ruido de *chopping* |

---

## 6. Referencias técnicas

1. Espressif — *ESP32 Series Datasheet* & *ESP32-WROOM-32E Datasheet*.
2. Maxim Integrated / Analog Devices — *MAX4465–MAX4469 Low-Power Mic Preamp Datasheet* (en `datasheets/MAX4465-MAX4469.pdf`).
3. Texas Instruments / Pololu (#2133) — *DRV8825 Stepper Motor Driver Carrier* (`I = Vref × 2`, `C ≥ 47 µF` en `VMOT`).
4. Handson Technology — *17HS4401S NEMA-17 Specifications* (`1,7 A`, `1,5 Ω`, `2,8 mH`, `43 N·cm`).
5. Solomon Systech — *SSD1306 128×64 Dot Matrix OLED Controller Datasheet* (I²C `0x3C`, `400 kHz`).
