# EV2 — RÚBRICA

## Programación de Sistemas Embebidos

Instrumento para evaluar la presentación oral de EV2. Evalúa dos bloques: contenido por sección del enunciado y aspectos actitudinales de la exposición. Es un instrumento único; el profesor lo aplica en vivo y lo pondera.

# Niveles de desempeño

| Nivel | Puntaje | Significado |
| :---: | :---: | ----- |
| Destacado | 3 | Cumple el ámbito de forma completa, con evidencia sólida y sin errores relevantes. |
| Competente | 2 | Cumple el ámbito con vacíos menores u omisiones que no afectan el resultado global. |
| Básico | 1 | Cumple parcialmente; hay evidencia pero insuficiente o con errores relevantes. |
| Insuficiente | 0 | No hay evidencia, o es incorrecta. También ante plagio. |

Reglas de asignación

- Desempate: cuando la evidencia cruza dos niveles, se asigna el menor.  
- Insuficiente (0) también cuando no hay evidencia del ámbito.  
- Ámbitos críticos: un Insuficiente en un ámbito crítico topa la nota de la presentación en 3,9, sea cual sea el total.  
- Críticos: Elección de la plataforma y Desarrollo y demo funcional.

Nota de la presentación

```
P = Σ (peso_i × nivel_i)          (pesos suman 1 · P entre 0 y 3)
Nota presentación = 1,0 + 6,0 × (P / 3)
```

El componente "Presentación oral" que entra a EV1 es P (escala 0–3).

# Rúbrica

