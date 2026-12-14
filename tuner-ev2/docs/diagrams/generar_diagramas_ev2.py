#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Genera los 4 diagramas vectoriales actualizados para EV2 (tuner-ev2).
Hardware real: ESP32-WROOM-32 + MAX4466 + DRV8825 + NEMA-17 + SSD1306 + Pulsador.
Salida: SVG + PNG en tuner-ev2/docs/diagrams/

Uso:  python3 generar_diagramas_ev2.py
"""
import math
import os
import shutil
import subprocess

FONT = "DejaVu Sans"
TXT = "#16202A"

# Paleta coherente con el anteproyecto y de alto contraste para proyector
SENS_F, SENS_S   = "#E8F5E9", "#2E7D32"   # sensores
MCU_F, MCU_S     = "#E3F2FD", "#1565C0"   # microcontrolador
DRV_F, DRV_S     = "#F3E5F5", "#6A1B9A"   # driver
ACT_F, ACT_S     = "#FCE4EC", "#AD1457"   # actuador
UI_F, UI_S       = "#ECEFF1", "#455A64"   # interfaz usuario / display
PWR_F, PWR_S     = "#FFF3E0", "#E65100"   # potencia
IPC_F, IPC_S     = "#FFF8E1", "#EF6C00"   # colas / IPC / sincronización
ERR_F, ERR_S     = "#FFEBEE", "#C62828"   # error / seguridad
OK_F, OK_S       = "#E8F5E9", "#1B5E20"   # afinada / OK
HOLD_F, HOLD_S   = "#ECEFF1", "#546E7A"   # hold / pausa
CORE0_F, CORE0_S = "#E3F2FD", "#1565C0"   # core 0
CORE1_F, CORE1_S = "#E8F5E9", "#2E7D32"   # core 1
FUT_F, FUT_S     = "#FAFAFA", "#78909C"   # pendiente EV Final


def esc(s):
    return str(s).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


class SVG:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.parts = []

    def add(self, s):
        self.parts.append(s)

    def rect(self, x, y, w, h, fill="#fff", stroke="#888", sw=2, rx=10, dash=None):
        d = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" '
            f'fill="{fill}" stroke="{stroke}" stroke-width="{sw}"{d}/>'
        )

    def circle(self, cx, cy, r, fill="#fff", stroke="#888", sw=2, dash=None):
        d = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(
            f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="{fill}" '
            f'stroke="{stroke}" stroke-width="{sw}"{d}/>'
        )

    def text(self, x, y, s, size=15, anchor="middle", weight="normal",
             fill=TXT, italic=False):
        st = ' font-style="italic"' if italic else ""
        self.add(
            f'<text x="{x}" y="{y}" font-family="{FONT}" font-size="{size}" '
            f'font-weight="{weight}" text-anchor="{anchor}" fill="{fill}"{st}>{esc(s)}</text>'
        )

    def box(self, x, y, w, h, title=None, body=(), fill="#fff", stroke="#555",
            tsize=16, bsize=13, lh=19, rx=12, sw=2.2, dash=None, tcolor=None,
            bcolor="#37474F"):
        self.rect(x, y, w, h, fill, stroke, sw, rx, dash)
        body = list(body)
        total = (tsize + 7 if title else 0) + len(body) * lh
        cy = y + (h - total) / 2.0
        if title:
            self.text(x + w / 2, cy + tsize * 0.86, title, size=tsize,
                      weight="bold", fill=tcolor or stroke)
            cy += tsize + 7
        for i, line in enumerate(body):
            self.text(x + w / 2, cy + lh * 0.78 + i * lh, line, size=bsize, fill=bcolor)

    def tag(self, x, y, s, size=12, color="#37474F", bg="#FFFFFF", pad=6, bold=True):
        w = len(s) * size * 0.58 + 2 * pad
        h = size * 1.55
        self.add(
            f'<rect x="{x - w/2:.1f}" y="{y - h/2:.1f}" width="{w:.1f}" height="{h:.1f}" '
            f'rx="5" fill="{bg}" stroke="none" opacity="0.96"/>'
        )
        self.text(x, y + size * 0.36, s, size=size, fill=color,
                  weight="bold" if bold else "normal")

    def pill(self, x, y, w, h, s, fill, stroke, size=12):
        self.rect(x, y, w, h, fill, stroke, 1.6, h / 2)
        self.text(x + w / 2, y + h / 2 + size * 0.35, s, size=size, weight="bold", fill=stroke)

    def line(self, x1, y1, x2, y2, color="#455A64", sw=2.4, dash=None):
        d = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(
            f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" '
            f'stroke-width="{sw}"{d} stroke-linecap="round"/>'
        )

    def pline(self, pts, color="#455A64", sw=2.4, dash=None):
        d = f' stroke-dasharray="{dash}"' if dash else ""
        p = " ".join(f"{x},{y}" for x, y in pts)
        self.add(
            f'<polyline points="{p}" fill="none" stroke="{color}" '
            f'stroke-width="{sw}"{d} stroke-linejoin="round" stroke-linecap="round"/>'
        )

    def _head(self, x, y, ang, color, size):
        a1, a2 = ang + math.radians(152), ang - math.radians(152)
        p1 = (x + size * math.cos(a1), y + size * math.sin(a1))
        p2 = (x + size * math.cos(a2), y + size * math.sin(a2))
        self.add(
            f'<polygon points="{x:.1f},{y:.1f} {p1[0]:.1f},{p1[1]:.1f} '
            f'{p2[0]:.1f},{p2[1]:.1f}" fill="{color}"/>'
        )

    def arrow(self, x1, y1, x2, y2, color="#455A64", sw=2.4, dash=None, head=12):
        ang = math.atan2(y2 - y1, x2 - x1)
        bx, by = x2 - head * 0.78 * math.cos(ang), y2 - head * 0.78 * math.sin(ang)
        self.line(x1, y1, bx, by, color, sw, dash)
        self._head(x2, y2, ang, color, head)

    def bidir_arrow(self, x1, y1, x2, y2, color="#455A64", sw=2.4, head=11):
        ang = math.atan2(y2 - y1, x2 - x1)
        sx, sy = x1 + head * 0.78 * math.cos(ang), y1 + head * 0.78 * math.sin(ang)
        ex, ey = x2 - head * 0.78 * math.cos(ang), y2 - head * 0.78 * math.sin(ang)
        self.line(sx, sy, ex, ey, color, sw)
        self._head(x2, y2, ang, color, head)
        self._head(x1, y1, ang + math.pi, color, head)

    def elbow_arrow(self, pts, color="#455A64", sw=2.4, dash=None, head=12):
        pts = list(pts)
        ang = math.atan2(pts[-1][1] - pts[-2][1], pts[-1][0] - pts[-2][0])
        ex = pts[-1][0] - head * 0.75 * math.cos(ang)
        ey = pts[-1][1] - head * 0.75 * math.sin(ang)
        self.pline(pts[:-1] + [(ex, ey)], color, sw, dash)
        self._head(pts[-1][0], pts[-1][1], ang, color, head)

    def curve_arrow(self, x1, y1, cx, cy, x2, y2, color="#455A64", sw=2.4, dash=None, head=12):
        ang = math.atan2(y2 - cy, x2 - cx)
        ex, ey = x2 - head * 0.78 * math.cos(ang), y2 - head * 0.78 * math.sin(ang)
        d = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(
            f'<path d="M {x1} {y1} Q {cx:.1f} {cy:.1f} {ex:.1f} {ey:.1f}" fill="none" '
            f'stroke="{color}" stroke-width="{sw}"{d} stroke-linecap="round"/>'
        )
        self._head(x2, y2, ang, color, head)

    def junction(self, x, y, color="#455A64", r=4.5):
        self.circle(x, y, r, color, color, 1)

    def legend(self, x, y, items, size=12.5, gap=195):
        for i, (fill, stroke, label, dash) in enumerate(items):
            cx = x + i * gap
            self.rect(cx, y, 24, 16, fill, stroke, 1.8, 4, dash=dash)
            self.text(cx + 32, y + 13, label, size=size, anchor="start", fill="#37474F")

    def render(self, name, outdir):
        svg = (
            f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" height="{self.h}" '
            f'viewBox="0 0 {self.w} {self.h}">\n'
            f'<rect width="{self.w}" height="{self.h}" fill="#FFFFFF"/>\n'
            + "\n".join(self.parts)
            + "\n</svg>\n"
        )
        sp = os.path.join(outdir, name + ".svg")
        with open(sp, "w", encoding="utf-8") as f:
            f.write(svg)

        pp = os.path.join(outdir, name + ".png")
        if shutil.which("rsvg-convert"):
            subprocess.run(["rsvg-convert", "-z", "1.4", "-o", pp, sp], check=True)
        elif shutil.which("libreoffice"):
            subprocess.run([
                "libreoffice",
                "-env:UserInstallation=file:///tmp/lo_profile_diag",
                "--headless", "--convert-to", "png",
                "--outdir", outdir, sp
            ], check=True, stdout=subprocess.DEVNULL)
        print("generated:", sp, "->", pp)


# =====================================================================
# 1. ARQUITECTURA DE HARDWARE CONSOLIDADA (EV2)
# =====================================================================
def diagram_hw(outdir):
    s = SVG(1680, 960)
    s.text(44, 52, "Arquitectura de Hardware Consolidada — EV2", size=28, weight="bold",
           anchor="start", fill="#0D2E4A")
    s.text(44, 82, "Grupo 6 · ESP32-WROOM-32 + MAX4466 + DRV8825 + NEMA-17 + OLED SSD1306 + Pulsador "
           "(Entradas -> MCU -> Salidas)", size=14.5, anchor="start", fill="#546E7A")

    # Band headers
    s.pill(50, 110, 340, 30, "ENTRADAS / SENSADO", SENS_F, SENS_S, 12.5)
    s.pill(530, 110, 480, 30, "PROCESAMIENTO (MCU)", MCU_F, MCU_S, 12.5)
    s.pill(1160, 110, 470, 30, "ACTUACIÓN / SALIDAS UI", ACT_F, ACT_S, 12.5)

    # ---------------- Entradas (izquierda)
    s.box(50, 175, 340, 145, "Micrófono MAX4466 (Activo)",
          ["Electret con preamplificador (3,3 V)",
           "Salida analógica centrada en Vcc/2",
           "Muestreo DMA continuo a 20 kHz",
           "Notch digital 50 + 100 Hz (red Chile)"],
          SENS_F, SENS_S, tsize=16, bsize=13, lh=20)

    s.box(50, 365, 340, 125, "Pulsador Táctil (UI)",
          ["3V3 -> Botón -> GPIO4 + 10 kΩ a GND",
           "1 click: cicla cuerda (E2..E4)",
           "Largo: AUTO/MANUAL · 2x: ARM/HOLD"],
          UI_F, UI_S, tsize=16, bsize=13, lh=20)

    s.box(50, 535, 340, 120, "Sensor Piezo 27 mm (EV Final)",
          ["Pinza en clavijero (inmune a ruido)",
           "Red pasiva: bias 1,65 V + clamp BAT54S",
           "Pendiente de integración hacia TRL 3"],
          FUT_F, FUT_S, tsize=15, bsize=12.5, lh=19, dash="7 5", bcolor="#607D8B")

    # Fuente lógica USB
    s.box(50, 695, 340, 100, "Alimentación Lógica (USB 5 V)",
          ["Regulador interno 3,3 V del DevKit",
           "Alimenta ESP32, MAX4466, OLED y botón"],
          PWR_F, PWR_S, tsize=15, bsize=12.5, lh=19)

    # ---------------- MCU (centro)
    s.rect(530, 165, 480, 575, MCU_F, MCU_S, 3, 16)
    s.text(770, 203, "ESP32-WROOM-32 (ESP32-D0WD-V3)", size=18, weight="bold", fill=MCU_S)
    s.text(770, 226, "Xtensa LX6 Dual-Core 240 MHz · 520 KB SRAM · 4 MB Flash", size=12.5, fill="#37474F")

    s.box(560, 250, 420, 145, "Core 1 — Adquisición y DSP",
          ["ADC1_CH6 continuo con DMA (20 kHz)",
           "Calibración eFuse + biquad notch 50/100 Hz",
           "McLeod MPM (NSDF, esp-dsp LX6 asm)",
           "Ventana 2048 muestras (102,4 ms)"],
          "#FFFFFF", CORE1_S, tsize=15.5, bsize=12.5, lh=19)

    s.box(560, 420, 420, 165, "Core 0 — Control RTOS y Periféricos",
          ["FSM (LISTEN / HOLD / ACT / SETTLE / IN_TUNE / ERR)",
           "Driver DRV8825 sobre periférico RMT (hardware)",
           "Interfaz gráfica LVGL 9.2 sobre bus I²C0",
           "Eventos de pulsador (ISR) + telemetría UART0"],
          "#FFFFFF", CORE0_S, tsize=15.5, bsize=12.5, lh=19)

    s.box(560, 610, 420, 105, "Periféricos y Seguridad Eléctrica",
          ["Solo lógica 3,3 V · Sin pines de strapping",
           "nENBL (GPIO23) apaga motor durante lectura",
           "GND común en estrella con etapa de 12 V"],
          "#F8FAFC", "#455A64", tsize=14.5, bsize=12.5, lh=19, sw=1.6)

    # ---------------- Salidas (derecha)
    s.box(1160, 165, 470, 130, "Driver DRV8825 (1/16 Micropaso)",
          ["Lógica 3,3 V · VMOT 12 V · Vref ≈ 0,50 V (1,0 A/fase)",
           "STEP por RMT (rampas S-curve) · DIR · nENBL activo bajo",
           "Capacitor 100 µF junto a VMOT (F1 2 A / SS34 en EV Final)"],
          DRV_F, DRV_S, tsize=15.5, bsize=12.5, lh=19)

    s.box(1160, 345, 470, 125, "Motor Paso a Paso NEMA-17 (17HS4401S)",
          ["Bipolar 4 hilos (bobinas A/B) · 1,8°/paso · 0,43 N·m",
           "3200 micropasos/vuelta a 1/16 (0,1125°/micropaso)",
           "Acople 3D con limitador de torque (O-ring) -> EV Final"],
          ACT_F, ACT_S, tsize=15.5, bsize=12.5, lh=19)

    s.box(1160, 515, 470, 115, "Pantalla OLED SSD1306 (128×64)",
          ["Bus I²C0 a 400 kHz · Dirección 0x3C · LVGL 9.2",
           "Muestra cuerda, modo (AUT/MAN), estado FSM,",
           "frecuencia (Hz), error (cents) y acción del motor"],
          UI_F, UI_S, tsize=15.5, bsize=12.5, lh=19)

    s.box(1160, 670, 470, 115, "Fuente Externa 12 V / 2 A + Monitor UART",
          ["12 V / 2 A alimenta EXCLUSIVAMENTE al DRV8825",
           "Presupuesto motor ≈ 3,0 W (~0,26 A a 12 V; margen > 7x)",
           "UART0 (115200 bps): telemetría en tiempo real a PC"],
          PWR_F, PWR_S, tsize=15, bsize=12.5, lh=19)

    # ---------------- Flechas Entradas -> MCU
    s.arrow(390, 248, 528, 248, SENS_S, 2.6)
    s.tag(460, 228, "GPIO34 (ADC1_CH6)", 11.5, SENS_S)

    s.arrow(390, 428, 528, 428, UI_S, 2.6)
    s.tag(460, 408, "GPIO4 (ISR)", 11.5, UI_S)

    s.arrow(390, 595, 528, 595, FUT_S, 2.0, dash="6 5")
    s.tag(460, 576, "ADC1 (EV Final)", 11, FUT_S)

    s.elbow_arrow([(390, 745), (470, 745), (470, 680), (528, 680)], PWR_S, 2.4)
    s.tag(460, 725, "5 V USB", 11, PWR_S)

    # ---------------- Flechas MCU -> Salidas
    s.arrow(1010, 232, 1158, 232, DRV_S, 2.6)
    s.tag(1084, 194, "GPIO18 STEP (RMT)", 10.5, DRV_S)
    s.tag(1084, 214, "GPIO19 DIR", 10.5, DRV_S)
    s.tag(1084, 252, "GPIO23 nENBL", 10.5, DRV_S)

    s.arrow(1395, 295, 1395, 343, ACT_S, 2.6)
    s.tag(1455, 319, "Bobinas A / B", 11.5, ACT_S)

    s.arrow(1010, 565, 1158, 565, UI_S, 2.6)
    s.tag(1084, 540, "I²C0 (400 kHz)", 11, UI_S)
    s.tag(1084, 586, "GPIO21 / GPIO22", 11, UI_S)

    # Potencia 12V -> DRV8825 (por borde derecho)
    s.elbow_arrow([(1630, 720), (1662, 720), (1662, 210), (1630, 210)], PWR_S, 2.6)
    s.tag(1600, 492, "12 V VMOT", 11, PWR_S)

    # UART desde MCU hacia monitor
    s.elbow_arrow([(1010, 690), (1085, 690), (1085, 730), (1158, 730)], "#455A64", 2.2)
    s.tag(1085, 668, "UART0 (USB)", 11, "#455A64")

    # Barra inferior de nota + leyenda
    s.rect(50, 825, 1580, 52, "#F5F7FA", "#B0BEC5", 1.5, 10)
    s.text(70, 856, "Aislamiento de potencia: la ESP32-WROOM-32 NUNCA recibe 12 V ni alimenta el motor; "
           "ambas fuentes comparten exclusivamente la referencia GND.", size=13.5, anchor="start",
           weight="bold", fill="#263238")

    s.legend(50, 900, [
        (SENS_F, SENS_S, "Sensor activo", None),
        (MCU_F, MCU_S, "Microcontrolador", None),
        (DRV_F, DRV_S, "Driver motor", None),
        (ACT_F, ACT_S, "Actuador", None),
        (UI_F, UI_S, "Interfaz / OLED", None),
        (PWR_F, PWR_S, "Energía", None),
        (FUT_F, FUT_S, "Plan EV Final", "6 4"),
    ], size=12.5, gap=224)

    s.render("01_arquitectura_hardware", outdir)


# =====================================================================
# 2. ARQUITECTURA DE SOFTWARE — FreeRTOS SMP + PATRONES (EV2)
# =====================================================================
def diagram_sw(outdir):
    s = SVG(1680, 960)
    s.text(44, 52, "Arquitectura de Software — FreeRTOS SMP (tuner-ev2)", size=28, weight="bold",
           anchor="start", fill="#0D2E4A")
    s.text(44, 82, "Separación por núcleos (DSP en Core 1 · Control determinista en Core 0) · "
           "Patrones: Productor-Consumidor, FSM, Event-Driven y HAL", size=14.5, anchor="start", fill="#546E7A")

    # ---------------- Core 1 container
    s.rect(45, 125, 455, 680, "#F9FBF9", CORE1_S, 2.8, 16)
    s.pill(70, 145, 405, 34, "CORE 1 — Adquisición y DSP (Tiempo Real Suave)", CORE1_F, CORE1_S, 13)

    s.box(75, 210, 395, 130, "Periférico ADC1 + DMA (Hardware)",
          ["GPIO34 (ADC1_CH6) · fs = 20 kHz continuo",
           "Ring buffer DMA 8192 B (bloques de 512 B)",
           "Calibración de fábrica eFuse (line-fitting)"],
          "#FFFFFF", SENS_S, tsize=15, bsize=12.5, lh=19)

    s.box(75, 395, 395, 240, "audio_pitch_task  [Prio 5 · Stack 4 KB]",
          ["1. Revisa SYNC_MOTOR_MOVING_BIT",
           "   -> si activo: drena DMA y resetea filtros",
           "2. Adquiere ventana 2048 muestras (102,4 ms)",
           "3. Biquad Notch 50 Hz + 100 Hz (Q = 10)",
           "4. Remoción DC + compuerta RMS (≥ 8 mV)",
           "5. McLeod MPM (NSDF, dsps_dotprod_f32)",
           "6. Interpolación parabólica -> Hz + claridad"],
          CORE1_F, CORE1_S, tsize=15, bsize=12.5, lh=20)

    s.box(75, 675, 395, 100, "Garantía de Memoria (Power of 10)",
          ["Buffers estáticos (s_raw, s_x, s_sq, s_nsdf)",
           "Cero malloc/free en lazo de tiempo real",
           "Aritmética float32 nativa (FPU Xtensa LX6)"],
          "#F5F7FA", "#455A64", tsize=14, bsize=12, lh=18, sw=1.6)

    s.arrow(272, 340, 272, 393, SENS_S, 2.5)
    s.tag(335, 366, "DMA frames", 11, SENS_S)

    # ---------------- Centro: Primitivas IPC FreeRTOS
    s.rect(560, 125, 405, 680, "#FFFDF7", IPC_S, 2.6, 16, dash="8 5")
    s.pill(585, 145, 355, 34, "IPC FreeRTOS y Sincronización", IPC_F, IPC_S, 13)

    s.box(590, 210, 345, 105, "Cola q_pitch (prof. 1)",
          ["Patrón Mailbox: xQueueOverwrite()",
           "Payload: {hz, clarity, rms_mv, valid}",
           "Nunca bloquea al productor (Core 1)"],
          IPC_F, IPC_S, tsize=14.5, bsize=12, lh=18)

    s.box(590, 345, 345, 105, "EventGroup s_eg_sync",
          ["BIT0: SYNC_MOTOR_MOVING_BIT",
           "BIT1: SYNC_MOTOR_DONE_BIT",
           "Silencia DSP mientras gira el motor"],
          IPC_F, IPC_S, tsize=14.5, bsize=12, lh=18)

    s.box(590, 480, 345, 95, "Cola q_motor_cmd (prof. 2)",
          ["Payload: {int32_t steps}",
           "Positivo = CW (tensar) · Neg = CCW"],
          IPC_F, IPC_S, tsize=14.5, bsize=12, lh=18)

    s.box(590, 605, 345, 90, "Cola q_input (prof. 8)",
          ["Eventos desacoplados desde iot_button:",
           "NEXT_STRING · TOGGLE_MODE · TOGGLE_ARM"],
          UI_F, UI_S, tsize=14, bsize=11.8, lh=18)

    s.box(590, 718, 345, 65, "Mutex s_api_lock (_lock_t)",
          ["Exclusión mutua para llamadas LVGL"],
          "#ECEFF1", "#37474F", tsize=13.5, bsize=12, lh=18)

    # ---------------- Core 0 container
    s.rect(1025, 125, 610, 680, "#F8FBFF", CORE0_S, 2.8, 16)
    s.pill(1055, 145, 550, 34, "CORE 0 — Control Determinista, Actuación y UI", CORE0_F, CORE0_S, 13)

    s.box(1055, 205, 550, 145, "motor_task  [Prio 6 · Stack 3 KB]  (Prioridad Máxima)",
          ["Bloquea en q_motor_cmd -> activa SYNC_MOTOR_MOVING_BIT",
           "Ejecuta drv8825_move(): pulsos STEP por periférico RMT (sin CPU)",
           "Rampas smoothstep (acel/crucero/decel) a 1200 Hz (1/16)",
           "Deshabilita nENBL (GPIO23) al finalizar -> señala MOTOR_DONE"],
          DRV_F, DRV_S, tsize=14.5, bsize=12, lh=18)

    s.box(1055, 380, 550, 165, "tuner_fsm_task  [Prio 5 · Stack 4 KB]",
          ["FSM: LISTEN · HOLD · ACT · SETTLE · IN_TUNE · ERROR",
           "Filtro de estabilidad (3 ventanas consecutivas dentro de ±15c)",
           "Banda muerta ±3 cents (histéresis ±5c) · Tope >200c y 6400 pasos",
           "Calcula ráfaga proporcional acotada [16..400 micropasos]",
           "Emite telemetría estructurada por UART0 y refresca OLED"],
          CORE0_F, CORE0_S, tsize=14.5, bsize=12, lh=18)

    s.box(1055, 575, 265, 100, "iot_button (GPIO4 ISR)",
          ["Flanco por ISR + timer 5 ms",
           "Publica eventos en q_input",
           "(sin lógica pesada en callback)"],
          UI_F, UI_S, tsize=13.5, bsize=11.5, lh=17)

    s.box(1340, 575, 265, 100, "lvgl_task  [Prio 2 · 4 KB]",
          ["esp_timer tick cada 5 ms",
           "lv_timer_handler() bajo mutex",
           "Flush I²C0 a OLED SSD1306"],
          UI_F, UI_S, tsize=13.5, bsize=11.5, lh=17)

    s.box(1055, 700, 550, 78, "HAL y Drivers Desacoplados (tuner-ev2/main/)",
          ["board_pins.h · drv8825.c · stepper_motor_encoder.c · pitch_detector.c · ui.c",
           "Compilación estricta: -Wall -Wextra -Werror · Canario de stack FreeRTOS activo"],
          "#FFFFFF", "#455A64", tsize=13.5, bsize=11.8, lh=18, sw=1.6)

    # ---------------- Flechas IPC (canales separados sin cruces sobre texto)
    # audio -> q_pitch -> fsm
    s.elbow_arrow([(470, 460), (528, 460), (528, 262), (588, 262)], IPC_S, 2.5)
    s.elbow_arrow([(935, 252), (1000, 252), (1000, 405), (1053, 405)], IPC_S, 2.5)

    # EventGroup <-> audio, motor, fsm
    s.arrow(588, 398, 472, 495, ERR_S, 2.2, dash="6 4")
    s.tag(530, 418, "MOVING", 10, ERR_S)

    s.elbow_arrow([(1055, 305), (972, 305), (972, 385), (937, 385)], DRV_S, 2.2)
    s.elbow_arrow([(935, 422), (1014, 422), (1014, 442), (1053, 442)], IPC_S, 2.2)

    # fsm -> q_motor_cmd -> motor
    s.elbow_arrow([(1055, 492), (986, 492), (986, 532), (937, 532)], CORE0_S, 2.4)
    s.elbow_arrow([(935, 502), (956, 502), (956, 268), (1053, 268)], DRV_S, 2.4)

    # button -> q_input -> fsm
    s.arrow(1053, 645, 937, 645, UI_S, 2.2)
    s.elbow_arrow([(935, 620), (1012, 620), (1012, 520), (1053, 520)], UI_S, 2.2)

    # mutex -> lvgl (enrutado por el corredor limpio entre UI y HAL, sin cruzar texto)
    s.elbow_arrow([(935, 745), (998, 745), (998, 688), (1472, 688), (1472, 677)],
                  "#455A64", 2.0, dash="5 4")

    # Pie resumen
    s.rect(45, 830, 1590, 52, "#F5F7FA", "#B0BEC5", 1.5, 10)
    s.text(65, 861, "Principio de diseño: aislar el DSP (Core 1) del control de pasos (Core 0 + RMT hardware) "
           "garantiza determinismo temporal y cero pérdida de pasos.", size=13.5,
           anchor="start", weight="bold", fill="#263238")

    s.legend(45, 902, [
        (CORE1_F, CORE1_S, "Core 1 (DSP)", None),
        (CORE0_F, CORE0_S, "Core 0 (FSM)", None),
        (DRV_F, DRV_S, "Motor / RMT", None),
        (IPC_F, IPC_S, "Colas / EventGroup", None),
        (UI_F, UI_S, "Botón / LVGL", None),
    ], size=12.5, gap=250)

    s.render("02_arquitectura_software_rtos", outdir)


# =====================================================================
# 3. MÁQUINA DE ESTADOS FINITOS (FSM REAL DE tuner-ev2)
# =====================================================================
def diagram_fsm(outdir):
    s = SVG(1680, 960)
    s.text(44, 52, "Máquina de Estados Finitos (FSM) — tuner_fsm_task", size=28, weight="bold",
           anchor="start", fill="#0D2E4A")
    s.text(44, 82, "Lazo reactivo implementado en tuner-ev2/main/main.c · "
           "Banda muerta ±3 cents · Protecciones de seguridad integradas", size=14.5, anchor="start", fill="#546E7A")

    # Nodo inicial
    s.circle(95, 290, 16, "#1565C0", "#0D47A1", 2.5)
    s.text(95, 330, "Boot", size=12.5, weight="bold", fill="#1565C0")
    s.arrow(113, 290, 218, 290, "#1565C0", 2.6)

    # ---------------- Estados principales
    # LISTEN
    s.box(220, 210, 320, 160, "LISTEN (Armado)",
          ["Adquiere q_pitch (Core 1)",
           "Resuelve objetivo (AUTO / MANUAL)",
           "Calcula err = 1200·log2(f / f_obj)",
           "Valida 3 frames estables (±15c)"],
          MCU_F, MCU_S, tsize=17, bsize=13, lh=21, rx=18, sw=3)

    # ACT
    s.box(710, 210, 330, 160, "ACT (Actuación RMT)",
          ["Calcula ráfaga proporcional acotada",
           "steps ∈ [16..400] (CW+ / CCW-)",
           "Envía comando a q_motor_cmd",
           "Espera MOTOR_DONE (timeout 5 s)"],
          DRV_F, DRV_S, tsize=17, bsize=13, lh=21, rx=18, sw=3)

    # SETTLE
    s.box(1220, 210, 320, 160, "SETTLE (Asentamiento)",
          ["Actualiza accum_steps",
           "Espera 300 ms de asentamiento",
           "Descarta muestra obsoleta en q_pitch",
           "Motor ya deshabilitado (nENBL HIGH)"],
          IPC_F, IPC_S, tsize=17, bsize=13, lh=21, rx=18, sw=3)

    # IN_TUNE (abajo izquierda)
    s.box(220, 560, 320, 145, "IN_TUNE (Afinada)",
          ["|cents| ≤ 3 (banda muerta)",
           "OLED muestra 'OK! AFINADA!'",
           "Motor en reposo (nENBL HIGH)",
           "Histéresis de salida: |cents| > 5"],
          OK_F, OK_S, tsize=17, bsize=13, lh=21, rx=18, sw=3)

    # HOLD (abajo centro)
    s.box(710, 560, 330, 145, "HOLD (Pausa Segura)",
          ["Motor desarmado (no gira en sala)",
           "Continúa mostrando Hz y cents",
           "Permite elegir cuerda y modo",
           "Alterna con doble click (GPIO4)"],
          HOLD_F, HOLD_S, tsize=17, bsize=13, lh=21, rx=18, sw=3)

    # ERROR (abajo derecha)
    s.box(1220, 560, 320, 145, "ERROR (Enclavamiento)",
          ["Bloquea actuación (nENBL HIGH)",
           "Muestra causa en OLED + ESP_LOGE",
           "Causas: >200c · >6400 pasos · timeout",
           "Solo sale con reset explícito (2x click)"],
          ERR_F, ERR_S, tsize=17, bsize=13, lh=21, rx=18, sw=3)

    # ---------------- Transiciones
    # LISTEN -> ACT
    s.arrow(540, 290, 708, 290, DRV_S, 2.8)
    s.tag(624, 260, "3 frames estables", 12, DRV_S)
    s.tag(624, 280, "3 < |cents| ≤ 200", 11.5, DRV_S)

    # ACT -> SETTLE
    s.arrow(1040, 290, 1218, 290, IPC_S, 2.8)
    s.tag(1129, 270, "SYNC_MOTOR_DONE", 11.5, IPC_S)

    # SETTLE -> LISTEN (arco superior limpio)
    s.elbow_arrow([(1380, 210), (1380, 145), (380, 145), (380, 208)], MCU_S, 2.6)
    s.tag(880, 145, "tras 300 ms + descarte de muestra obsoleta -> nuevo ciclo", 12.5, MCU_S)

    # LISTEN <-> IN_TUNE
    s.arrow(320, 370, 320, 558, OK_S, 2.6)
    s.tag(235, 464, "|cents| ≤ 3", 12, OK_S)

    s.arrow(440, 560, 440, 372, MCU_S, 2.4)
    s.tag(530, 452, "|cents| > 5", 11.5, MCU_S)
    s.tag(530, 474, "o cambio cuerda", 11, MCU_S)

    # LISTEN <-> HOLD (diagonal limpia)
    s.curve_arrow(510, 370, 620, 495, 760, 558, HOLD_S, 2.5)
    s.curve_arrow(820, 560, 695, 445, 542, 345, MCU_S, 2.5)
    s.tag(675, 480, "2x click (ARM / HOLD)", 11.5, "#37474F", "#FFFFFF", pad=8)

    # ACT -> ERROR (timeout)
    s.elbow_arrow([(950, 370), (950, 465), (1280, 465), (1280, 558)], ERR_S, 2.5)
    s.tag(1115, 465, "timeout motor > 5 s", 11.5, ERR_S)

    # LISTEN -> ERROR (>200c en MANUAL o >6400 pasos)
    s.elbow_arrow([(490, 370), (490, 415), (1380, 415), (1380, 558)], ERR_S, 2.4, dash="7 5")
    s.tag(1045, 415, "|cents| > 200 (MANUAL, 3x)  o  |acc| > 6400 pasos", 11.5, ERR_S)

    # ERROR -> LISTEN (reset 2x click por abajo)
    s.elbow_arrow([(1380, 705), (1380, 765), (150, 765), (150, 330), (218, 330)], "#1565C0", 2.5)
    s.tag(790, 765, "2x click: reset manual (limpia accum_steps y error) -> LISTEN", 12.5, "#1565C0")

    # Nota inferior sobre evolución a PROBE en EV Final
    s.rect(45, 815, 1590, 66, "#F5F7FA", "#B0BEC5", 1.5, 10)
    s.text(68, 842, "Nota de diseño (EV2 -> EV Final): En EV2 el signo CW/CCW es fijo en banco; en EV Final se inserta el estado PROBE",
           size=13.5, anchor="start", weight="bold", fill="#263238")
    s.text(68, 865, "entre LISTEN y ACT para sondear 64->128->256 pasos con precarga (~40 pasos contra backlash) y medir sentido + ganancia K reales.",
           size=13, anchor="start", fill="#455A64")

    s.legend(45, 902, [
        (MCU_F, MCU_S, "Adquisición / Decisión", None),
        (DRV_F, DRV_S, "Actuación RMT", None),
        (IPC_F, IPC_S, "Espera / Filtro", None),
        (OK_F, OK_S, "Objetivo logrado", None),
        (HOLD_F, HOLD_S, "Pausa segura", None),
        (ERR_F, ERR_S, "Enclavamiento seguridad", None),
    ], size=12, gap=255)

    s.render("03_maquina_estados_fsm", outdir)


# =====================================================================
# 4. POTENCIA, PROTECCIÓN Y CABLEADO REAL (EV2)
# =====================================================================
def diagram_power_wiring(outdir):
    s = SVG(1680, 960)
    s.text(44, 52, "Esquema de Potencia, Tierras y Cableado — EV2", size=28, weight="bold",
           anchor="start", fill="#0D2E4A")
    s.text(44, 82, "Dos fuentes separadas con tierra común en estrella · "
           "Pinout sin colisiones en ESP32-WROOM-32 + DRV8825 + MAX4466 + SSD1306",
           size=14.5, anchor="start", fill="#546E7A")

    # ---------------- Bloque superior: Etapa de potencia 12 V
    s.rect(45, 118, 1590, 290, "#FFFBF5", PWR_S, 2.4, 16)
    s.pill(70, 134, 420, 30, "ETAPA DE POTENCIA — 12 V / 2 A (Aislada del MCU)", PWR_F, PWR_S, 12.5)

    s.box(75, 195, 220, 115, "Fuente 12 V / 2 A",
          ["Salida DC regulada", "Margen > 7× sobre", "consumo motor (~0,26 A)"],
          PWR_F, PWR_S, tsize=15, bsize=12, lh=18)

    s.box(365, 195, 250, 115, "Protección 12 V (EV Final)",
          ["F1: Fusible 2 A temporizado", "D1: Schottky SS34 (polaridad)", "Borneras potencia (sin protoboard)"],
          FUT_F, FUT_S, tsize=14, bsize=12, lh=18, dash="7 5", bcolor="#546E7A")

    s.box(685, 195, 210, 115, "Desacoplo VMOT",
          ["C2: 100 µF / 35 V", "Montado a < 1 cm", "de VMOT y GND pot."],
          "#FFF3E0", "#D84315", tsize=14.5, bsize=12, lh=18)

    s.box(970, 180, 305, 165, "Driver DRV8825 (Carrier)",
          ["VMOT = 12 V · Vref = 0,50 V (I = 1,0 A)",
           "M2=3V3, M0=M1=GND -> 1/16 micropaso",
           "nRESET + nSLEEP puenteados a 3V3",
           "STEP=IO18 · DIR=IO19 · nENBL=IO23"],
          DRV_F, DRV_S, tsize=15, bsize=12, lh=19)

    s.box(1355, 180, 250, 165, "NEMA-17 17HS4401S",
          ["Bobina A: A1 / A2 (1,5 Ω)",
           "Bobina B: B1 / B2 (1,5 Ω)",
           "1,7 A nom. -> limitado a 1,0 A",
           "NO desconectar con VMOT ON"],
          ACT_F, ACT_S, tsize=14.5, bsize=12, lh=19)

    # Conexiones potencia
    s.arrow(295, 238, 363, 238, "#D84315", 2.8)
    s.tag(329, 220, "+12 V", 11, "#D84315")
    s.arrow(615, 238, 683, 238, "#D84315", 2.8)
    s.arrow(895, 238, 968, 238, "#D84315", 2.8)
    s.tag(932, 220, "VMOT", 11, "#D84315")
    s.arrow(1275, 262, 1353, 262, ACT_S, 2.8)
    s.tag(1314, 240, "4 hilos", 11, ACT_S)

    # Línea de GND común en estrella
    s.pline([(185, 310), (185, 368), (1120, 368), (1120, 345)], "#263238", 3.0)
    s.line(790, 310, 790, 368, "#263238", 2.6)
    s.junction(790, 368, "#263238", 5.5)
    s.junction(1120, 368, "#263238", 6.5)
    s.tag(485, 392, "GND POTENCIA -> PUNTO ESTRELLA (retornos de 12 V y lógica se unen aquí)", 12, "#263238", "#FFFBF5", pad=10)

    # ---------------- Bloque inferior: Etapa lógica 3,3 V
    s.rect(45, 445, 1590, 360, "#F8FBFF", MCU_S, 2.4, 16)
    s.pill(70, 461, 430, 30, "ETAPA LÓGICA — 5 V USB -> 3,3 V (ESP32-WROOM-32)", MCU_F, MCU_S, 12.5)

    # Sensores / UI izquierda
    s.box(75, 515, 330, 115, "MAX4466 (Micrófono Analógico)",
          ["VCC -> 3,3 V (nunca 5 V) · GND -> GND",
           "OUT -> GPIO34 (ADC1_CH6, solo entrada)",
           "Salida en reposo ≈ 1,65 V (eFuse cali)"],
          SENS_F, SENS_S, tsize=14.5, bsize=12, lh=18)

    s.box(75, 660, 330, 115, "Pulsador Táctil (GPIO4)",
          ["3,3 V -> Pulsador -> GPIO4",
           "Resistencia pull-down 10 kΩ -> GND",
           "Reposo LOW · Presionado HIGH"],
          UI_F, UI_S, tsize=14.5, bsize=12, lh=18)

    # ESP32 centro
    s.box(555, 515, 460, 260, "ESP32-WROOM-32 DevKit",
          ["Alimentación: USB 5 V -> LDO interno 3,3 V",
           "GPIO34 (ADC1_CH6) <- MAX4466 OUT",
           "GPIO4             <- Pulsador (10 kΩ PD)",
           "GPIO21 / GPIO22   <-> SSD1306 (SDA / SCL)",
           "GPIO18 / GPIO19   -> DRV8825 (STEP / DIR)",
           "GPIO23            -> DRV8825 (nENBL)",
           "Pines evitados: GPIO0, 2, 5, 12, 15 (strapping)"],
          MCU_F, MCU_S, tsize=16, bsize=12.5, lh=22)

    # OLED + USB derecha
    s.box(1165, 515, 440, 115, "OLED SSD1306 128×64 (I²C0)",
          ["VCC -> 3,3 V · GND -> GND",
           "SDA -> GPIO21 · SCL -> GPIO22 (400 kHz)",
           "Pull-ups internos habilitados · addr 0x3C"],
          UI_F, UI_S, tsize=14.5, bsize=12, lh=18)

    s.box(1165, 660, 440, 115, "USB PC / Power Bank (5 V)",
          ["Alimentación lógica (~100 mA típicos)",
           "Consola UART0 (115200 bps): logs FSM/DSP",
           "Flasheo vía idf.py flash monitor"],
          PWR_F, PWR_S, tsize=14.5, bsize=12, lh=18)

    # Conexiones lógica
    s.arrow(405, 572, 553, 572, SENS_S, 2.5)
    s.tag(480, 553, "GPIO34", 11.5, SENS_S)

    s.arrow(405, 717, 553, 717, UI_S, 2.5)
    s.tag(480, 698, "GPIO4", 11.5, UI_S)

    s.bidir_arrow(1015, 572, 1163, 572, UI_S, 2.5)
    s.tag(1089, 552, "SDA / SCL", 11.5, UI_S)

    s.bidir_arrow(1015, 717, 1163, 717, PWR_S, 2.5)
    s.tag(1089, 697, "USB 5V / UART", 11, PWR_S)

    # Conexión lógica ESP32 -> DRV8825 + GND común estrella
    s.elbow_arrow([(740, 515), (740, 426), (1055, 426), (1055, 347)], DRV_S, 2.6)
    s.tag(898, 426, "IO18 STEP · IO19 DIR · IO23 nENBL (3,3 V)", 11.2, DRV_S, "#FFFFFF", pad=8)

    s.elbow_arrow([(880, 515), (880, 480), (1120, 480), (1120, 374)], "#263238", 2.8)
    s.tag(1120, 464, "GND común", 11.5, "#263238", "#F8FBFF", pad=6)

    # Reglas de seguridad abajo
    s.rect(45, 830, 1590, 56, "#FFEBEE", ERR_S, 1.8, 10)
    s.text(68, 864, "Reglas críticas: (1) Ajustar Vref = 0,50 V ANTES de conectar motor · "
           "(2) Unir GND de 12 V y ESP32 siempre · (3) Nunca desconectar motor energizado · (4) Nunca aplicar 12 V al ESP32.",
           size=13, anchor="start", weight="bold", fill="#B71C1C")

    s.legend(45, 904, [
        (PWR_F, PWR_S, "Alimentación", None),
        (DRV_F, DRV_S, "Driver DRV8825", None),
        (ACT_F, ACT_S, "NEMA-17", None),
        (MCU_F, MCU_S, "ESP32-WROOM-32", None),
        (SENS_F, SENS_S, "MAX4466", None),
        (UI_F, UI_S, "OLED / Botón", None),
        (FUT_F, FUT_S, "Pendiente EV Final", "6 4"),
    ], size=12, gap=224)

    s.render("04_potencia_y_cableado_ev2", outdir)


if __name__ == "__main__":
    out = os.path.dirname(os.path.abspath(__file__))
    diagram_hw(out)
    diagram_sw(out)
    diagram_fsm(out)
    diagram_power_wiring(out)
    print("All 4 EV2 diagrams generated successfully.")
