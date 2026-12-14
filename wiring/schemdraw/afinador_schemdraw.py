#!/usr/bin/env python3
"""Esquematico reproducible del afinador de guitarra (EV2) en Schemdraw (dos hojas).

    pip install schemdraw
    python3 afinador_schemdraw.py

Genera:
    01_potencia_y_motor.svg / .png   fuente 12 V, C2 100 uF, DRV8825 (1/16), NEMA-17
    02_sensores_y_ui.svg   / .png    MAX4466 (GPIO34), OLED SSD1306 (I2C), Pulsador (GPIO4)

Mismo pinout que ../afinador_wiring.yml, ../README.md y ../../tuner-ev2/main/board_pins.h.
Nota: los bloques solo llevan pines en los lados izquierdo y derecho para evitar
solapamiento de etiquetas en Schemdraw.
"""
import schemdraw
from schemdraw import elements as elm
from schemdraw.elements.intcircuits import IcPin

schemdraw.use('matplotlib')

GRIS = '#555555'


def hoja_potencia():
    d = schemdraw.Drawing()
    d.config(unit=1, fontsize=9)

    # --------------------------------------------------------- ESP32-WROOM-32
    esp = elm.Ic(theta=0, size=(3.6, 6.6), label='ESP32-WROOM-32\nDevKit (3V3)', pins=[
        IcPin(name='3V3', pin='3V3', side='L', pos=0.22),
        IcPin(name='GND', pin='GND', side='L', pos=0.38),
        IcPin(name='nENBL', pin='G23', side='R', pos=0.56),
        IcPin(name='STEP', pin='G18', side='R', pos=0.69),
        IcPin(name='DIR', pin='G19', side='R', pos=0.82),
    ])
    d += esp.at((2.8, 8.6)).anchor('center')

    d += elm.Line().at(esp.absanchors['3V3']).left().length(1.0)
    d += elm.Vdd(theta=0).label('3V3 (USB)')
    d += elm.Line().at(esp.absanchors['GND']).left().length(1.0)
    d += elm.Ground(theta=0).label('GND estrella', loc='bottom', fontsize=8)

    # -------------------------------------------------------------- DRV8825
    drv = elm.Ic(theta=0, size=(4.2, 6.6), label='DRV8825\n(1/16)', pins=[
        IcPin(name='VMOT', pin='9', side='L', pos=0.14),
        IcPin(name='GND', pin='10', side='L', pos=0.26),
        IcPin(name='nENBL', pin='1', side='L', pos=0.56),
        IcPin(name='STEP', pin='7', side='L', pos=0.69),
        IcPin(name='DIR', pin='8', side='L', pos=0.82),
        IcPin(name='A1', pin='13', side='R', pos=0.28),
        IcPin(name='A2', pin='14', side='R', pos=0.40),
        IcPin(name='B1', pin='12', side='R', pos=0.62),
        IcPin(name='B2', pin='11', side='R', pos=0.74),
    ])
    d += drv.at((10.4, 8.6)).anchor('center')

    # Control ESP32 -> DRV8825 (misma altura: trazos horizontales rectos)
    for net, lbl in (('nENBL', 'nENBL (G23)'), ('STEP', 'STEP RMT (G18)'), ('DIR', 'DIR (G19)')):
        p1, p2 = esp.absanchors[net], drv.absanchors[net]
        d += elm.Line().at(p1).to(p2)
        d += elm.Label().at(((p1[0] + p2[0]) / 2, p1[1] + 0.16)).label(lbl, fontsize=8)

    # Potencia del driver por etiqueta de red
    for pin, txt in (('VMOT', 'VMOT (12 V)'), ('GND', 'GND estrella')):
        p = drv.absanchors[pin]
        d += elm.Line().at(p).left().length(1.1)
        d += elm.Label().at((p[0] - 1.1, p[1] + 0.16)).label(txt, fontsize=8)

    # ---------------------------------------------------------------- motor
    motor = elm.Ic(theta=0, size=(3.1, 6.6), label='NEMA-17\n17HS4401S', pins=[
        IcPin(name='A+', pin='negro', side='L', pos=0.28),
        IcPin(name='A-', pin='verde', side='L', pos=0.40),
        IcPin(name='B+', pin='rojo', side='L', pos=0.62),
        IcPin(name='B-', pin='azul', side='L', pos=0.74),
    ])
    d += motor.at((17.0, 8.6)).anchor('center')
    for a, b in (('A1', 'A+'), ('A2', 'A-'), ('B1', 'B+'), ('B2', 'B-')):
        d += elm.Line().at(drv.absanchors[a]).to(motor.absanchors[b])

    # ------------------------------------------- configuracion de micropaso
    cfg = elm.Ic(theta=0, size=(3.4, 2.8), label='DRV8825\npines 2-6', pins=[
        IcPin(name='M0', pin='2', side='L', pos=0.12),
        IcPin(name='M1', pin='3', side='L', pos=0.28),
        IcPin(name='M2', pin='4', side='L', pos=0.52),
        IcPin(name='RESET', pin='5', side='L', pos=0.70),
        IcPin(name='SLEEP', pin='6', side='L', pos=0.88),
    ])
    d += cfg.at((3.4, 2.5)).anchor('center')
    for pin in ('M0', 'M1'):
        d += elm.Line().at(cfg.absanchors[pin]).left().length(0.7)
        d += elm.Dot()
    d += elm.Line().at((1.6, cfg.absanchors['M0'][1])).to((1.6, cfg.absanchors['M1'][1]))
    d += elm.Line().at((1.6, cfg.absanchors['M1'][1])).down().length(0.5)
    d += elm.Ground(theta=0).label('GND', loc='bottom', fontsize=8)

    for pin in ('M2', 'RESET', 'SLEEP'):
        d += elm.Line().at(cfg.absanchors[pin]).left().length(0.7)
        d += elm.Dot()
    d += elm.Line().at((1.6, cfg.absanchors['M2'][1])).to((1.6, cfg.absanchors['SLEEP'][1]))
    d += elm.Line().at((1.6, cfg.absanchors['M2'][1])).up().length(0.5)
    d += elm.Vdd(theta=0).label('3V3', fontsize=8)
    d += elm.Label().at((1.0, 0.85)).label('1/16 micropaso (3200 pasos/vuelta)', fontsize=8, color=GRIS)

    # ------------------------------------------------- cadena de potencia 12V
    y_rail, y_gnd = 3.0, 1.1
    src = d.add(elm.SourceV().at((7.6, y_gnd)).up().length(y_rail - y_gnd)
                .label('12 V\n2 A', loc='bottom', fontsize=8))
    f1 = d.add(elm.Fuse().at(src.end).right().length(1.6)
               .label('F1 2 A T\n(EV Final)', loc='top', fontsize=7.5))
    d1 = d.add(elm.Diode().at(f1.end).right().length(1.5)
               .label('D1 SS34\n(EV Final)', loc='top', fontsize=7.5))
    d += elm.Line().at(d1.end).right().length(1.3)
    nodo = d.here

    # Capacitor activo en EV2 (< 1 cm de VMOT)
    xc = nodo[0] + 0.7
    d += elm.Line().at((nodo[0], y_rail)).right().to((xc, y_rail))
    d += elm.Dot().at((xc, y_rail))
    d += elm.Line().at((xc, y_rail)).down().length(0.3)
    d += elm.Capacitor(polar=True).down().length(0.8).label('C2 100u/35V\n(activo EV2)', loc='right', fontsize=7.5)
    d += elm.Line().down().length(0.4).to((xc, y_gnd))

    d += elm.Line().at((7.6, y_gnd)).right().to((xc + 0.8, y_gnd))
    d += elm.Dot().at(nodo)
    d += elm.Vdd(theta=0).at(nodo).label('VMOT (12 V)', loc='top', fontsize=8)
    d += elm.Ground(theta=0).at((xc + 0.8, y_gnd)).label('GND estrella', loc='bottom', fontsize=8)

    d += elm.Label().at((0.2, 12.6)).label('Hoja 1 (EV2) - Potencia 12 V, DRV8825 y NEMA-17', fontsize=12)
    d += elm.Label().at((0.2, 12.15)).label(
        'Vref = 0.50 V (1.0 A/fase) - ajustar antes de conectar motor - GND comun en estrella',
        fontsize=8, color=GRIS)
    d.save('01_potencia_y_motor.svg')
    d.save('01_potencia_y_motor.png', dpi=200)


def hoja_sensores():
    d = schemdraw.Drawing()
    d.config(unit=1, fontsize=9)

    # ------------------------------------------------------------ MAX4466
    mic = elm.Ic(theta=0, size=(3.6, 3.6), label='MAX4466\nElectret Mic', pins=[
        IcPin(name='VCC', pin='1', side='L', pos=0.20),
        IcPin(name='GND', pin='2', side='L', pos=0.50),
        IcPin(name='OUT', pin='3', side='R', pos=0.50),
    ])
    d += mic.at((3.8, 7.6)).anchor('center')

    d += elm.Line().at(mic.absanchors['VCC']).left().length(0.9)
    d += elm.Vdd(theta=0).label('3V3 (no 5V)', fontsize=8)
    d += elm.Line().at(mic.absanchors['GND']).left().length(0.9)
    d += elm.Ground(theta=0).label('GND', loc='bottom', fontsize=8)

    p_out = mic.absanchors['OUT']
    d += elm.Line().at(p_out).right().length(1.8)
    d += elm.Label().at((p_out[0] + 1.9, p_out[1] + 0.22)).label('GPIO34 (ADC1_CH6)', fontsize=9)
    d += elm.Label().at((p_out[0] + 1.9, p_out[1] - 0.22)).label(
        '20 kHz DMA · Notch 50/100 Hz', fontsize=7.5, color=GRIS)

    # ------------------------------------------------------- OLED SSD1306
    oled = elm.Ic(theta=0, size=(3.8, 4.2), label='OLED SSD1306\n128x64 (0x3C)', pins=[
        IcPin(name='VCC', pin='1', side='L', pos=0.15),
        IcPin(name='GND', pin='2', side='L', pos=0.38),
        IcPin(name='SCL', pin='3', side='L', pos=0.62),
        IcPin(name='SDA', pin='4', side='L', pos=0.85),
    ])
    d += oled.at((14.2, 7.6)).anchor('center')

    for pin, txt in (('VCC', '3V3'), ('GND', 'GND'),
                     ('SCL', 'I2C0_SCL GPIO22 (400 kHz)'),
                     ('SDA', 'I2C0_SDA GPIO21 (400 kHz)')):
        p = oled.absanchors[pin]
        d += elm.Line().at(p).left().length(1.4)
        d += elm.Label().at((p[0] - 1.4, p[1] + 0.15)).label(txt, fontsize=8)

    # ------------------------------------------------ Pulsador tactil (GPIO4)
    # 3V3 -> boton -> nodo GPIO4 -> R1 10k -> GND (activo en ALTO)
    xb = 2.6
    yb = 3.2
    d += elm.Vdd(theta=0).at((xb, yb + 0.8)).label('3V3', fontsize=8)
    d += elm.Line().at((xb, yb + 0.8)).down().to((xb, yb))
    btn = d.add(elm.Button().at((xb, yb)).right().length(1.8).label('BTN1\n6x6 mm', loc='top', fontsize=8))
    nbtn = btn.end
    d += elm.Dot().at(nbtn)

    # Pull-down 10k a GND
    d += elm.Line().at(nbtn).down().length(0.3)
    d += elm.Resistor().down().length(1.4).label('R1\n10 k', loc='right', fontsize=8)
    d += elm.Ground(theta=0).label('GND', loc='bottom', fontsize=8)

    # Salida hacia GPIO4
    d += elm.Line().at(nbtn).right().length(2.0)
    d += elm.Label().at((nbtn[0] + 2.1, nbtn[1] + 0.22)).label('GPIO4 (BTN)', fontsize=9)
    d += elm.Label().at((nbtn[0] + 2.1, nbtn[1] - 0.22)).label(
        '1x cuerda · largo AUT/MAN · 2x ARM/HOLD', fontsize=7.5, color=GRIS)

    # ---------------------------------------------- Nota 2do sensor EV Final
    d += elm.Label().at((10.5, 3.6)).label(
        'Plan EV Final (TRL 3): 2do sensor de contacto', fontsize=9)
    d += elm.Label().at((10.5, 3.1)).label(
        'Disco piezo 27 mm + bias 1.65 V (1 M) + clamp BAT54S -> ADC1',
        fontsize=8, color=GRIS)
    d += elm.Label().at((10.5, 2.65)).label(
        'Acople 3D con limitador de torque (O-ring) en clavija',
        fontsize=8, color=GRIS)

    d += elm.Label().at((0.2, 10.6)).label('Hoja 2 (EV2) - Sensor MAX4466, OLED SSD1306 y Pulsador UI',
                                          fontsize=12)
    d += elm.Label().at((0.2, 10.15)).label(
        'Hardware consolidado en tuner-ev2/main/board_pins.h (ESP32-WROOM-32)',
        fontsize=8, color=GRIS)
    d.save('02_sensores_y_ui.svg')
    d.save('02_sensores_y_ui.png', dpi=200)


if __name__ == '__main__':
    hoja_potencia()
    hoja_sensores()
    print('Listo: 01_potencia_y_motor.svg/.png  y  02_sensores_y_ui.svg/.png')