| Item | Destacado (3) | Competente (2) | Básico (1) | Insuficiente (0) | x | Ev. |
| ----- | ----- | ----- | ----- | ----- | :---: | :---: |
| 1\. Portada e identificación | Incluye título, grupo, integrantes, fecha, profesor y profesor ayudante; formato prolijo | Incluye todos los datos con un descuido menor de formato | Falta uno o más datos requeridos | No hay portada o los datos son incorrectos | 1 |  |
| 2\. Introducción y contexto | Formula con claridad el problema/oportunidad y el contexto de uso (dónde, para quién, por qué importa) | Presenta problema y contexto de forma correcta pero general | Menciona el proyecto sin formular el problema ni el contexto | No presenta problema ni contexto | 1 |  |
| 3\. Requerimientos | Tabla de requerimientos de alto nivel completa: numerados, con tipo (funcional/no funcional) y prioridad; consistentes con el problema | Tabla presente y correcta, con alguna omisión o ambigüedad | Requerimientos mencionados sin tabla, o tabla incompleta | No presenta requerimientos | 1 |  |
| 4\. Diseño de hardware | Diagrama de bloques consolidado y coherentes entre sí y con los requerimientos; diagramas correctos y legibles | Diagrama de bloques consolidado, pero con vacíos o sin ligarlos a los requerimientos | Diagrama de bloques no ha sido actualizado o es inconsistente con lo presentado, o diagrama incompletos | No presenta diseño de hardware | 2 |  |
| 5\. Diseño de software | Arquitectura de software actualizada considerando un RTOS y un patrón de diseño coherentes con los requerimientos; diagramas correctos y legibles | Arquitectura de software actualizada considerando un RTOS y un patrón de diseño básico o desalineado con los requerimientos; diagramas correctos y legibles | Arquitectura de software incompleta, desalineado con los requerimientos y/o la teoría; diagramas incorrectos o poco legibles  | No presenta diseño de software | 2 |  |
| 6\. Desarrollo y demo funcional (crítico) | Lectura de sensores y funcionamiento de actuadores completas y alineados a los requerimientos del proyecto, lo resultados permiten evaluar la viabilidad del proyecto | Lectura de sensores y funcionamiento de actuadores completas pero parcialmente alineados a los requerimientos del proyecto, lo resultados no están integrados y no permiten evaluar la viabilidad del proyecto | Pruebas parciales de lectura de sensores, o de actuadores de forma aislada (no integrados). No demuestra viabilidad del proyecto | Sin demo funcional o sin evidencia | 2 |  |
| 7\. Plan de trabajo | Hitos alineados a EV Final con responsables y fechas coherentes; lista de materiales consolidada, identifica faltantes. El proyecto es viable. | Hitos y materiales presentes, con alguna inconsistencia o sin responsables. El proyecto es viable. | Plan o lista de materiales incompletos. No demuestra viabilidad del proyecto. | No presenta plan ni lista de materiales | 1 |  |
| 8\. Análisis de riesgos | Al menos 3 riesgos relevantes (técnicos y de proyecto) con probabilidad, impacto y mitigación concreta y viable; actualizados | Riesgos con mitigación, pero genéricos o sin valorar probabilidad/impacto o sin actualización | Menciona riesgos sin estrategia de mitigación sin actualización o modificaciones | No presenta riesgos actualiazdos | 1 |  |
| 9\. Conclusiones | Concluye fundadamente sobre la idoneidad del diseño y la viabilidad del proyecto, y explicita los próximos pasos para EV2 | Conclusiones correctas pero superficiales | Conclusiones genéricas, sin ligarlas al diseño ni plan | No presenta conclusiones | 1 |  |
| 10\. Claridad y estructura del relato | Exposición ordenada con hilo conductor; se sigue con facilidad; respeta el tiempo asignado | Ordenada y comprensible, con algún salto o leve exceso/déficit de tiempo | Desordenada o difícil de seguir; excede o abusa del tiempo | No logra exponer de forma comprensible | 1 |  |
| 11\. Dominio del tema y respuestas | Responde con seguridad y fundamento; reconoce los límites de lo hecho y responde las preguntas | Responde correctamente la mayoría de las preguntas; duda en algunas | Respuestas vagas o incorrectas; no logra responder | No demuestra dominio del tema | 3 |  |
| 12\. Uso correcto del lenguaje (técnico formal) | Usa terminología técnica formal y correcta de forma consistente (μC, periférico, protocolo, RTOS, PWM, memoria, etc.); evita coloquialismos e imprecisiones | Terminología mayormente correcta, con algunos coloquialismos o imprecisiones menores | Uso frecuente de términos incorrectos o lenguaje informal que dificulta la comprensión técnica | Lenguaje inapropiado, o terminología sistemáticamente incorrecta | 1 |  |
| 13\. Aplicación de la teoría del curso | Explica los contenidos y responde apoyándose explícitamente en la teoría del curso (arquitectura de μC, periféricos y protocolos, RTOS/FSM/ISR, V-Model, TRL, SIL/HIL), conectando los conceptos con su proyecto | Aplica la teoría del curso de forma correcta pero parcial o superficial | Explica sin apoyarse en la teoría del curso; conceptos aislados | No aplica la teoría del curso, o la aplica incorrectamente | 2 |  |
| 14\. Material de apoyo (diapositivas) | Diapositivas claras y legibles, sin saturación de texto, con diagramas/tablas que apoyan el mensaje | Adecuadas, con algunos problemas de legibilidad o exceso de texto | Texto excesivo, ilegibles o sin apoyo visual | Sin material o inutilizable | 1 |  |
| 15\. Participación y trabajo en equipo | Todos los integrantes participan y conocen el trabajo; el reparto es natural | Participa la mayoría; el reparto es desigual | Exponen uno o dos; el resto no domina el trabajo | Un solo integrante expone o el grupo no conoce el trabajo | 1 |  |
| Total |  |  |  |  |  |  |

Nota presentación \= 1,0 \+ 6,0 × (P/3). Si un ámbito crítico queda en Insuficiente, la nota se topa en 3,9.

## Guía rápida de aplicación

1. Durante la exposición, registra el nivel de cada ámbito (0–3) en la columna Evaluación.  
2. Bloque de contenido (ámbitos 1 a 9): verifica que cada sección tenga su evidencia (tabla de requerimientos, diagramas, datasheet, demo/video y repositorio, hitos y lista de materiales, tabla de riesgos).  
3. Bloque actitudinal (ámbitos 10 a 15): se juzga por lo observado en la sala, no por las diapositivas.  
4. Tras la exposición, revisa los dos ámbitos críticos: si alguno quedó en Insuficiente, la nota se topa en 3,9.  
5. Aplica el desempate al nivel menor cuando la evidencia cruce dos niveles.

## Retroalimentación al grupo

- Fortalezas:  
- A mejorar:  
- Acciones para EV Fnal: